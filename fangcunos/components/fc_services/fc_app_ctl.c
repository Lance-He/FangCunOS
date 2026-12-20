/*
 * M5 system side (docs/03_design/M5_实施规格.md §4, §5, §6.1):
 *
 *   crash guard   the table of consecutive crashes / hangs (logic/fc_app_guard.c)
 *                 in NVS fangcun_apps/crash. Changes are made in RAM and written
 *                 by fc_app_guard_flush() from a thread with a known stack
 *                 (boot, the desktop thread, the input thread before a power-down);
 *                 never from the app thread or the link worker.
 *   resume        NVS fangcun_apps/resume: written before an automatic soft /
 *                 power-off sleep closes the app in front; read and erased at
 *                 boot, the app started once the desktop is up.
 *   link jobs     fc_link_app_launch / stop / enable hand their work to the
 *                 desktop thread (fc_loader_launch is desktop-thread only): the
 *                 desktop runs it inside fc_desktop_next_event() and the link
 *                 worker waits for the outcome. One job at a time.
 */
#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "nvs.h"
#include "fc_app_guard.h"
#include "fc_mutex.h"
#include "fc_services_app.h"
#include "fc_svc_internal.h"
#include "fc_svc_util.h"

static const char* TAG = FC_SVC_TAG;

#define APPS_NVS_NAMESPACE "fangcun_apps"
#define KEY_CRASH "crash"
#define KEY_RESUME "resume"

#define LAUNCH_WAIT_MS 8000u   // contract: fc_link_app_launch blocks for at most 8 s
#define STOP_WAIT_MS 5000u     // the 3 s close plus the desktop finishing what it was doing
#define ENABLE_WAIT_MS 3000u

/* ---- Crash guard ---- */

static FcMutex* s_lock;          // the table, the dirty flag
static FcCgTable s_table;
static bool s_dirty;
static char s_resume[FC_APPS_ID_MAX + 1];   // taken at boot, started once the desktop is up
static bool s_desktop_up;

static void lock(void) { (void)fc_mutex_acquire(s_lock, FC_FOREVER); }
static void unlock(void) { (void)fc_mutex_release(s_lock); }

static void load_table(void) {
    nvs_handle_t h;
    fc_cg_init(&s_table);
    if (nvs_open(APPS_NVS_NAMESPACE, NVS_READONLY, &h) != ESP_OK) return;
    uint8_t blob[FC_CG_BLOB_MAX];
    size_t len = sizeof(blob);
    const esp_err_t err = nvs_get_blob(h, KEY_CRASH, blob, &len);
    nvs_close(h);
    if (err == ESP_OK && !fc_cg_decode(&s_table, blob, len)) {
        ESP_LOGW(TAG, "M5: crash table unreadable, starting empty");
        s_dirty = true;   // replace the bad blob
    }
}

void fc_app_guard_flush(void) {
    if (s_lock == NULL) return;
    lock();
    if (s_dirty) {
        uint8_t blob[FC_CG_BLOB_MAX];
        const size_t len = fc_cg_encode(&s_table, blob, sizeof(blob));
        nvs_handle_t h;
        esp_err_t err = nvs_open(APPS_NVS_NAMESPACE, NVS_READWRITE, &h);
        if (err == ESP_OK) {
            err = s_table.count == 0 ? nvs_erase_key(h, KEY_CRASH) : nvs_set_blob(h, KEY_CRASH, blob, len);
            if (err == ESP_ERR_NVS_NOT_FOUND) err = ESP_OK;
            if (err == ESP_OK) err = nvs_commit(h);
            nvs_close(h);
        }
        if (err == ESP_OK) {
            s_dirty = false;
        } else {
            ESP_LOGW(TAG, "M5: crash table save: %s", esp_err_to_name(err));
        }
    }
    unlock();
}

uint8_t fc_app_guard_crashes(const char* id) {
    if (s_lock == NULL || id == NULL) return 0;
    lock();
    const uint8_t n = fc_cg_get(&s_table, fc_cg_id_crc(id));
    unlock();
    return n;
}

bool fc_app_guard_bump(const char* id) {
    if (s_lock == NULL || id == NULL || id[0] == '\0') return false;
    lock();
    const uint32_t key = fc_cg_id_crc(id);
    const uint8_t before = fc_cg_get(&s_table, key);
    const uint8_t now = fc_cg_bump(&s_table, key);
    s_dirty = true;
    unlock();
    fc_evlog("app crash-count %s n=%u", id, (unsigned)now);
    const bool disabled_now = !fc_cg_disabled(before) && fc_cg_disabled(now);
    if (disabled_now) fc_evlog("app disabled %s crashes=%u", id, (unsigned)now);
    return disabled_now;
}

bool fc_app_guard_set(const char* id, uint8_t crashes) {
    if (s_lock == NULL || id == NULL || id[0] == '\0') return false;
    lock();
    const bool changed = fc_cg_set(&s_table, fc_cg_id_crc(id), crashes);
    if (changed) s_dirty = true;
    unlock();
    return changed;
}

/* ---- Resume ---- */

static bool nvs_resume_read(void* ctx, char* dir, size_t dir_size) {
    (void)ctx;
    nvs_handle_t h;
    if (nvs_open(APPS_NVS_NAMESPACE, NVS_READONLY, &h) != ESP_OK) return false;
    size_t len = dir_size;
    const esp_err_t err = nvs_get_str(h, KEY_RESUME, dir, &len);
    nvs_close(h);
    return err == ESP_OK;
}

static bool nvs_resume_erase(void* ctx) {
    (void)ctx;
    nvs_handle_t h;
    if (nvs_open(APPS_NVS_NAMESPACE, NVS_READWRITE, &h) != ESP_OK) return false;
    esp_err_t err = nvs_erase_key(h, KEY_RESUME);
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    return err == ESP_OK || err == ESP_ERR_NVS_NOT_FOUND;
}

void fc_app_resume_note_sleep(FcResumeWhy why, bool app_in_front) {
    char dir[FC_APPS_ID_MAX + 1];
    if (!fc_resume_should_record(why, app_in_front) || !fc_loader_running_dir(dir, sizeof(dir))) return;
    nvs_handle_t h;
    esp_err_t err = nvs_open(APPS_NVS_NAMESPACE, NVS_READWRITE, &h);
    if (err == ESP_OK) {
        err = nvs_set_str(h, KEY_RESUME, dir);
        if (err == ESP_OK) err = nvs_commit(h);
        nvs_close(h);
    }
    if (err == ESP_OK) {
        fc_evlog("app resume-saved %s", dir);
    } else {
        ESP_LOGW(TAG, "M5: resume save: %s", esp_err_to_name(err));
    }
}

void fc_app_resume_forget(void) {
    nvs_handle_t h;
    if (nvs_open(APPS_NVS_NAMESPACE, NVS_READWRITE, &h) != ESP_OK) return;
    if (nvs_erase_key(h, KEY_RESUME) == ESP_OK) {
        (void)nvs_commit(h);
        fc_evlog("app resume-dropped");
    }
    nvs_close(h);
}

static void jobs_init(void);

void fc_app_guard_init(void) {
    if (s_lock == NULL) s_lock = fc_mutex_alloc();
    jobs_init();
    if (s_lock == NULL) return;
    load_table();
    if (s_dirty) fc_app_guard_flush();
    // Erase first, start later (spec §5): an app that crashes at once cannot loop.
    const FcResumeStore store = { .read = nvs_resume_read, .erase = nvs_resume_erase };
    if (fc_resume_take(&store, NULL, s_resume, sizeof(s_resume))) fc_evlog("app resume-pending %s", s_resume);
}

/* ---- App control ops (desktop thread) ---- */

static bool find_dir(const char* dir, FcAppRecord* rec, int* index) {
    const int n = fc_apps_count();
    for (int i = 0; i < n; i++) {
        if (fc_apps_record(i, rec) && strcmp(rec->dir, dir) == 0) {
            if (index != NULL) *index = i;
            return true;
        }
    }
    return false;
}

static bool op_find(void* ctx, const char* dir, FcAppCtlApp* out) {
    (void)ctx;
    FcAppRecord rec;
    int index = -1;
    if (!find_dir(dir, &rec, &index)) return false;
    out->index = index;
    out->runnable = rec.runnable;
    out->disabled = fc_cg_disabled(fc_app_guard_crashes(rec.id));
    fc_utf8_copy(out->reason, sizeof(out->reason), rec.reason);
    return true;
}

static bool op_running_dir(void* ctx, char* out, size_t out_size) {
    (void)ctx;
    return fc_loader_running_dir(out, out_size);
}

static bool op_close_app(void* ctx, uint32_t timeout_ms) {
    (void)ctx;
    return fc_loader_exit_and_wait("link", timeout_ms);
}

static bool op_launch(void* ctx, int index, char* reason, size_t reason_size) {
    (void)ctx;
    return fc_loader_launch(index, reason, reason_size) == ESP_OK;
}

static void op_enable(void* ctx, int index) {
    (void)ctx;
    (void)fc_apps_set_enabled(index, true);
}

static const FcAppCtlOps k_ops = {
    .find = op_find,
    .running_dir = op_running_dir,
    .close_app = op_close_app,
    .launch = op_launch,
    .enable = op_enable,
};

/* ---- Link jobs ---- */

typedef enum { JobIdle = 0, JobPending, JobRunning, JobDone, JobAbandoned } JobState;
typedef enum { JobLaunch = 0, JobStop, JobEnable } JobKind;

static FcMutex* s_job_lock;
static FcSemaphore* s_job_done;
static JobState s_job_state;
static struct {
    JobKind kind;
    char dir[FC_APPS_ID_MAX + 1];
    FcLinkAppResult result;
    char reason[96];
    bool stopped;
} s_job;

static void jobs_init(void) {
    if (s_job_lock == NULL) s_job_lock = fc_mutex_alloc();
    if (s_job_done == NULL) s_job_done = fc_semaphore_alloc(1, 0);
}

static void job_lock(void) { (void)fc_mutex_acquire(s_job_lock, FC_FOREVER); }
static void job_unlock(void) { (void)fc_mutex_release(s_job_lock); }

static bool jobs_ready(void) { return s_job_lock != NULL && s_job_done != NULL; }

static void run_job(void) {
    const bool locked = fc_power_is_locked();
    const bool updating = fc_ota_active();   // as remote input: refused while an update runs
    switch (s_job.kind) {
    case JobLaunch:
        s_job.result =
            fc_appctl_launch(&k_ops, NULL, locked, updating, s_job.dir, s_job.reason, sizeof(s_job.reason));
        if (s_job.result == FcLinkAppOk) fc_desktop_post_sys(FcSysEventStatus);   // the desktop notes the app
        break;
    case JobStop: s_job.result = fc_appctl_stop(&k_ops, NULL, locked, updating, &s_job.stopped); break;
    case JobEnable: s_job.result = fc_appctl_enable(&k_ops, NULL, s_job.dir); break;
    }
}

static FcLinkAppResult submit(JobKind kind, const char* dir, uint32_t wait_ms, char* reason, size_t reason_size,
                               bool* stopped) {
    if (reason != NULL && reason_size > 0) reason[0] = '\0';
    if (stopped != NULL) *stopped = false;
    if (!jobs_ready()) return FcLinkAppBusy;
    job_lock();
    if (s_job_state != JobIdle) {   // the previous job has not finished yet
        job_unlock();
        return FcLinkAppBusy;
    }
    (void)fc_semaphore_acquire(s_job_done, 0);   // a stale signal of an abandoned job
    memset(&s_job, 0, sizeof(s_job));
    s_job.kind = kind;
    if (dir != NULL) fc_utf8_copy(s_job.dir, sizeof(s_job.dir), dir);
    s_job_state = JobPending;
    job_unlock();
    fc_desktop_wake();

    const uint32_t t0 = fc_svc_millis();
    for (;;) {
        const uint32_t spent = fc_svc_millis() - t0;
        if (spent < wait_ms) (void)fc_semaphore_acquire(s_job_done, wait_ms - spent);
        job_lock();
        if (s_job_state == JobDone) {
            const FcLinkAppResult r = s_job.result;
            if (reason != NULL && reason_size > 0) fc_utf8_copy(reason, reason_size, s_job.reason);
            if (stopped != NULL) *stopped = s_job.stopped;
            s_job_state = JobIdle;
            job_unlock();
            return r;
        }
        if (fc_svc_millis() - t0 >= wait_ms) {
            // Not started: cancelled. Started: it finishes on its own; the answer is dropped.
            s_job_state = s_job_state == JobPending ? JobIdle : JobAbandoned;
            job_unlock();
            fc_evlog("link app job %d: desktop did not answer in %u ms", (int)kind, (unsigned)wait_ms);
            return FcLinkAppBusy;
        }
        job_unlock();
    }
}

void fc_app_ctl_desktop_poll(void) {
    if (!s_desktop_up) {
        // The desktop is up (its first wait for an event): start the app to resume.
        s_desktop_up = true;
        if (s_resume[0] != '\0') {
            const FcResumeResult r = fc_appctl_resume(&k_ops, NULL, s_resume);
            fc_evlog("app resume %s result=%d", s_resume, (int)r);
            if (r == FcResumeLaunched) fc_desktop_post_sys(FcSysEventStatus);
            s_resume[0] = '\0';
        }
    }
    if (s_job_lock != NULL) {
        job_lock();
        const bool pending = s_job_state == JobPending;
        if (pending) s_job_state = JobRunning;
        job_unlock();
        if (pending) {
            run_job();
            job_lock();
            s_job_state = s_job_state == JobAbandoned ? JobIdle : JobDone;
            job_unlock();
            (void)fc_semaphore_release(s_job_done);
        }
    }
    fc_app_guard_flush();
}

/* ---- fc_link_sys.h (M5) ---- */

FcLinkAppResult fc_link_app_launch(const char* dir, char* reason, size_t reason_size) {
    if (dir == NULL || !fc_apps_id_valid(dir)) {
        if (reason != NULL && reason_size > 0) reason[0] = '\0';
        return FcLinkAppNotFound;
    }
    if (fc_power_is_locked()) {
        if (reason != NULL && reason_size > 0) reason[0] = '\0';
        return FcLinkAppLocked;
    }
    if (fc_ota_active()) {   // checked again on the desktop thread
        if (reason != NULL && reason_size > 0) reason[0] = '\0';
        return FcLinkAppBusy;
    }
    return submit(JobLaunch, dir, LAUNCH_WAIT_MS, reason, reason_size, NULL);
}

FcLinkAppResult fc_link_app_stop(bool* stopped) {
    if (stopped != NULL) *stopped = false;
    if (fc_power_is_locked()) return FcLinkAppLocked;
    if (fc_ota_active()) return FcLinkAppBusy;
    return submit(JobStop, NULL, STOP_WAIT_MS, NULL, 0, stopped);
}

FcLinkAppResult fc_link_app_enable(const char* dir) {
    if (dir == NULL || !fc_apps_id_valid(dir)) return FcLinkAppNotFound;
    return submit(JobEnable, dir, ENABLE_WAIT_MS, NULL, 0, NULL);
}

static bool data_path(const char* id, char* out, size_t size) {
    if (!fc_apps_id_valid(id)) return false;
    const int n = snprintf(out, size, "%s/%s", FC_APP_DATA_ROOT, id);
    return n > 0 && (size_t)n < size;
}

bool fc_link_app_state(const char* dir, FcLinkAppState* out) {
    if (out != NULL) memset(out, 0, sizeof(*out));
    if (dir == NULL || out == NULL) return false;
    FcAppRecord rec;
    if (!find_dir(dir, &rec, NULL)) return false;
    out->crashes = fc_app_guard_crashes(rec.id);
    out->disabled = fc_cg_disabled(out->crashes);
    char path[128];
    out->has_data = fc_status_card_mounted() && data_path(rec.id, path, sizeof(path)) && fc_apps_is_dir(path);
    return true;
}

esp_err_t fc_link_app_remove_data(const char* dir) {
    if (dir == NULL || !fc_apps_id_valid(dir)) return ESP_ERR_INVALID_ARG;
    if (!fc_status_card_mounted()) return ESP_ERR_INVALID_STATE;
    // The id from the manifest (as the scan reads it); a broken manifest gives the directory name.
    FcAppRecord rec;
    if (!find_dir(dir, &rec, NULL)) {
        const FcAppsEnv env = { .api_major = FC_API_VERSION_MAJOR, .api_minor = FC_API_VERSION_MINOR };
        fc_apps_scan_one(FC_SVC_APPS_DIR, dir, &env, &rec);
    }
    const char* id = fc_apps_id_valid(rec.id) ? rec.id : dir;
    char running[FC_APPS_ID_MAX + 1];
    if (fc_loader_running_dir(running, sizeof(running)) && (strcmp(running, dir) == 0 || strcmp(running, id) == 0)) {
        return ESP_ERR_INVALID_STATE;   // the running app owns that directory
    }
    char path[128];
    if (!data_path(id, path, sizeof(path))) return ESP_ERR_INVALID_ARG;
    if (!fc_apps_is_dir(path)) return ESP_OK;
    if (fc_apps_remove_tree(path) != 0) {
        fc_evlog("app data-remove %s failed", id);
        return ESP_FAIL;
    }
    fc_evlog("app data-removed %s", id);
    return ESP_OK;
}

void fc_link_app_changed(const char* dir, bool removed) {
    if (dir == NULL || !fc_apps_id_valid(dir)) return;
    // The id is the directory name (the scan rejects a manifest whose id differs).
    if (fc_app_guard_set(dir, 0)) fc_evlog("app crash-count %s cleared (%s)", dir, removed ? "removed" : "installed");
    fc_desktop_wake();   // the desktop thread writes the table
}
