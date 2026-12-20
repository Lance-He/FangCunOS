/*
 * fc_link app routes (protocol §3.6, design §4.1 "APP 安装").
 *
 * Install: files go to .staging/<dir>/<path>; commit checks the manifest with
 * fc_apps_validate_dir(.staging, dir) (the scan's own rules), then
 *   apps/<dir> -> .trash/<dir>, .staging/<dir> -> apps/<dir>, delete .trash/<dir>,
 *   fc_apps_rescan().
 * If the second rename fails the old directory is renamed back. A swap cut by a
 * power loss is repaired when the server next starts (link_apps_recover).
 * The scan skips every directory whose name starts with '.'.
 *
 * M5 (protocol §3.6.1): launch / stop / enable go to the desktop thread through
 * fc_link_app_*; GET /apps adds disabled, crashes and has_data; DELETE ?data=1
 * also removes the app's data directory. After a commit or a removal the crash
 * guard is told (fc_link_app_changed, run on the system task because it may
 * write NVS and the workers' stacks are in PSRAM).
 *
 * The directory is the app id (protocol §3.6): the scan requires the manifest id
 * to equal the directory name, so FcAppInfo.id is used as `dir`.
 */
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "fc_link_internal.h"
#include "fc_link_names.h"
#include "fc_link_sys.h"
#include "fc_services.h"

static const char* TAG = FC_LINK_TAG;

_Static_assert(FcLinkAppOk == 0 && FcLinkAppNotFound == 1 && FcLinkAppLocked == 2 && FcLinkAppBusy == 3 &&
                   FcLinkAppNotRunnable == 4 && FcLinkAppFailed == 5,
               "FcLinkAppResult values as fc_link_app_result() expects");

#define PATH_MAX_LEN 320
#define WALK_DEPTH 8

/* ---- file helpers ---- */

static bool is_dir(const char* path) {
    struct stat st;
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

/* Remove a file or a directory tree. `path` is a PATH_MAX_LEN buffer that is
 * extended and restored while walking. */
static bool rm_rf_buf(char* path, int depth) {
    struct stat st;
    if (stat(path, &st) != 0) return true;  // nothing there
    if (!S_ISDIR(st.st_mode)) return unlink(path) == 0;
    if (depth >= WALK_DEPTH) return false;
    DIR* d = opendir(path);
    if (d == NULL) return false;
    const size_t base = strlen(path);
    bool ok = true;
    struct dirent* e;
    while ((e = readdir(d)) != NULL) {
        if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0) continue;
        if (base + 1 + strlen(e->d_name) >= PATH_MAX_LEN) {
            ok = false;
            continue;
        }
        path[base] = '/';
        strcpy(path + base + 1, e->d_name);
        if (!rm_rf_buf(path, depth + 1)) ok = false;
        path[base] = '\0';
    }
    closedir(d);
    return rmdir(path) == 0 && ok;
}

static bool rm_rf(const char* p) {
    char path[PATH_MAX_LEN];
    if (snprintf(path, sizeof(path), "%s", p) >= (int)sizeof(path)) return false;
    return rm_rf_buf(path, 0);
}

static uint64_t tree_bytes_buf(char* path, int depth) {
    struct stat st;
    if (stat(path, &st) != 0) return 0;
    if (!S_ISDIR(st.st_mode)) return (uint64_t)st.st_size;
    if (depth >= WALK_DEPTH) return 0;
    DIR* d = opendir(path);
    if (d == NULL) return 0;
    const size_t base = strlen(path);
    uint64_t total = 0;
    struct dirent* e;
    while ((e = readdir(d)) != NULL) {
        if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0) continue;
        if (base + 1 + strlen(e->d_name) >= PATH_MAX_LEN) continue;
        path[base] = '/';
        strcpy(path + base + 1, e->d_name);
        total += tree_bytes_buf(path, depth + 1);
        path[base] = '\0';
    }
    closedir(d);
    return total;
}

/* mkdir -p for the directories of `file` (the last segment is the file). */
static bool mkdirs_for(const char* file) {
    char path[PATH_MAX_LEN];
    if (snprintf(path, sizeof(path), "%s", file) >= (int)sizeof(path)) return false;
    const size_t root = strlen("/sdcard");
    for (char* p = path + root + 1; *p != '\0'; p++) {
        if (*p != '/') continue;
        *p = '\0';
        if (!is_dir(path) && mkdir(path, 0775) != 0 && errno != EEXIST) return false;
        *p = '/';
    }
    return true;
}

static bool running_is(const char* dir) {
    char app[FC_LINK_APP_DIR_BYTES];
    return fc_loader_running_dir(app, sizeof(app)) && strcmp(app, dir) == 0;
}

/* Crash guard bookkeeping on the system task (it may write NVS). */
typedef struct {
    const char* dir;
    bool removed;
} ChangedArg;

static esp_err_t changed_job(void* arg) {
    const ChangedArg* a = (const ChangedArg*)arg;
    fc_link_app_changed(a->dir, a->removed);
    return ESP_OK;
}

static void app_changed(const char* dir, bool removed) {
    ChangedArg a = { dir, removed };
    (void)link_sys_call(changed_job, &a);
}

/* ---- GET /apps ---- */

esp_err_t link_apps_list(httpd_req_t* r) {
    if (!link_card_ready()) return link_send_error(r, FcLinkErrNoCard, NULL);
    char running[FC_LINK_APP_DIR_BYTES];
    const bool has_running = fc_loader_running_dir(running, sizeof(running));
    FcAppInfo* info = heap_caps_malloc(sizeof(FcAppInfo), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    char* path = link_psram_alloc(PATH_MAX_LEN);
    if (info == NULL || path == NULL) {
        heap_caps_free(info);
        heap_caps_free(path);
        return link_send_error(r, FcLinkErrInternal, NULL);
    }
    FcLinkJson j;
    fc_link_json_init(&j, link_psram_realloc);
    fc_link_json_apps_begin(&j, has_running ? running : NULL);
    const int count = fc_apps_count();
    for (int i = 0; i < count; i++) {
        if (!fc_apps_get(i, info)) continue;
        snprintf(path, PATH_MAX_LEN, "%s/%s", FC_LINK_APPS_DIR, info->id);
        FcLinkAppState st = { info->disabled, info->crashes, false };
        (void)fc_link_app_state(info->id, &st);  // keeps the FcAppInfo values if it fails
        const FcLinkAppView v = { info->id,       info->id,     info->name,     info->version,
                                   info->runnable, info->reason, info->has_icon, tree_bytes_buf(path, 0),
                                   st.disabled,    st.crashes,   st.has_data };
        fc_link_json_app(&j, &v);
    }
    fc_link_json_apps_end(&j);
    const esp_err_t err = link_send_json(r, 200, &j);
    fc_link_json_free(&j);
    heap_caps_free(info);
    heap_caps_free(path);
    return err;
}

/* ---- GET /apps/<dir>/icon ---- */

esp_err_t link_apps_icon(httpd_req_t* r, const char* dir) {
    if (!link_card_ready()) return link_send_error(r, FcLinkErrNoCard, NULL);
    FcAppInfo* info = heap_caps_malloc(sizeof(FcAppInfo), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    uint8_t* icon = link_psram_alloc(4608);
    esp_err_t err = ESP_FAIL;
    int found = -1;
    if (info != NULL && icon != NULL) {
        const int count = fc_apps_count();
        for (int i = 0; i < count && found < 0; i++) {
            if (fc_apps_get(i, info) && strcmp(info->id, dir) == 0) found = i;
        }
        if (found >= 0 && info->has_icon) err = fc_apps_load_icon(found, icon, 4608);
    }
    if (err == ESP_OK) {
        httpd_resp_set_status(r, link_status_line(200));
        httpd_resp_set_hdr(r, "Connection", "close");
        httpd_resp_set_type(r, "application/octet-stream");
        err = httpd_resp_send(r, (const char*)icon, 4608);
    } else if (info == NULL || icon == NULL) {
        err = link_send_error(r, FcLinkErrInternal, NULL);
    } else {
        err = link_send_error(r, FcLinkErrNotFound, found < 0 ? "没有这个应用" : "没有图标");
    }
    heap_caps_free(info);
    heap_caps_free(icon);
    return err;
}

/* ---- PUT /apps/<dir>/stage/<path> ---- */

esp_err_t link_apps_stage_put(httpd_req_t* r, const char* dir, const char* rel, int owner) {
    if (!link_card_ready()) return link_send_error(r, FcLinkErrNoCard, NULL);
    if (r->content_len > FC_LINK_STAGE_FILE_MAX) return link_send_error(r, FcLinkErrTooLarge, "单个文件不能超过 4 MB");
    link_lock();
    const int slot = fc_link_stage_put_begin(&g_link->stages, dir, owner, link_now_ms());
    link_unlock();
    if (slot < 0) return link_send_error(r, FcLinkErrBusy, "另一台电脑正在暂存这个应用，或它正在提交");

    char path[PATH_MAX_LEN];
    snprintf(path, sizeof(path), "%s/%s/%s", FC_LINK_STAGING_DIR, dir, rel);
    FcLinkErr fail = FcLinkErrCount;
    const char* msg = NULL;
    FILE* f = NULL;
    char* buf = link_psram_alloc(FC_LINK_CHUNK);
    if (buf == NULL) {
        fail = FcLinkErrInternal;
    } else if (is_dir(path) || !mkdirs_for(path) || (f = fopen(path, "wb")) == NULL) {
        fail = FcLinkErrInternal;
        msg = "无法在卡上创建文件";
    }
    size_t got = 0;
    bool recv_broken = false;
    while (fail == FcLinkErrCount && got < r->content_len) {
        const size_t left = r->content_len - got;
        const int n = link_recv(r, buf, left < FC_LINK_CHUNK ? left : FC_LINK_CHUNK);
        if (n <= 0) {
            recv_broken = true;
            fail = FcLinkErrBadRequest;
            break;
        }
        if (fwrite(buf, 1, (size_t)n, f) != (size_t)n) {
            fail = FcLinkErrInternal;
            msg = "写卡失败";
            break;
        }
        got += (size_t)n;
        link_lock();
        g_link->stages.s[slot].last_ms = link_now_ms();
        link_unlock();
    }
    if (f != NULL && fclose(f) != 0 && fail == FcLinkErrCount) {
        fail = FcLinkErrInternal;
        msg = "写卡失败";
    }
    if (f != NULL && fail != FcLinkErrCount) unlink(path);
    heap_caps_free(buf);
    link_lock();
    fc_link_stage_put_end(&g_link->stages, slot, link_now_ms());
    link_unlock();
    if (recv_broken) return ESP_FAIL;  // connection gone: nobody to answer
    if (fail != FcLinkErrCount) return link_send_error(r, fail, msg);

    FcLinkJson j;
    fc_link_json_init(&j, link_psram_realloc);
    fc_link_json_obj_begin(&j);
    fc_link_json_key(&j, "ok");
    fc_link_json_bool(&j, true);
    fc_link_json_key(&j, "bytes");
    fc_link_json_u64(&j, got);
    fc_link_json_obj_end(&j);
    const esp_err_t err = link_send_json(r, 200, &j);
    fc_link_json_free(&j);
    return err;
}

/* ---- POST /apps/<dir>/commit ---- */

esp_err_t link_apps_commit(httpd_req_t* r, const char* dir, int owner) {
    if (!link_card_ready()) return link_send_error(r, FcLinkErrNoCard, NULL);
    link_lock();
    const int slot = fc_link_stage_claim(&g_link->stages, dir, owner);
    link_unlock();
    if (slot < 0) return link_send_error(r, FcLinkErrBusy, "这个应用的文件还在上传或正在提交");

    char staged[PATH_MAX_LEN], final_dir[PATH_MAX_LEN], trash[PATH_MAX_LEN];
    snprintf(staged, sizeof(staged), "%s/%s", FC_LINK_STAGING_DIR, dir);
    snprintf(final_dir, sizeof(final_dir), "%s/%s", FC_LINK_APPS_DIR, dir);
    snprintf(trash, sizeof(trash), "%s/%s", FC_LINK_TRASH_DIR, dir);
    FcLinkErr fail = FcLinkErrCount;
    const char* msg = NULL;
    bool keep_session = false;
    bool runnable = false;
    char reason[64] = "";

    if (!is_dir(staged)) {
        fail = FcLinkErrNotFound;
        msg = "没有暂存的文件";
    } else if (running_is(dir)) {
        fail = FcLinkErrBusy;
        msg = "这个应用正在运行";
        keep_session = true;
    } else if (!fc_apps_validate_dir(FC_LINK_STAGING_DIR, dir, &runnable, reason, sizeof(reason))) {
        fail = FcLinkErrInvalid;
        msg = reason[0] != '\0' ? reason : "清单无效";
        keep_session = true;
    } else {
        const bool had_old = is_dir(final_dir);
        if (had_old) {
            if ((!is_dir(FC_LINK_TRASH_DIR) && mkdir(FC_LINK_TRASH_DIR, 0775) != 0) || !rm_rf(trash) ||
                rename(final_dir, trash) != 0) {
                fail = FcLinkErrInternal;
                msg = "无法移走旧版本";
                keep_session = true;
            }
        }
        if (fail == FcLinkErrCount && rename(staged, final_dir) != 0) {
            fail = FcLinkErrInternal;
            msg = "无法换入新版本";
            keep_session = true;
            if (had_old && rename(trash, final_dir) != 0) {
                ESP_LOGE(TAG, "link: could not restore %s (kept in .trash)", dir);
            }
        }
        if (fail == FcLinkErrCount && had_old && !rm_rf(trash)) {
            ESP_LOGW(TAG, "link: old version of %s left in .trash", dir);
        }
    }
    link_lock();
    if (keep_session) {
        fc_link_stage_unclaim(&g_link->stages, slot, link_now_ms());
    } else {
        fc_link_stage_drop(&g_link->stages, slot);
    }
    link_unlock();
    if (fail != FcLinkErrCount) return link_send_error(r, fail, msg);

    (void)fc_apps_rescan();
    app_changed(dir, false);
    ESP_LOGI(TAG, "link: app %s installed (runnable=%d)", dir, (int)runnable);
    FcLinkJson j;
    fc_link_json_init(&j, link_psram_realloc);
    fc_link_json_obj_begin(&j);
    fc_link_json_key(&j, "ok");
    fc_link_json_bool(&j, true);
    fc_link_json_key(&j, "runnable");
    fc_link_json_bool(&j, runnable);
    fc_link_json_key(&j, "reason");
    fc_link_json_str(&j, runnable ? "" : reason);
    fc_link_json_obj_end(&j);
    const esp_err_t err = link_send_json(r, 200, &j);
    fc_link_json_free(&j);
    return err;
}

/* ---- DELETE /apps/<dir>/stage ---- */

esp_err_t link_apps_stage_delete(httpd_req_t* r, const char* dir, int owner) {
    if (!link_card_ready()) return link_send_error(r, FcLinkErrNoCard, NULL);
    link_lock();
    const int slot = fc_link_stage_claim(&g_link->stages, dir, owner);
    link_unlock();
    if (slot < 0) return link_send_error(r, FcLinkErrBusy, "这个应用的文件还在上传或正在提交");
    char staged[PATH_MAX_LEN];
    snprintf(staged, sizeof(staged), "%s/%s", FC_LINK_STAGING_DIR, dir);
    const bool ok = rm_rf(staged);
    link_lock();
    fc_link_stage_drop(&g_link->stages, slot);
    link_unlock();
    return ok ? link_send_ok(r) : link_send_error(r, FcLinkErrInternal, "无法删除暂存文件");
}

/* ---- DELETE /apps/<dir> ---- */

esp_err_t link_apps_delete(httpd_req_t* r, const char* dir, int owner) {
    uint32_t data = 0;
    if (!fc_link_query_u32(r->uri, "data", 0, &data) || data > 1) {
        return link_send_error(r, FcLinkErrBadRequest, "data 只能是 0 或 1");
    }
    if (!link_card_ready()) return link_send_error(r, FcLinkErrNoCard, NULL);
    if (running_is(dir)) return link_send_error(r, FcLinkErrBusy, "这个应用正在运行");
    char final_dir[PATH_MAX_LEN], trash[PATH_MAX_LEN];
    snprintf(final_dir, sizeof(final_dir), "%s/%s", FC_LINK_APPS_DIR, dir);
    snprintf(trash, sizeof(trash), "%s/%s", FC_LINK_TRASH_DIR, dir);
    if (!is_dir(final_dir)) return link_send_error(r, FcLinkErrNotFound, "没有这个应用");
    link_lock();
    const int slot = fc_link_stage_claim(&g_link->stages, dir, owner);  // no commit of the same dir meanwhile
    link_unlock();
    if (slot < 0) return link_send_error(r, FcLinkErrBusy, "这个应用正在安装");
    if (data == 1) {
        // Before the app directory goes: the data directory is named by the manifest id.
        const esp_err_t de = fc_link_app_remove_data(dir);
        if (de != ESP_OK) {
            link_lock();
            fc_link_stage_unclaim(&g_link->stages, slot, link_now_ms());
            link_unlock();
            if (de == ESP_ERR_INVALID_STATE) return link_send_error(r, FcLinkErrBusy, "这个应用正在运行");
            return link_send_error(r, FcLinkErrInternal, "无法删除应用数据");
        }
        ESP_LOGI(TAG, "link: data of %s deleted", dir);
    }
    // Move it out of sight first, so a cut delete never leaves a half app in the list.
    bool ok = (is_dir(FC_LINK_TRASH_DIR) || mkdir(FC_LINK_TRASH_DIR, 0775) == 0) && rm_rf(trash) &&
              rename(final_dir, trash) == 0;
    if (ok && !rm_rf(trash)) ESP_LOGW(TAG, "link: %s left in .trash", dir);
    link_lock();
    fc_link_stage_unclaim(&g_link->stages, slot, link_now_ms());
    link_unlock();
    if (!ok) return link_send_error(r, FcLinkErrInternal, "删除失败");
    (void)fc_apps_rescan();
    app_changed(dir, true);
    ESP_LOGI(TAG, "link: app %s deleted", dir);
    return link_send_ok(r);
}

/* ---- M5: launch / stop / enable ---- */

static esp_err_t send_app_result(httpd_req_t* r, FcLinkAppResult res, const char* reason) {
    FcLinkErr e;
    if (fc_link_app_result((int)res, &e)) return link_send_ok(r);
    const char* msg = NULL;
    if (e == FcLinkErrInvalid) msg = reason != NULL && reason[0] != '\0' ? reason : "应用无法运行";
    if (e == FcLinkErrNotFound) msg = "没有这个应用";
    if (e == FcLinkErrBusy) msg = "正在运行的应用没能退出，请稍后再试";
    if (e == FcLinkErrLocked) msg = "设备已锁屏，请先在设备上解锁";
    return link_send_error(r, e, msg);
}

esp_err_t link_apps_launch(httpd_req_t* r, const char* dir) {
    char reason[64] = "";
    const FcLinkAppResult res = fc_link_app_launch(dir, reason, sizeof(reason));
    ESP_LOGI(TAG, "link: launch %s -> %d", dir, (int)res);
    return send_app_result(r, res, reason);
}

esp_err_t link_apps_stop(httpd_req_t* r) {
    bool stopped = false;
    const FcLinkAppResult res = fc_link_app_stop(&stopped);
    ESP_LOGI(TAG, "link: stop -> %d (stopped=%d)", (int)res, (int)stopped);
    if (res != FcLinkAppOk) return send_app_result(r, res, NULL);
    FcLinkJson j;
    fc_link_json_init(&j, link_psram_realloc);
    fc_link_json_obj_begin(&j);
    fc_link_json_key(&j, "ok");
    fc_link_json_bool(&j, true);
    fc_link_json_key(&j, "stopped");
    fc_link_json_bool(&j, stopped);
    fc_link_json_obj_end(&j);
    const esp_err_t err = link_send_json(r, 200, &j);
    fc_link_json_free(&j);
    return err;
}

esp_err_t link_apps_enable(httpd_req_t* r, const char* dir) {
    const FcLinkAppResult res = fc_link_app_enable(dir);
    ESP_LOGI(TAG, "link: enable %s -> %d", dir, (int)res);
    return send_app_result(r, res, NULL);
}

/* ---- system task ---- */

void link_apps_tick(uint32_t now) {
    char dir[FC_LINK_APP_DIR_BYTES];
    for (;;) {
        link_lock();
        const bool got = fc_link_stage_take_expired(&g_link->stages, now, dir);
        link_unlock();
        if (!got) return;
        char staged[PATH_MAX_LEN];
        snprintf(staged, sizeof(staged), "%s/%s", FC_LINK_STAGING_DIR, dir);
        if (link_card_ready()) (void)rm_rf(staged);
        ESP_LOGI(TAG, "link: staging of %s expired", dir);
    }
}

void link_apps_recover(void) {
    if (!link_card_ready()) return;
    link_lock();
    memset(&g_link->stages, 0, sizeof(g_link->stages));
    link_unlock();
    (void)rm_rf(FC_LINK_STAGING_DIR);
    DIR* d = opendir(FC_LINK_TRASH_DIR);
    if (d == NULL) return;
    struct dirent* e;
    char from[PATH_MAX_LEN], to[PATH_MAX_LEN];
    while ((e = readdir(d)) != NULL) {
        if (e->d_name[0] == '.') continue;
        snprintf(from, sizeof(from), "%s/%s", FC_LINK_TRASH_DIR, e->d_name);
        snprintf(to, sizeof(to), "%s/%s", FC_LINK_APPS_DIR, e->d_name);
        if (!is_dir(to) && rename(from, to) == 0) {
            ESP_LOGW(TAG, "link: restored %s from .trash", e->d_name);
        }
    }
    closedir(d);
    (void)rm_rf(FC_LINK_TRASH_DIR);
}
