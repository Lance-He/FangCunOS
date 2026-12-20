/*
 * M5 system side (docs/03_design/M5_实施规格.md §4, §5, §6.1):
 *
 *   crash guard   the table of consecutive crashes / hangs (logic/pos_app_guard.c)
 *                 in NVS picoos_apps/crash. Changes are made in RAM and written
 *                 by pos_app_guard_flush() from a thread with a known stack
 *                 (boot, the desktop thread, the input thread before a power-down);
 *                 never from the app thread or the link worker.
 *   resume        NVS picoos_apps/resume: written before an automatic soft /
 *                 power-off sleep closes the app in front; read and erased at
 *                 boot, the app started once the desktop is up.
 *   link jobs     pos_link_app_launch / stop / enable hand their work to the
 *                 desktop thread (pos_loader_launch is desktop-thread only): the
 *                 desktop runs it inside pos_desktop_next_event() and the link
 *                 worker waits for the outcome. One job at a time.
 */
#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "nvs.h"
#include "pos_app_guard.h"
#include "pos_mutex.h"
#include "pos_services_app.h"
#include "pos_svc_internal.h"
#include "pos_svc_util.h"

static const char* TAG = POS_SVC_TAG;

#define APPS_NVS_NAMESPACE "picoos_apps"
#define KEY_CRASH "crash"
#define KEY_RESUME "resume"

#define LAUNCH_WAIT_MS 8000u   // contract: pos_link_app_launch blocks for at most 8 s
#define STOP_WAIT_MS 5000u     // the 3 s close plus the desktop finishing what it was doing
#define ENABLE_WAIT_MS 3000u

/* ---- Crash guard ---- */

static PosMutex* s_lock;          // the table, the dirty flag
static PosCgTable s_table;
static bool s_dirty;
static char s_resume[POS_APPS_ID_MAX + 1];   // taken at boot, started once the desktop is up
static bool s_desktop_up;

static void lock(void) { (void)pos_mutex_acquire(s_lock, POS_FOREVER); }
static void unlock(void) { (void)pos_mutex_release(s_lock); }

static void load_table(void) {
    nvs_handle_t h;
    pos_cg_init(&s_table);
    if (nvs_open(APPS_NVS_NAMESPACE, NVS_READONLY, &h) != ESP_OK) return;
    uint8_t blob[POS_CG_BLOB_MAX];
    size_t len = sizeof(blob);
    const esp_err_t err = nvs_get_blob(h, KEY_CRASH, blob, &len);
    nvs_close(h);
    if (err == ESP_OK && !pos_cg_decode(&s_table, blob, len)) {
        ESP_LOGW(TAG, "M5: crash table unreadable, starting empty");
        s_dirty = true;   // replace the bad blob
    }
}

void pos_app_guard_flush(void) {
    if (s_lock == NULL) return;
    lock();
    if (s_dirty) {
        uint8_t blob[POS_CG_BLOB_MAX];
        const size_t len = pos_cg_encode(&s_table, blob, sizeof(blob));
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

uint8_t pos_app_guard_crashes(const char* id) {
    if (s_lock == NULL || id == NULL) return 0;
    lock();
    const uint8_t n = pos_cg_get(&s_table, pos_cg_id_crc(id));
    unlock();
    return n;
}

bool pos_app_guard_bump(const char* id) {
    if (s_lock == NULL || id == NULL || id[0] == '\0') return false;
    lock();
    const uint32_t key = pos_cg_id_crc(id);
    const uint8_t before = pos_cg_get(&s_table, key);
    const uint8_t now = pos_cg_bump(&s_table, key);
    s_dirty = true;
    unlock();
    pos_evlog("app crash-count %s n=%u", id, (unsigned)now);
    const bool disabled_now = !pos_cg_disabled(before) && pos_cg_disabled(now);
    if (disabled_now) pos_evlog("app disabled %s crashes=%u", id, (unsigned)now);
    return disabled_now;
}

bool pos_app_guard_set(const char* id, uint8_t crashes) {
    if (s_lock == NULL || id == NULL || id[0] == '\0') return false;
    lock();
    const bool changed = pos_cg_set(&s_table, pos_cg_id_crc(id), crashes);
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

void pos_app_resume_note_sleep(PosResumeWhy why, bool app_in_front) {
    char dir[POS_APPS_ID_MAX + 1];
    if (!pos_resume_should_record(why, app_in_front) || !pos_loader_running_dir(dir, sizeof(dir))) return;
    nvs_handle_t h;
    esp_err_t err = nvs_open(APPS_NVS_NAMESPACE, NVS_READWRITE, &h);
    if (err == ESP_OK) {
        err = nvs_set_str(h, KEY_RESUME, dir);
        if (err == ESP_OK) err = nvs_commit(h);
        nvs_close(h);
    }
    if (err == ESP_OK) {
        pos_evlog("app resume-saved %s", dir);
    } else {
        ESP_LOGW(TAG, "M5: resume save: %s", esp_err_to_name(err));
    }
}

void pos_app_resume_forget(void) {
    nvs_handle_t h;
    if (nvs_open(APPS_NVS_NAMESPACE, NVS_READWRITE, &h) != ESP_OK) return;
    if (nvs_erase_key(h, KEY_RESUME) == ESP_OK) {
        (void)nvs_commit(h);
        pos_evlog("app resume-dropped");
    }
    nvs_close(h);
}

static void jobs_init(void);

void pos_app_guard_init(void) {
    if (s_lock == NULL) s_lock = pos_mutex_alloc();
    jobs_init();
    if (s_lock == NULL) return;
    load_table();
    if (s_dirty) pos_app_guard_flush();
    // Erase first, start later (spec §5): an app that crashes at once cannot loop.
    const PosResumeStore store = { .read = nvs_resume_read, .erase = nvs_resume_erase };
    if (pos_resume_take(&store, NULL, s_resume, sizeof(s_resume))) pos_evlog("app resume-pending %s", s_resume);
}

/* ---- App control ops (desktop thread) ---- */

static bool find_dir(const char* dir, PosAppRecord* rec, int* index) {
    const int n = pos_apps_count();
    for (int i = 0; i < n; i++) {
        if (pos_apps_record(i, rec) && strcmp(rec->dir, dir) == 0) {
            if (index != NULL) *index = i;
            return true;
        }
    }
    return false;
}

static bool op_find(void* ctx, const char* dir, PosAppCtlApp* out) {
    (void)ctx;
    PosAppRecord rec;
    int index = -1;
    if (!find_dir(dir, &rec, &index)) return false;
    out->index = index;
    out->runnable = rec.runnable;
    out->disabled = pos_cg_disabled(pos_app_guard_crashes(rec.id));
    pos_utf8_copy(out->reason, sizeof(out->reason), rec.reason);
    return true;
}

static bool op_running_dir(void* ctx, char* out, size_t out_size) {
    (void)ctx;
    return pos_loader_running_dir(out, out_size);
}

static bool op_close_app(void* ctx, uint32_t timeout_ms) {
    (void)ctx;
    return pos_loader_exit_and_wait("link", timeout_ms);
}

static bool op_launch(void* ctx, int index, char* reason, size_t reason_size) {
    (void)ctx;
    return pos_loader_launch(index, reason, reason_size) == ESP_OK;
}

static void op_enable(void* ctx, int index) {
    (void)ctx;
    (void)pos_apps_set_enabled(index, true);
}

static const PosAppCtlOps k_ops = {
    .find = op_find,
    .running_dir = op_running_dir,
    .close_app = op_close_app,
    .launch = op_launch,
    .enable = op_enable,
};

/* ---- Link jobs ---- */

typedef enum { JobIdle = 0, JobPending, JobRunning, JobDone, JobAbandoned } JobState;
typedef enum { JobLaunch = 0, JobStop, JobEnable } JobKind;

static PosMutex* s_job_lock;
static PosSemaphore* s_job_done;
static JobState s_job_state;
static struct {
    JobKind kind;
    char dir[POS_APPS_ID_MAX + 1];
    PosLinkAppResult result;
    char reason[96];
    bool stopped;
} s_job;

static void jobs_init(void) {
    if (s_job_lock == NULL) s_job_lock = pos_mutex_alloc();
    if (s_job_done == NULL) s_job_done = pos_semaphore_alloc(1, 0);
}

static void job_lock(void) { (void)pos_mutex_acquire(s_job_lock, POS_FOREVER); }
static void job_unlock(void) { (void)pos_mutex_release(s_job_lock); }

static bool jobs_ready(void) { return s_job_lock != NULL && s_job_done != NULL; }

static void run_job(void) {
    const bool locked = pos_power_is_locked();
    const bool updating = pos_ota_active();   // as remote input: refused while an update runs
    switch (s_job.kind) {
    case JobLaunch:
        s_job.result =
            pos_appctl_launch(&k_ops, NULL, locked, updating, s_job.dir, s_job.reason, sizeof(s_job.reason));
        if (s_job.result == PosLinkAppOk) pos_desktop_post_sys(PosSysEventStatus);   // the desktop notes the app
        break;
    case JobStop: s_job.result = pos_appctl_stop(&k_ops, NULL, locked, updating, &s_job.stopped); break;
    case JobEnable: s_job.result = pos_appctl_enable(&k_ops, NULL, s_job.dir); break;
    }
}

static PosLinkAppResult submit(JobKind kind, const char* dir, uint32_t wait_ms, char* reason, size_t reason_size,
                               bool* stopped) {
    if (reason != NULL && reason_size > 0) reason[0] = '\0';
    if (stopped != NULL) *stopped = false;
    if (!jobs_ready()) return PosLinkAppBusy;
    job_lock();
    if (s_job_state != JobIdle) {   // the previous job has not finished yet
        job_unlock();
        return PosLinkAppBusy;
    }
    (void)pos_semaphore_acquire(s_job_done, 0);   // a stale signal of an abandoned job
    memset(&s_job, 0, sizeof(s_job));
    s_job.kind = kind;
    if (dir != NULL) pos_utf8_copy(s_job.dir, sizeof(s_job.dir), dir);
    s_job_state = JobPending;
    job_unlock();
    pos_desktop_wake();

    const uint32_t t0 = pos_svc_millis();
    for (;;) {
        const uint32_t spent = pos_svc_millis() - t0;
        if (spent < wait_ms) (void)pos_semaphore_acquire(s_job_done, wait_ms - spent);
        job_lock();
        if (s_job_state == JobDone) {
            const PosLinkAppResult r = s_job.result;
            if (reason != NULL && reason_size > 0) pos_utf8_copy(reason, reason_size, s_job.reason);
            if (stopped != NULL) *stopped = s_job.stopped;
            s_job_state = JobIdle;
            job_unlock();
            return r;
        }
        if (pos_svc_millis() - t0 >= wait_ms) {
            // Not started: cancelled. Started: it finishes on its own; the answer is dropped.
            s_job_state = s_job_state == JobPending ? JobIdle : JobAbandoned;
            job_unlock();
            pos_evlog("link app job %d: desktop did not answer in %u ms", (int)kind, (unsigned)wait_ms);
            return PosLinkAppBusy;
        }
        job_unlock();
    }
}

void pos_app_ctl_desktop_poll(void) {
    if (!s_desktop_up) {
        // The desktop is up (its first wait for an event): start the app to resume.
        s_desktop_up = true;
        if (s_resume[0] != '\0') {
            const PosResumeResult r = pos_appctl_resume(&k_ops, NULL, s_resume);
            pos_evlog("app resume %s result=%d", s_resume, (int)r);
            if (r == PosResumeLaunched) pos_desktop_post_sys(PosSysEventStatus);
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
            (void)pos_semaphore_release(s_job_done);
        }
    }
    pos_app_guard_flush();
}

/* ---- pos_link_sys.h (M5) ---- */

PosLinkAppResult pos_link_app_launch(const char* dir, char* reason, size_t reason_size) {
    if (dir == NULL || !pos_apps_id_valid(dir)) {
        if (reason != NULL && reason_size > 0) reason[0] = '\0';
        return PosLinkAppNotFound;
    }
    if (pos_power_is_locked()) {
        if (reason != NULL && reason_size > 0) reason[0] = '\0';
        return PosLinkAppLocked;
    }
    if (pos_ota_active()) {   // checked again on the desktop thread
        if (reason != NULL && reason_size > 0) reason[0] = '\0';
        return PosLinkAppBusy;
    }
    return submit(JobLaunch, dir, LAUNCH_WAIT_MS, reason, reason_size, NULL);
}

PosLinkAppResult pos_link_app_stop(bool* stopped) {
    if (stopped != NULL) *stopped = false;
    if (pos_power_is_locked()) return PosLinkAppLocked;
    if (pos_ota_active()) return PosLinkAppBusy;
    return submit(JobStop, NULL, STOP_WAIT_MS, NULL, 0, stopped);
}

PosLinkAppResult pos_link_app_enable(const char* dir) {
    if (dir == NULL || !pos_apps_id_valid(dir)) return PosLinkAppNotFound;
    return submit(JobEnable, dir, ENABLE_WAIT_MS, NULL, 0, NULL);
}

static bool data_path(const char* id, char* out, size_t size) {
    if (!pos_apps_id_valid(id)) return false;
    const int n = snprintf(out, size, "%s/%s", POS_APP_DATA_ROOT, id);
    return n > 0 && (size_t)n < size;
}

bool pos_link_app_state(const char* dir, PosLinkAppState* out) {
    if (out != NULL) memset(out, 0, sizeof(*out));
    if (dir == NULL || out == NULL) return false;
    PosAppRecord rec;
    if (!find_dir(dir, &rec, NULL)) return false;
    out->crashes = pos_app_guard_crashes(rec.id);
    out->disabled = pos_cg_disabled(out->crashes);
    char path[128];
    out->has_data = pos_status_card_mounted() && data_path(rec.id, path, sizeof(path)) && pos_apps_is_dir(path);
    return true;
}

esp_err_t pos_link_app_remove_data(const char* dir) {
    if (dir == NULL || !pos_apps_id_valid(dir)) return ESP_ERR_INVALID_ARG;
    if (!pos_status_card_mounted()) return ESP_ERR_INVALID_STATE;
    // The id from the manifest (as the scan reads it); a broken manifest gives the directory name.
    PosAppRecord rec;
    if (!find_dir(dir, &rec, NULL)) {
        const PosAppsEnv env = { .api_major = POS_API_VERSION_MAJOR, .api_minor = POS_API_VERSION_MINOR };
        pos_apps_scan_one(POS_SVC_APPS_DIR, dir, &env, &rec);
    }
    const char* id = pos_apps_id_valid(rec.id) ? rec.id : dir;
    char running[POS_APPS_ID_MAX + 1];
    if (pos_loader_running_dir(running, sizeof(running)) && (strcmp(running, dir) == 0 || strcmp(running, id) == 0)) {
        return ESP_ERR_INVALID_STATE;   // the running app owns that directory
    }
    char path[128];
    if (!data_path(id, path, sizeof(path))) return ESP_ERR_INVALID_ARG;
    if (!pos_apps_is_dir(path)) return ESP_OK;
    if (pos_apps_remove_tree(path) != 0) {
        pos_evlog("app data-remove %s failed", id);
        return ESP_FAIL;
    }
    pos_evlog("app data-removed %s", id);
    return ESP_OK;
}

void pos_link_app_changed(const char* dir, bool removed) {
    if (dir == NULL || !pos_apps_id_valid(dir)) return;
    // The id is the directory name (the scan rejects a manifest whose id differs).
    if (pos_app_guard_set(dir, 0)) pos_evlog("app crash-count %s cleared (%s)", dir, removed ? "removed" : "installed");
    pos_desktop_wake();   // the desktop thread writes the table
}
