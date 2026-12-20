/*
 * Firmware update over PicoLink and the crash-loop rollback (M4, design §4.3,
 * contract include_sys/pos_link_sys.h, boot side include_sys/pos_ota_guard.h).
 *
 * Session: check -> (pos_link asks the user) -> begin -> write ... -> finish ->
 * apply, or abort at any point before apply. One session at a time, every call
 * under s_lock. The image goes to esp_ota_get_next_update_partition() (ota_0 when
 * running from factory); the SHA-256 is computed while writing; finish checks the
 * hash, esp_ota_end(), project_name == "picoos", then sets the boot partition.
 * abort after finish points the boot partition back at the running image.
 *
 * Flash work runs on a worker thread with an internal-RAM stack: the link's HTTP
 * tasks have their stacks in PSRAM, and a flash write disables the cache
 * (spi_flash asserts esp_task_stack_is_sane_cache_disabled()). The worker lives
 * from begin to the end of the session (6 KB internal RAM during an update only).
 *
 * The screen: a progress page on the system canvas (title, version, percent, bar,
 * "请勿关机"), refreshed with Page on its middle area every 10 %. Inputs are
 * dropped meanwhile (pos_input.c) and PosPowerHoldOta keeps the device awake and
 * unlocked.
 *
 * Rollback: an RTC_NOINIT record counts crash resets (panic, watchdogs, brownout)
 * across software resets; a power-on clears it, and so does the desktop being up
 * for 30 s. From ota_0 / ota_1 at 3 the boot partition goes back to factory
 * (IDF erases otadata for that) and the device restarts; that boot logs it and
 * shows a notice.
 */
#include <stdio.h>
#include <string.h>

#include "esp_app_desc.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "pos_link_logic.h"
#include "pos_mutex.h"
#include "pos_ota_guard.h"
#include "pos_svc_internal.h"
#include "pos_svc_util.h"
#include "pos_thread.h"
#include "pos_ui_sys.h"
#include "psa/crypto.h"

static const char* TAG = POS_SVC_TAG;

#define WORKER_STACK 6144u
#define GUARD_CLEAR_MS (30u * 1000u)
#define GUARD_MAGIC 0x504F4F47u  // "POOG"

/* ---- Boot guard ---- */

typedef struct {
    uint32_t magic;
    uint32_t count;
    uint32_t rolled_back;  // set just before the rollback restart
    uint32_t crc;
} GuardRecord;

static RTC_NOINIT_ATTR GuardRecord s_guard;
static bool s_rolled_back;             // this boot is the fallback
static uint32_t s_rolled_count;
static bool s_guard_cleared;
static bool s_desktop_seen;
static uint32_t s_desktop_since_ms;

// Partition lookups, cached at boot (main task, internal stack).
static const esp_partition_t* s_running;
static const esp_partition_t* s_next;
static int s_slots;

static uint32_t guard_crc(const GuardRecord* r) { return pos_crc32_update(0, r, offsetof(GuardRecord, crc)); }
static bool guard_valid(void) { return s_guard.magic == GUARD_MAGIC && s_guard.crc == guard_crc(&s_guard); }

static void guard_store(uint32_t count, bool rolled_back) {
    s_guard.magic = GUARD_MAGIC;
    s_guard.count = count;
    s_guard.rolled_back = rolled_back ? 1u : 0u;
    s_guard.crc = guard_crc(&s_guard);
}

static PosResetKind reset_kind(esp_reset_reason_t r) {
    switch (r) {
    case ESP_RST_POWERON: return PosResetPowerOn;
    case ESP_RST_PANIC:
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT:
    case ESP_RST_BROWNOUT: return PosResetCrash;
    default: return PosResetOther;
    }
}

static bool is_ota_slot(const esp_partition_t* p) {
    return p != NULL && p->type == ESP_PARTITION_TYPE_APP && p->subtype >= ESP_PARTITION_SUBTYPE_APP_OTA_MIN &&
           p->subtype < ESP_PARTITION_SUBTYPE_APP_OTA_MAX;
}

void pos_ota_boot_guard(void) {
    s_running = esp_ota_get_running_partition();
    s_next = esp_ota_get_next_update_partition(NULL);
    s_slots = 0;
    esp_partition_iterator_t it = esp_partition_find(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_ANY, NULL);
    for (; it != NULL; it = esp_partition_next(it)) {
        if (is_ota_slot(esp_partition_get(it))) s_slots++;
    }
    esp_partition_iterator_release(it);
    if (s_slots == 0) s_next = NULL;  // not migrated: no OTA (factory only)

    const bool valid = guard_valid();
    const esp_reset_reason_t reason = esp_reset_reason();
    if (valid && s_guard.rolled_back != 0u && reason != ESP_RST_POWERON) {
        s_rolled_back = true;
        s_rolled_count = s_guard.count;
    }
    const uint32_t count = pos_ota_guard_count(valid, valid ? s_guard.count : 0u, reset_kind(reason));
    const bool on_ota = is_ota_slot(s_running);
    guard_store(s_rolled_back ? 0u : count, false);
    if (count > 0) {
        ESP_LOGW(TAG, "M4: crash counter %u (reset_reason=%d, running %s)", (unsigned)count, (int)reason,
                 pos_ota_running_label());
    }
    if (!pos_ota_guard_rollback(count, on_ota)) return;

    const esp_partition_t* factory =
        esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_FACTORY, NULL);
    if (factory == NULL) {
        ESP_LOGE(TAG, "M4: %u crashes in a row but no factory partition", (unsigned)count);
        return;
    }
    const esp_err_t err = esp_ota_set_boot_partition(factory);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "M4: rollback to factory failed: %s", esp_err_to_name(err));
        return;
    }
    ESP_LOGE(TAG, "M4: %u crashes in a row on %s, back to factory", (unsigned)count, pos_ota_running_label());
    guard_store(count, true);
    esp_restart();
}

bool pos_ota_rolled_back(void) { return s_rolled_back; }

const char* pos_ota_running_label(void) {
    if (s_running == NULL) s_running = esp_ota_get_running_partition();
    if (s_running == NULL) return "factory";
    switch (s_running->subtype) {
    case ESP_PARTITION_SUBTYPE_APP_OTA_0: return "ota_0";
    case ESP_PARTITION_SUBTYPE_APP_OTA_1: return "ota_1";
    default: return "factory";
    }
}

int pos_ota_slot_count(void) { return s_slots; }

void pos_ota_runtime_start(void) {
    if (!s_rolled_back) return;
    pos_evlog("ota rollback to factory after %u crashes", (unsigned)s_rolled_count);
    pos_notice_set("新系统连续出错，已退回出厂系统");
}

void pos_ota_poll(uint32_t now_ms) {
    if (s_guard_cleared) return;
    if (!s_desktop_seen) {
        if (pos_gui_owner() != PosGuiDesktop || pos_power_is_locked()) return;
        s_desktop_seen = true;
        s_desktop_since_ms = now_ms;
        return;
    }
    if (!pos_ms_elapsed(now_ms, s_desktop_since_ms, GUARD_CLEAR_MS)) return;
    s_guard_cleared = true;
    if (guard_valid() && s_guard.count != 0u) ESP_LOGI(TAG, "M4: crash counter cleared");
    guard_store(0, false);
}

/* ---- Session ---- */

typedef enum {
    JobNone = 0,
    JobBegin,
    JobWrite,
    JobEnd,
    JobDesc,
    JobSetBoot,
    JobAbort,
    JobQuit,
} JobKind;

typedef struct {
    bool open;                  // begun, not dropped
    bool ended;                 // esp_ota_end() called (handle gone)
    bool finished;              // verified, boot partition set
    bool applying;
    uint32_t size;
    uint32_t written;
    int tenths;                 // last tenth drawn
    uint8_t sha[32];
    char version[24];
    esp_ota_handle_t handle;
    psa_hash_operation_t* hash; // PSRAM
    esp_app_desc_t* desc;       // PSRAM
    // worker
    PosThread* worker;
    PosSemaphore* go;
    PosSemaphore* done;
    JobKind job;
    const void* job_data;
    size_t job_len;
    const esp_partition_t* job_part;
    esp_err_t job_err;
} OtaSession;

static PosMutex* s_lock;
static OtaSession s_ota;
static volatile bool s_active;  // open or applying, read without the lock

bool pos_ota_active(void) { return s_active; }

static int32_t worker_main(void* ctx) {
    (void)ctx;
    for (;;) {
        (void)pos_semaphore_acquire(s_ota.go, POS_FOREVER);
        esp_err_t err = ESP_OK;
        const JobKind job = s_ota.job;
        switch (job) {
        case JobBegin: err = esp_ota_begin(s_ota.job_part, s_ota.size, &s_ota.handle); break;
        case JobWrite: err = esp_ota_write(s_ota.handle, s_ota.job_data, s_ota.job_len); break;
        case JobEnd: err = esp_ota_end(s_ota.handle); break;
        case JobDesc: err = esp_ota_get_partition_description(s_ota.job_part, s_ota.desc); break;
        case JobSetBoot: err = esp_ota_set_boot_partition(s_ota.job_part); break;
        case JobAbort: err = esp_ota_abort(s_ota.handle); break;
        default: break;
        }
        s_ota.job_err = err;
        (void)pos_semaphore_release(s_ota.done);
        if (job == JobQuit) return 0;
    }
}

// Run one flash job on the worker and wait for it.
static esp_err_t run(JobKind job, const esp_partition_t* part, const void* data, size_t len) {
    if (s_ota.worker == NULL) return ESP_ERR_INVALID_STATE;
    s_ota.job = job;
    s_ota.job_part = part;
    s_ota.job_data = data;
    s_ota.job_len = len;
    (void)pos_semaphore_release(s_ota.go);
    (void)pos_semaphore_acquire(s_ota.done, POS_FOREVER);
    return s_ota.job_err;
}

static bool worker_start(void) {
    if (s_ota.go == NULL) s_ota.go = pos_semaphore_alloc(1, 0);
    if (s_ota.done == NULL) s_ota.done = pos_semaphore_alloc(1, 0);
    if (s_ota.go == NULL || s_ota.done == NULL) return false;
    const PosThreadConfig cfg = {
        .name = "ota_flash",
        .stack_size = WORKER_STACK,
        .priority = PosPriorityNormal,
        .core = POS_CORE_ANY,
        .app_id = POS_APP_NONE,
    };
    s_ota.worker = pos_thread_start(&cfg, worker_main, NULL);
    return s_ota.worker != NULL;
}

static void worker_stop(void) {
    if (s_ota.worker == NULL) return;
    (void)run(JobQuit, NULL, NULL, 0);
    if (pos_thread_join(s_ota.worker, 1000, NULL) == PosOk) pos_thread_free(s_ota.worker);
    s_ota.worker = NULL;
}

static void session_lock(void) {
    if (s_lock == NULL) s_lock = pos_mutex_alloc();  // first use comes from one thread (link) only
    (void)pos_mutex_acquire(s_lock, POS_FOREVER);
}

static void session_unlock(void) { (void)pos_mutex_release(s_lock); }

/* ---- Progress page (system canvas) ---- */

#define PG_TITLE_Y 300
#define PG_VERSION_Y 384
#define PG_PCT_Y 520
#define PG_PCT_SIZE 112
#define PG_BAR_X 90
#define PG_BAR_Y 690
#define PG_BAR_W 504
#define PG_BAR_H 32
#define PG_HINT_Y 770
#define PG_HINT_SIZE 34
#define PG_SUB_Y 830
#define PG_SUB_SIZE 26
/// Refreshed area (Page) every 10 %: percent, bar, hint and sub line.
#define PG_AREA                                                                       \
    ((PosRect){ 48, (int16_t)(PG_PCT_Y - 8), (int16_t)(POS_SVC_SCREEN_W - 96),         \
                (int16_t)(PG_SUB_Y + PG_SUB_SIZE + 16 - (PG_PCT_Y - 8)) })

static void pg_center(PosCanvas* c, int y, int size, PosFontStyle style, uint8_t gray, const char* text) {
    pos_text_draw_box(c, (PosRect){ 0, (int16_t)y, POS_SVC_SCREEN_W, (int16_t)(size + 8) }, size, style, gray,
                      PosAlignCenter, text);
}

// The variable part: percent, bar, two text lines.
static void pg_body(PosCanvas* c, int tenths, const char* hint, const char* sub) {
    const PosRect a = PG_AREA;
    pos_canvas_fill_rect(c, a.x, a.y, a.w, a.h, POS_GRAY_WHITE);
    char pct[8];
    snprintf(pct, sizeof(pct), "%d%%", tenths * 10);
    pg_center(c, PG_PCT_Y, PG_PCT_SIZE, PosFontBold, POS_GRAY_BLACK, pct);
    pos_canvas_round_rect(c, PG_BAR_X, PG_BAR_Y, PG_BAR_W, PG_BAR_H, PG_BAR_H / 2, 3, POS_GRAY_BLACK);
    const int inner = PG_BAR_W - 12;
    const int fill = inner * tenths / 10;
    if (fill > 0) pos_canvas_round_rect(c, PG_BAR_X + 6, PG_BAR_Y + 6, fill, PG_BAR_H - 12, (PG_BAR_H - 12) / 2, 0, POS_GRAY_BLACK);
    pg_center(c, PG_HINT_Y, PG_HINT_SIZE, PosFontBold, POS_GRAY_BLACK, hint);
    pg_center(c, PG_SUB_Y, PG_SUB_SIZE, PosFontRegular, 4, sub);
}

static void pg_show(void) {
    PosCanvas* c = pos_gui_canvas(PosGuiSystem);
    if (c == NULL) return;
    pos_canvas_clear(c, POS_GRAY_WHITE);
    pg_center(c, PG_TITLE_Y, 48, PosFontBold, POS_GRAY_BLACK, "系统升级");
    char ver[48];
    snprintf(ver, sizeof(ver), "新版本 %s", s_ota.version);
    pg_center(c, PG_VERSION_Y, 30, PosFontRegular, 4, ver);
    pg_body(c, 0, "请勿关机", "正在准备…");
    (void)pos_gui_show_page(PosGuiSystem);
}

static void pg_update(int tenths, const char* hint, const char* sub) {
    PosCanvas* c = pos_gui_canvas(PosGuiSystem);
    if (c == NULL) return;
    pg_body(c, tenths, hint, sub);
    const PosRect a = PG_AREA;
    (void)pos_gui_update(PosGuiSystem, PosRefreshPage, &a);
}

/* ---- API ---- */

static void fill_check(PosOtaCheckIn* in, uint32_t size) {
    PosSysStatus st;
    pos_sys_status(&st);
    *in = (PosOtaCheckIn){
        .locked = pos_power_is_locked(),
        .busy = pos_loader_running() || s_ota.open || s_ota.applying || pos_gui_owner() != PosGuiDesktop,
        .has_slot = s_next != NULL,
        .slot_bytes = s_next != NULL ? (uint32_t)s_next->size : 0u,
        .size = size,
        .battery_valid = st.battery_valid,
        .battery_pct = st.battery_percent,
        .on_power = st.battery_valid && (st.charging || st.charge_full),
    };
}

PosOtaResult pos_ota_check(uint32_t size) {
    session_lock();
    PosOtaCheckIn in;
    fill_check(&in, size);
    session_unlock();
    return pos_ota_precheck(&in);
}

// Everything back to "no session". Caller holds the lock.
static void drop(const char* why, bool notice) {
    if (!s_ota.open) return;
    if (!s_ota.ended) (void)run(JobAbort, NULL, NULL, 0);
    if (s_ota.finished && s_running != NULL) {
        // The new image was made the boot image: point it back at this one.
        const esp_err_t err = run(JobSetBoot, s_running, NULL, 0);
        if (err != ESP_OK) ESP_LOGE(TAG, "M4: ota restore boot partition: %s", esp_err_to_name(err));
    }
    worker_stop();
    if (s_ota.hash != NULL) {
        (void)psa_hash_abort(s_ota.hash);
        pos_svc_psram_free(s_ota.hash);
        s_ota.hash = NULL;
    }
    pos_svc_psram_free(s_ota.desc);
    s_ota.desc = NULL;
    s_ota.open = false;
    s_ota.ended = false;
    s_ota.finished = false;
    s_active = false;
    pos_power_release(PosPowerHoldOta);
    pos_evlog("ota aborted (%s) written=%u/%u", why, (unsigned)s_ota.written, (unsigned)s_ota.size);
    if (pos_gui_owner() == PosGuiSystem && !pos_power_is_locked()) (void)pos_gui_show_page(PosGuiDesktop);
    if (notice) pos_notice_set("系统升级没有完成，仍使用当前版本");
}

PosOtaResult pos_ota_begin(uint32_t size, const uint8_t sha256[32], const char* version) {
    if (sha256 == NULL) return PosOtaBadHash;
    session_lock();
    PosOtaCheckIn in;
    fill_check(&in, size);
    PosOtaResult res = pos_ota_precheck(&in);
    if (res != PosOtaOk) {
        session_unlock();
        return res;
    }
    memset(&s_ota.sha, 0, sizeof(s_ota.sha));
    memcpy(s_ota.sha, sha256, sizeof(s_ota.sha));
    pos_utf8_copy(s_ota.version, sizeof(s_ota.version), version != NULL ? version : "");
    for (char* p = s_ota.version; *p != '\0'; p++) {
        if ((unsigned char)*p < 0x20 || *p == 0x7F) *p = ' ';
    }
    s_ota.size = size;
    s_ota.written = 0;
    s_ota.tenths = 0;
    s_ota.ended = false;
    s_ota.finished = false;
    s_ota.applying = false;
    s_ota.hash = pos_svc_psram_alloc(sizeof(psa_hash_operation_t));
    s_ota.desc = pos_svc_psram_alloc(sizeof(esp_app_desc_t));
    bool ok = s_ota.hash != NULL && s_ota.desc != NULL;
    if (ok) {
        *s_ota.hash = psa_hash_operation_init();
        ok = psa_hash_setup(s_ota.hash, PSA_ALG_SHA_256) == PSA_SUCCESS;
    }
    if (!ok || !worker_start()) {
        if (s_ota.hash != NULL) (void)psa_hash_abort(s_ota.hash);
        pos_svc_psram_free(s_ota.hash);
        pos_svc_psram_free(s_ota.desc);
        s_ota.hash = NULL;
        s_ota.desc = NULL;
        worker_stop();
        session_unlock();
        ESP_LOGE(TAG, "M4: ota begin: out of memory");
        return PosOtaIo;
    }
    s_ota.open = true;
    s_active = true;
    pos_power_hold(PosPowerHoldOta);
    pos_link_prompt_system_close("ota");
    pos_evlog("ota begin size=%u to=%s version=%s", (unsigned)size, s_next->label, s_ota.version);
    pg_show();
    const esp_err_t err = run(JobBegin, s_next, NULL, 0);  // erases `size` bytes of the slot
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "M4: esp_ota_begin: %s", esp_err_to_name(err));
        s_ota.ended = true;  // no handle
        drop("begin", true);
        session_unlock();
        return PosOtaIo;
    }
    pg_update(0, "请勿关机", "正在接收新系统");
    session_unlock();
    return PosOtaOk;
}

PosOtaResult pos_ota_write(const void* data, size_t len) {
    session_lock();
    if (!s_ota.open || s_ota.ended) {
        session_unlock();
        return PosOtaBusy;  // no session to write to
    }
    if (len == 0) {
        session_unlock();
        return PosOtaOk;
    }
    if (data == NULL || len > s_ota.size - s_ota.written) {
        drop("too many bytes", true);
        session_unlock();
        return PosOtaBadImage;
    }
    const esp_err_t err = run(JobWrite, NULL, data, len);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "M4: esp_ota_write: %s", esp_err_to_name(err));
        drop("write", true);
        session_unlock();
        return err == ESP_ERR_OTA_VALIDATE_FAILED ? PosOtaBadImage : PosOtaIo;
    }
    (void)psa_hash_update(s_ota.hash, data, len);
    s_ota.written += (uint32_t)len;
    const int tenths = pos_ota_tenths(s_ota.written, s_ota.size);
    if (tenths != s_ota.tenths) {
        s_ota.tenths = tenths;
        pg_update(tenths, "请勿关机", tenths < 10 ? "正在接收新系统" : "正在校验…");
    }
    session_unlock();
    return PosOtaOk;
}

PosOtaResult pos_ota_finish(void) {
    session_lock();
    if (!s_ota.open || s_ota.ended) {
        session_unlock();
        return PosOtaBusy;
    }
    if (s_ota.written != s_ota.size) {
        drop("short image", true);
        session_unlock();
        return PosOtaBadImage;
    }
    uint8_t got[32];
    size_t got_len = 0;
    const psa_status_t hs = psa_hash_finish(s_ota.hash, got, sizeof(got), &got_len);
    if (hs != PSA_SUCCESS || got_len != sizeof(got) || memcmp(got, s_ota.sha, sizeof(got)) != 0) {
        drop("sha256", true);
        session_unlock();
        return PosOtaBadHash;
    }
    esp_err_t err = run(JobEnd, NULL, NULL, 0);
    s_ota.ended = true;
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "M4: esp_ota_end: %s", esp_err_to_name(err));
        drop("image", true);
        session_unlock();
        return err == ESP_ERR_OTA_VALIDATE_FAILED || err == ESP_ERR_INVALID_ARG ? PosOtaBadImage : PosOtaIo;
    }
    err = run(JobDesc, s_next, NULL, 0);
    if (err != ESP_OK || !pos_ota_project_ok(s_ota.desc->project_name, sizeof(s_ota.desc->project_name))) {
        drop("project name", true);
        session_unlock();
        return PosOtaBadImage;
    }
    err = run(JobSetBoot, s_next, NULL, 0);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "M4: esp_ota_set_boot_partition: %s", esp_err_to_name(err));
        drop("set boot", true);
        session_unlock();
        return PosOtaIo;
    }
    s_ota.finished = true;
    char ver[40];
    snprintf(ver, sizeof(ver), "%.31s", s_ota.desc->version);
    pos_evlog("ota verified %s version=%s", s_next->label, ver);
    pg_update(10, "校验通过", "即将重启");
    session_unlock();
    return PosOtaOk;
}

void pos_ota_abort(void) {
    if (s_lock == NULL) return;  // never begun
    session_lock();
    if (!s_ota.applying) drop("abort", true);
    session_unlock();
}

esp_err_t pos_ota_apply(uint32_t delay_ms) {
    session_lock();
    if (!s_ota.open || !s_ota.finished || s_ota.applying) {
        session_unlock();
        return ESP_ERR_INVALID_STATE;
    }
    s_ota.applying = true;
    worker_stop();  // nothing left to write; the restart takes the rest
    pos_evlog("ota apply restart in %u ms", (unsigned)delay_ms);
    pg_update(10, "正在重启", "");
    session_unlock();
    pos_sys_schedule_restart(delay_ms, "ota");
    return ESP_OK;
}
