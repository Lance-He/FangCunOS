/*
 * One-time PicoOS -> FangCunOS data migration (FangCunOS 0.6.0, the rename of
 * 2026-12-20). Decisions live in logic/fc_migrate_logic.c (host-tested).
 *
 * NVS: power-loss safe (fc_migrate_nvs_pair): each old namespace's entries that the
 * new namespace lacks are copied, then a completion mark is set in "fangcun_mig".
 * A pair with a mark is skipped; a run with any failure sets no mark and is retried
 * at the next boot, copying only what is still missing. The old entries are read,
 * never erased. No value is logged, only key names and counts.
 *
 * TF card: /sdcard/PicoOS is moved to /sdcard/FangCun by rename(). When the new
 * root already exists, the old entries are moved over one by one without ever
 * replacing an existing one (fc_migrate_card_action). App data directories
 * data/com.picoos.<x> become data/com.fangcun.<x> when that name is free.
 * Nothing is deleted and nothing is formatted.
 */
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "esp_log.h"
#include "fc_migrate_logic.h"
#include "fc_svc_internal.h"
#include "nvs.h"
#include "nvs_flash.h"

#define TAG FC_SVC_TAG

/* ---- NVS ---- */

typedef struct {
    nvs_handle_t marks;   // FC_MIGRATE_MARK_NS, 0 when it could not be opened
    nvs_handle_t src;     // old namespace, 0 when it does not exist
    nvs_handle_t dst;     // new namespace, 0 when it could not be opened
} NvsRun;

static esp_err_t copy_entry(nvs_handle_t src, nvs_handle_t dst, const char* key, nvs_type_t type) {
    esp_err_t err;
    switch (type) {
        case NVS_TYPE_U8: { uint8_t v; err = nvs_get_u8(src, key, &v); if (err == ESP_OK) err = nvs_set_u8(dst, key, v); break; }
        case NVS_TYPE_I8: { int8_t v; err = nvs_get_i8(src, key, &v); if (err == ESP_OK) err = nvs_set_i8(dst, key, v); break; }
        case NVS_TYPE_U16: { uint16_t v; err = nvs_get_u16(src, key, &v); if (err == ESP_OK) err = nvs_set_u16(dst, key, v); break; }
        case NVS_TYPE_I16: { int16_t v; err = nvs_get_i16(src, key, &v); if (err == ESP_OK) err = nvs_set_i16(dst, key, v); break; }
        case NVS_TYPE_U32: { uint32_t v; err = nvs_get_u32(src, key, &v); if (err == ESP_OK) err = nvs_set_u32(dst, key, v); break; }
        case NVS_TYPE_I32: { int32_t v; err = nvs_get_i32(src, key, &v); if (err == ESP_OK) err = nvs_set_i32(dst, key, v); break; }
        case NVS_TYPE_U64: { uint64_t v; err = nvs_get_u64(src, key, &v); if (err == ESP_OK) err = nvs_set_u64(dst, key, v); break; }
        case NVS_TYPE_I64: { int64_t v; err = nvs_get_i64(src, key, &v); if (err == ESP_OK) err = nvs_set_i64(dst, key, v); break; }
        case NVS_TYPE_STR: {
            size_t len = 0;
            err = nvs_get_str(src, key, NULL, &len);
            if (err != ESP_OK) break;
            char* buf = malloc(len > 0 ? len : 1);
            if (buf == NULL) return ESP_ERR_NO_MEM;
            err = nvs_get_str(src, key, buf, &len);
            if (err == ESP_OK) err = nvs_set_str(dst, key, buf);
            memset(buf, 0, len);  // may hold a Wi-Fi key
            free(buf);
            break;
        }
        case NVS_TYPE_BLOB: {
            size_t len = 0;
            err = nvs_get_blob(src, key, NULL, &len);
            if (err != ESP_OK) break;
            void* buf = malloc(len > 0 ? len : 1);
            if (buf == NULL) return ESP_ERR_NO_MEM;
            err = nvs_get_blob(src, key, buf, &len);
            if (err == ESP_OK) err = nvs_set_blob(dst, key, buf, len);
            memset(buf, 0, len);  // may hold pairing tokens
            free(buf);
            break;
        }
        default:
            err = ESP_ERR_NOT_SUPPORTED;  // FangCunOS / PicoOS never wrote any other type
            break;
    }
    return err;
}

static bool op_is_marked(void* ctx, const FcMigrateNvsPair* pair) {
    NvsRun* r = ctx;
    uint8_t v = 0;
    return r->marks != 0 && nvs_get_u8(r->marks, pair->old_ns, &v) == ESP_OK && v != 0;
}

static bool op_for_each_old(void* ctx, const FcMigrateNvsPair* pair,
                            bool (*visit)(void* run, const char* key, int type), void* run) {
    (void)ctx;
    nvs_iterator_t it = NULL;
    esp_err_t err = nvs_entry_find(NVS_DEFAULT_PART_NAME, pair->old_ns, NVS_TYPE_ANY, &it);
    if (err == ESP_ERR_NVS_NOT_FOUND) return true;   // missing or empty: nothing to copy
    bool go = true;
    while (err == ESP_OK && go) {
        nvs_entry_info_t info;
        if (nvs_entry_info(it, &info) != ESP_OK) break;
        go = visit(run, info.key, (int)info.type);
        err = nvs_entry_next(&it);
    }
    nvs_release_iterator(it);
    return err == ESP_OK || err == ESP_ERR_NVS_NOT_FOUND;   // NOT_FOUND: the end of the list
}

static bool op_exists_in_new(void* ctx, const FcMigrateNvsPair* pair, const char* key) {
    (void)pair;
    NvsRun* r = ctx;
    nvs_type_t type;
    return r->dst != 0 && nvs_find_key(r->dst, key, &type) == ESP_OK;
}

static bool op_copy(void* ctx, const FcMigrateNvsPair* pair, const char* key, int type) {
    NvsRun* r = ctx;
    if (r->src == 0 || r->dst == 0) return false;
    const esp_err_t err = copy_entry(r->src, r->dst, key, (nvs_type_t)type);
    if (err != ESP_OK) {
        fc_evlog("migrate nvs %s/%s type=0x%02x: %s", pair->old_ns, key, (unsigned)type, esp_err_to_name(err));
    }
    return err == ESP_OK;
}

static bool op_commit_new(void* ctx, const FcMigrateNvsPair* pair) {
    (void)pair;
    NvsRun* r = ctx;
    return r->dst != 0 && nvs_commit(r->dst) == ESP_OK;
}

static bool op_set_mark(void* ctx, const FcMigrateNvsPair* pair) {
    NvsRun* r = ctx;
    return r->marks != 0 && nvs_set_u8(r->marks, pair->old_ns, 1) == ESP_OK && nvs_commit(r->marks) == ESP_OK;
}

static const FcMigrateNvsOps k_nvs_ops = {
    .is_marked = op_is_marked,
    .for_each_old = op_for_each_old,
    .exists_in_new = op_exists_in_new,
    .copy = op_copy,
    .commit_new = op_commit_new,
    .set_mark = op_set_mark,
};

void fc_migrate_nvs(void) {
    ESP_LOGI(TAG, "M2: migrate nvs: begin");   // 0.6.1: boot diagnostics (serial only)
    NvsRun r = { 0 };
    if (nvs_open(FC_MIGRATE_MARK_NS, NVS_READWRITE, &r.marks) != ESP_OK) r.marks = 0;  // still migrates, no mark
    size_t n = 0;
    const FcMigrateNvsPair* pairs = fc_migrate_nvs_pairs(&n);
    for (size_t i = 0; i < n; i++) {
        if (op_is_marked(&r, &pairs[i])) continue;   // the common case: nothing opened, nothing logged
        r.src = 0;
        r.dst = 0;
        if (nvs_open(pairs[i].old_ns, NVS_READONLY, &r.src) != ESP_OK) r.src = 0;   // NOT_FOUND: no old data
        if (nvs_open(pairs[i].new_ns, NVS_READWRITE, &r.dst) != ESP_OK) r.dst = 0;
        const FcMigrateNvsResult res = fc_migrate_nvs_pair(&k_nvs_ops, &r, &pairs[i]);
        if (r.dst != 0) nvs_close(r.dst);
        if (r.src != 0) nvs_close(r.src);
        fc_evlog("migrate nvs %s -> %s copied=%d kept=%d failed=%d marked=%d", pairs[i].old_ns, pairs[i].new_ns,
                 res.copied, res.kept, res.failed, res.marked ? 1 : 0);
    }
    if (r.marks != 0) nvs_close(r.marks);
    ESP_LOGI(TAG, "M2: migrate nvs: end");
}

/* ---- TF card ---- */

#define MIG_NAMES_MAX 64
#define MIG_NAME_BYTES 128
#define MIG_PATH_BYTES 320

typedef struct {
    char names[MIG_NAMES_MAX][MIG_NAME_BYTES];
    bool is_dir[MIG_NAMES_MAX];
    char top[MIG_NAMES_MAX][MIG_NAME_BYTES];   // the old root's entries while merging
    bool top_dir[MIG_NAMES_MAX];
    char old_dir[MIG_PATH_BYTES];
    char new_dir[MIG_PATH_BYTES];
    int count;
    char from[MIG_PATH_BYTES];
    char to[MIG_PATH_BYTES];
    char newname[MIG_NAME_BYTES];
    int moved, kept, failed, skipped;
} MigCard;

static bool path_exists(const char* p, bool* is_dir) {
    struct stat st;
    if (stat(p, &st) != 0) return false;
    if (is_dir != NULL) *is_dir = S_ISDIR(st.st_mode);
    return true;
}

static bool join(char* out, const char* dir, const char* name) {
    const int n = snprintf(out, MIG_PATH_BYTES, "%s/%s", dir, name);
    return n > 0 && n < MIG_PATH_BYTES;
}

// The entries of `dir` (names collected first: nothing is renamed while the directory is open).
static void list_dir(MigCard* m, const char* dir) {
    m->count = 0;
    DIR* d = opendir(dir);
    if (d == NULL) return;
    struct dirent* e;
    while ((e = readdir(d)) != NULL) {
        if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0) continue;
        if (strlen(e->d_name) >= MIG_NAME_BYTES || m->count >= MIG_NAMES_MAX) {
            m->skipped++;
            continue;
        }
        strcpy(m->names[m->count], e->d_name);
        m->is_dir[m->count] = e->d_type == DT_DIR;
        m->count++;
    }
    closedir(d);
}

static void move_one(MigCard* m) {
    if (rename(m->from, m->to) == 0) {
        m->moved++;
    } else {
        m->failed++;
        ESP_LOGW(TAG, "M2: migrate card: rename %s -> %s errno=%d", m->from, m->to, errno);
    }
}

// Old root and new root both exist: move what the new root does not have yet.
static void merge_roots(MigCard* m) {
    list_dir(m, FC_MIGRATE_CARD_OLD_ROOT);
    // Keep the top-level list: descending reuses m->names. All of it lives in PSRAM.
    const int top_n = m->count;
    memcpy(m->top, m->names, sizeof(m->top));
    memcpy(m->top_dir, m->is_dir, sizeof(m->top_dir));
    char* const old_dir = m->old_dir;
    char* const new_dir = m->new_dir;
    for (int i = 0; i < top_n; i++) {
        if (!join(old_dir, FC_MIGRATE_CARD_OLD_ROOT, m->top[i]) || !join(new_dir, FC_MIGRATE_CARD_NEW_ROOT, m->top[i])) {
            m->skipped++;
            continue;
        }
        bool new_is_dir = false;
        const bool exists = path_exists(new_dir, &new_is_dir);
        switch (fc_migrate_card_action(m->top_dir[i] && (!exists || new_is_dir), exists, 0)) {
            case FcMigrateMove:
                strcpy(m->from, old_dir);
                strcpy(m->to, new_dir);
                move_one(m);
                break;
            case FcMigrateDescend:
                list_dir(m, old_dir);
                for (int j = 0; j < m->count; j++) {
                    if (!join(m->from, old_dir, m->names[j]) || !join(m->to, new_dir, m->names[j])) {
                        m->skipped++;
                        continue;
                    }
                    if (fc_migrate_card_action(m->is_dir[j], path_exists(m->to, NULL), 1) == FcMigrateMove) {
                        move_one(m);
                    } else {
                        m->kept++;
                    }
                }
                break;
            case FcMigrateKeep:
            default:
                m->kept++;
                break;
        }
    }
}

static void rename_data_dirs(MigCard* m) {
    const char* data = FC_MIGRATE_CARD_NEW_ROOT "/data";
    list_dir(m, data);
    for (int i = 0; i < m->count; i++) {
        if (!m->is_dir[i] || !fc_migrate_data_dir_name(m->names[i], m->newname, sizeof(m->newname))) continue;
        if (!join(m->from, data, m->names[i]) || !join(m->to, data, m->newname)) {
            m->skipped++;
            continue;
        }
        if (path_exists(m->to, NULL)) {
            m->kept++;
            continue;
        }
        move_one(m);
    }
}

void fc_migrate_card(void) {
    if (!fc_status_card_mounted()) return;
    ESP_LOGI(TAG, "M2: migrate card: begin");   // 0.6.1: boot diagnostics (serial only)
    bool old_is_dir = false;
    const bool have_old = path_exists(FC_MIGRATE_CARD_OLD_ROOT, &old_is_dir) && old_is_dir;
    MigCard* m = fc_svc_psram_alloc(sizeof(MigCard));
    if (m == NULL) {
        if (have_old) fc_evlog("migrate card: no memory");
        return;
    }
    memset(m, 0, sizeof(*m));
    bool touched = false;
    if (have_old) {
        touched = true;
        if (!path_exists(FC_MIGRATE_CARD_NEW_ROOT, NULL)) {
            strcpy(m->from, FC_MIGRATE_CARD_OLD_ROOT);
            strcpy(m->to, FC_MIGRATE_CARD_NEW_ROOT);
            move_one(m);
        } else {
            merge_roots(m);
        }
    }
    const int before = m->moved;
    rename_data_dirs(m);
    if (m->moved != before) touched = true;
    if (touched) {
        fc_evlog("migrate card: moved=%d kept=%d failed=%d skipped=%d", m->moved, m->kept, m->failed, m->skipped);
    }
    ESP_LOGI(TAG, "M2: migrate card: end moved=%d kept=%d failed=%d skipped=%d", m->moved, m->kept, m->failed,
             m->skipped);
    fc_svc_psram_free(m);
}
