/*
 * loader service: run one app from the card (M2 spec §6.5).
 *
 *   launch: checks -> app heap inside the 3 MB PSRAM block -> symbols from the
 *           whitelist only (fc_api_resolve) -> streaming relocation from the
 *           file into PSRAM (the M0 spike's way) -> crash marker -> screen to the
 *           app -> app thread on core 1 -> esp_elf_request().
 *   exit:   app_main returns -> everything released, desktop back.
 *   close:  middle key / card removed -> FcEventExit; no return within 3 s ->
 *           "app hung", device restart. Threads are never killed (plan R5).
 *   M5:     crash guard (fc_app_ctl.c): a crash or hang counts one, a normal
 *           return clears the count, 2 in a row disable the app (spec §4); a
 *           link stop / launch waits 3 s without the restart (spec §6.1); the
 *           app's files are closed whenever it ends (fc_api_files_close_all).
 */
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#include "esp_attr.h"
#include "esp_elf.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "multi_heap.h"
#include "fc_api_sys.h"
#include "fc_evq.h"
#include "fc_hal_display.h"
#include "fc_hal_power.h"
#include "fc_hal_storage.h"
#include "fc_mutex.h"
#include "fc_services_app.h"
#include "fc_sound_sys.h"
#include "fc_svc_internal.h"
#include "fc_svc_util.h"
#include "fc_thread.h"
#include "fc_ui_sys.h"

static const char* TAG = FC_SVC_TAG;

#define APP_REGION_BYTES (3u * 1024u * 1024u)
#define EXIT_GRACE_MS 3000u
#define ELF_VBUF_BYTES 4096
#define CRC_CHUNK_BYTES 4096

/* ---- Crash marker: survives the software reset that ends a hung or crashed app ---- */

#define MARKER_MAGIC 0x504F5341u  // "POSA"

typedef enum {
    MarkerRunning = 1,
    MarkerHung = 2,
    MarkerCrashed = 3,
} MarkerState;

typedef struct {
    uint32_t magic;
    uint32_t state;
    char id[FC_APPS_ID_MAX + 1];
    char name[FC_APPS_NAME_MAX + 1];
    uint32_t counted;      // M5: the hang was already counted (a 3 s wait without restart)
    uint32_t crc;
} CrashMarker;

static RTC_NOINIT_ATTR CrashMarker s_marker;

static uint32_t marker_crc(const CrashMarker* m) { return fc_crc32_update(0, m, offsetof(CrashMarker, crc)); }

static void marker_write(MarkerState state) {
    s_marker.state = state;
    s_marker.magic = MARKER_MAGIC;
    s_marker.crc = marker_crc(&s_marker);
}

static void marker_clear(void) { memset(&s_marker, 0, sizeof(s_marker)); }

static bool marker_valid(void) {
    if (s_marker.magic != MARKER_MAGIC || s_marker.crc != marker_crc(&s_marker)) return false;
    s_marker.id[sizeof(s_marker.id) - 1] = '\0';
    s_marker.name[sizeof(s_marker.name) - 1] = '\0';
    return s_marker.state >= MarkerRunning && s_marker.state <= MarkerCrashed;
}

/* ---- State ---- */

typedef struct {
    FcMutex* lock;            // guards the fields below
    FcSemaphore* signal;      // something was queued (or exit requested)
    FcEvq q;
    volatile bool running;
    bool exit_requested;
    bool exit_delivered;
    bool exit_soft;            // M5: requested by a waiter that never restarts (shutdown, sleep, link)
    uint32_t exit_since_ms;
    char id[FC_APPS_ID_MAX + 1];
    char dir[FC_APPS_ID_MAX + 1];   // M5: install directory
    uint32_t perms;                  // M5: FC_APP_PERM_* of the manifest
    char name[FC_APPS_NAME_MAX + 1];
    multi_heap_handle_t heap;
    size_t heap_bytes;         // the app's share of the region (heap_kb)
    FcCanvas* canvas;
    esp_elf_t elf;
    FcThread* thread;
    int ret;
} AppState;

static AppState s_app;
static FcMutex* s_launch_lock;
static uint8_t* s_region;      // the 3 MB app heap block, NULL if it could not be had
static char s_missing[64];     // first symbol the resolver could not find
static int (*s_real_entry)(int argc, char* argv[]);

static void app_lock(void) { (void)fc_mutex_acquire(s_app.lock, FC_FOREVER); }
static void app_unlock(void) { (void)fc_mutex_release(s_app.lock); }

bool fc_loader_running(void) { return s_app.running; }

// M4 (fc_link_sys.h): the install directory (M5: its own field; equal to the id today).
bool fc_loader_running_dir(char* out, size_t out_size) {
    if (out != NULL && out_size > 0) out[0] = '\0';
    if (s_app.lock == NULL || !s_app.running) return false;
    app_lock();
    const bool running = s_app.running;
    if (running && out != NULL && out_size > 0) fc_utf8_copy(out, out_size, s_app.dir);
    app_unlock();
    return running;
}

void fc_loader_region(bool* running, uint32_t* used, uint32_t* total) {
    *running = false;
    *used = 0;
    *total = 0;
    if (s_app.lock == NULL) return;
    app_lock();
    *running = s_app.running;
    *used = s_app.running ? (uint32_t)s_app.heap_bytes : 0;
    app_unlock();
    *total = s_region != NULL ? APP_REGION_BYTES : 0;
}

// A software reset, not fc_hal_power_restart(): the PMU's HOST_REQUEST_RESET
// comes back as a power-on reset, which wipes RTC memory and with it the crash
// marker, so the "未响应" notice was lost (seen on the device, 2026-12-15). A
// software reset keeps RTC_NOINIT, like the panic reset that ends a crashed app.
static void __attribute__((noreturn)) restart_device(void) {
    fc_net_stop(2000);                 // Wi-Fi off before the reset (M2.2 spec §2)
    fc_card_speed_stop(1000);          // no half-written test file while unmounting
    (void)fc_hal_display_rails_off();  // panel rails down in the normal order
    (void)fc_hal_storage_unmount();    // land pending card writes (event log)
    esp_restart();
}

/* ---- Symbols: whitelist only (spec §6.6) ---- */

// elf_loader also asks for the app's own global definitions and falls back to
// them when this returns 0, so a miss is not necessarily fatal. Relocation stops
// right after the miss that is, so the last miss names the missing interface.
static uintptr_t resolve(const char* name) {
    const uintptr_t addr = fc_api_resolve(name);
    if (addr == 0 && name != NULL) fc_utf8_copy(s_missing, sizeof(s_missing), name);
    return addr;
}

/* ---- File-backed elf_source_t (from the M0 spike, main/m0/m0_spike_elf.c) ---- */

typedef struct {
    FILE* file;
    size_t size;
} ElfFile;

static size_t elf_file_size(void* ctx) { return ((const ElfFile*)ctx)->size; }

static int elf_file_read(void* ctx, size_t off, void* buf, size_t len) {
    ElfFile* f = ctx;
    if (off > LONG_MAX) return -EOVERFLOW;
    if (fseek(f->file, (long)off, SEEK_SET) != 0) return -EIO;
    return fread(buf, 1, len, f->file) == len ? 0 : -EIO;
}

// The loader calls this once on every return path of esp_elf_relocate_source().
static void elf_file_close(void* ctx) {
    ElfFile* f = ctx;
    if (f->file != NULL) {
        fclose(f->file);
        f->file = NULL;
    }
}

static bool file_crc32(const char* path, uint32_t* out) {
    FILE* f = fopen(path, "rb");
    if (f == NULL) return false;
    uint8_t* buf = fc_svc_psram_alloc(CRC_CHUNK_BYTES);
    bool ok = buf != NULL;
    uint32_t crc = 0;
    while (ok) {
        const size_t got = fread(buf, 1, CRC_CHUNK_BYTES, f);
        crc = fc_crc32_update(crc, buf, got);
        if (got < CRC_CHUNK_BYTES) {
            ok = ferror(f) == 0;
            break;
        }
    }
    fclose(f);
    fc_svc_psram_free(buf);
    *out = crc;
    return ok;
}

/* ---- App thread ---- */

static int entry_trampoline(int argc, char* argv[]) {
    // esp_elf_request() drops the entry's return value; keep it for the log.
    s_app.ret = s_real_entry(argc, argv);
    return s_app.ret;
}

static void finish_app(void) {
    fc_api_files_close_all();  // M5: whatever the app left open
    fc_sound_app_stop();  // M3.4: the app's sound ends with the app
    esp_elf_deinit(&s_app.elf);
    fc_gui_release_app();
    fc_gui_set_app_canvas(NULL);
    FcCanvas* canvas = s_app.canvas;
    app_lock();
    s_app.canvas = NULL;
    s_app.heap = NULL;  // the whole block is simply reused by the next app
    s_app.heap_bytes = 0;
    fc_evq_init(&s_app.q);
    s_app.exit_requested = false;
    s_app.exit_delivered = false;
    s_app.exit_soft = false;
    s_app.running = false;
    app_unlock();
    fc_canvas_free(canvas);
    marker_clear();
    // M5: app_main returned: the consecutive-crash count starts again (written by
    // the desktop thread, never from this thread's small stack).
    if (fc_app_guard_set(s_app.id, 0)) fc_evlog("app crash-count %s cleared (exit)", s_app.id);
    fc_evlog("app exit %s ret=%d psram_free=%u", s_app.id, s_app.ret,
              (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
    fc_desktop_post_sys(FcSysEventAppExited);
}

static int32_t app_thread(void* ctx) {
    (void)ctx;
    char* argv[2] = { s_app.id, NULL };
    s_real_entry = s_app.elf.entry;
    s_app.elf.entry = entry_trampoline;
    const int r = esp_elf_request(&s_app.elf, 0, 1, argv);
    if (r != 0) ESP_LOGE(TAG, "M2: esp_elf_request %d", r);
    finish_app();
    return 0;
}

/* ---- Launch ---- */

static esp_err_t fail(char* reason, size_t reason_size, const char* id, const char* why_en, const char* fmt,
                      const char* arg) {
    if (reason != NULL && reason_size > 0) snprintf(reason, reason_size, fmt, arg != NULL ? arg : "");
    fc_evlog("app load-failed %s %s", id, why_en);
    return ESP_FAIL;
}

esp_err_t fc_loader_launch(int index, char* reason, size_t reason_size) {
    if (reason != NULL && reason_size > 0) reason[0] = '\0';
    if (s_launch_lock == NULL) return fail(reason, reason_size, "?", "loader-not-ready", "%s", "系统未就绪");
    (void)fc_mutex_acquire(s_launch_lock, FC_FOREVER);
    esp_err_t result = ESP_FAIL;
    FcAppRecord rec;
    char path[160];

    if (s_app.running) {
        result = fail(reason, reason_size, "?", "already-running", "%s", "已有应用在运行");
        goto out;
    }
    if (!fc_apps_record(index, &rec)) {
        result = fail(reason, reason_size, "?", "no-such-app", "%s", "应用不存在");
        goto out;
    }
    if (!fc_status_card_mounted()) {
        result = fail(reason, reason_size, rec.id, "no-card", "%s", "未插入 TF 卡");
        goto out;
    }
    if (!rec.runnable) {
        result = fail(reason, reason_size, rec.id, "not-runnable", "%s", rec.reason);
        goto out;
    }
    if (fc_cg_disabled(fc_app_guard_crashes(rec.id))) {   // M5: stopped by the crash guard
        result = fail(reason, reason_size, rec.id, "disabled", "%s", FC_APPCTL_DISABLED_REASON);
        goto out;
    }
    if (s_region == NULL) {
        result = fail(reason, reason_size, rec.id, "no-app-region", "%s", "内存不足");
        goto out;
    }
    snprintf(path, sizeof(path), "%s/%s/%s", FC_SVC_APPS_DIR, rec.dir, rec.entry);
    struct stat st;
    if (stat(path, &st) != 0 || st.st_size <= 0) {
        result = fail(reason, reason_size, rec.id, "no-elf", "%s", "缺少程序文件");
        goto out;
    }
    if ((uint32_t)st.st_size > FC_APPS_ELF_MAX_BYTES) {
        result = fail(reason, reason_size, rec.id, "elf-too-big", "%s", "程序文件过大");
        goto out;
    }
    if (rec.has_elf_size && (uint32_t)st.st_size != rec.elf_size) {
        result = fail(reason, reason_size, rec.id, "elf-size-mismatch", "%s", "程序文件不完整");
        goto out;
    }
    if (rec.has_elf_crc32) {
        uint32_t crc = 0;
        if (!file_crc32(path, &crc) || crc != rec.elf_crc32) {
            result = fail(reason, reason_size, rec.id, "elf-crc-mismatch", "%s", "程序文件不完整");
            goto out;
        }
    }

    // Free the handle of the previous run (its thread has returned or is returning).
    if (s_app.thread != NULL) {
        if (fc_thread_join(s_app.thread, 1000, NULL) == FcOk) {
            fc_thread_free(s_app.thread);
            s_app.thread = NULL;
        } else {
            result = fail(reason, reason_size, rec.id, "previous-app-finishing", "%s", "已有应用在运行");
            goto out;
        }
    }

    // App heap: a fresh heap of heap_kb at the start of the block, every launch.
    const size_t heap_bytes = (size_t)rec.heap_kb * 1024u;
    multi_heap_handle_t heap = multi_heap_register(s_region, heap_bytes);
    FcCanvas* canvas = fc_canvas_alloc(FC_SVC_SCREEN_W, FC_SVC_SCREEN_H);
    if (heap == NULL || canvas == NULL) {
        fc_canvas_free(canvas);
        result = fail(reason, reason_size, rec.id, "no-memory", "%s", "内存不足");
        goto out;
    }

    // Load (streaming from the file into PSRAM).
    const uint32_t t0 = fc_svc_millis();
    static ElfFile s_file;
    s_file = (ElfFile){ 0 };
    s_file.file = fopen(path, "rb");
    if (s_file.file == NULL) {
        fc_canvas_free(canvas);
        result = fail(reason, reason_size, rec.id, "elf-open", "%s", "缺少程序文件");
        goto out;
    }
    (void)setvbuf(s_file.file, NULL, _IOFBF, ELF_VBUF_BYTES);
    s_file.size = (size_t)st.st_size;
    const elf_source_t src = {
        .size = elf_file_size,
        .read = elf_file_read,
        .close = elf_file_close,
        .ctx = &s_file,
    };
    s_missing[0] = '\0';
    memset(&s_app.elf, 0, sizeof(s_app.elf));
    int ret = esp_elf_init(&s_app.elf);
    if (ret == 0) ret = esp_elf_relocate_source(&s_app.elf, &src);
    else elf_file_close(&s_file);
    if (ret != 0) {
        esp_elf_deinit(&s_app.elf);
        fc_canvas_free(canvas);
        if (ret == -ENOSYS && s_missing[0] != '\0') {
            char why[96];
            snprintf(why, sizeof(why), "missing-symbol %s", s_missing);
            result = fail(reason, reason_size, rec.id, why, "缺少接口 %s", s_missing);
        } else {
            char why[32];
            snprintf(why, sizeof(why), "relocate %d", ret);
            result = fail(reason, reason_size, rec.id, why, "%s", "程序加载失败");
        }
        goto out;
    }
    const uint32_t load_ms = fc_svc_millis() - t0;

    // Crash marker, then the screen goes to the app.
    marker_clear();
    fc_utf8_copy(s_marker.id, sizeof(s_marker.id), rec.id);
    fc_utf8_copy(s_marker.name, sizeof(s_marker.name), rec.name);
    marker_write(MarkerRunning);

    app_lock();
    fc_utf8_copy(s_app.id, sizeof(s_app.id), rec.id);
    fc_utf8_copy(s_app.name, sizeof(s_app.name), rec.name);
    fc_utf8_copy(s_app.dir, sizeof(s_app.dir), rec.dir);
    s_app.perms = rec.perms;
    fc_evq_init(&s_app.q);
    s_app.exit_requested = false;
    s_app.exit_delivered = false;
    s_app.exit_soft = false;
    s_app.heap = heap;
    s_app.heap_bytes = heap_bytes;
    s_app.canvas = canvas;
    s_app.ret = 0;
    s_app.running = true;
    app_unlock();
    fc_gui_set_app_canvas(canvas);
    fc_gui_set_owner(FcGuiApp);

    const FcThreadConfig cfg = {
        .name = "app",
        .stack_size = (uint32_t)rec.stack_kb * 1024u,
        .priority = FcPriorityLow,
        .core = 1,
        .app_id = FC_SVC_APP_ID_EXTERNAL,
    };
    s_app.thread = fc_thread_start(&cfg, app_thread, NULL);
    if (s_app.thread == NULL) {
        esp_elf_deinit(&s_app.elf);
        fc_gui_release_app();
        fc_gui_set_app_canvas(NULL);
        app_lock();
        s_app.running = false;
        s_app.canvas = NULL;
        s_app.heap = NULL;
        app_unlock();
        fc_canvas_free(canvas);
        marker_clear();
        result = fail(reason, reason_size, rec.id, "thread-create", "%s", "内存不足");
        goto out;
    }
    fc_evlog("app start %s load_ms=%u stack_kb=%u heap_kb=%u", rec.id, (unsigned)load_ms, (unsigned)rec.stack_kb,
              (unsigned)rec.heap_kb);
    fc_link_prompt_system_close("app");  // M4: a FCLink prompt ends when an app takes the screen
    result = ESP_OK;

out:
    (void)fc_mutex_release(s_launch_lock);
    return result;
}

/* ---- Exit request and the hang deadline ---- */

// `soft`: the caller waits itself and never restarts (fc_loader_exit_and_wait), so
// fc_loader_poll() must not either. A later hard request (middle key, card out)
// turns the 3 s restart clock on from then.
static void request_exit(const char* why, bool soft) {
    if (!s_app.running) return;
    app_lock();
    bool changed = false;
    if (s_app.running && !s_app.exit_requested) {
        s_app.exit_requested = true;
        s_app.exit_soft = soft;
        s_app.exit_since_ms = fc_svc_millis();
        changed = true;
    } else if (s_app.running && s_app.exit_soft && !soft) {
        s_app.exit_soft = false;
        s_app.exit_since_ms = fc_svc_millis();
        changed = true;
    }
    app_unlock();
    if (!changed) return;
    (void)fc_semaphore_release(s_app.signal);
    fc_evlog("app exit-request %s by=%s", s_app.id, why != NULL ? why : "?");
}

void fc_loader_request_exit(const char* why) { request_exit(why, false); }

bool fc_loader_exit_and_wait(const char* why, uint32_t timeout_ms) {
    if (!s_app.running) return true;
    request_exit(why, true);
    const uint32_t t0 = fc_svc_millis();
    while (s_app.running && !fc_ms_elapsed(fc_svc_millis(), t0, timeout_ms)) vTaskDelay(pdMS_TO_TICKS(20));
    if (!s_app.running) return true;
    fc_evlog("app hung %s (%s)", s_app.id, why != NULL ? why : "?");
    // M5: not answering in time counts (spec §4); once, even if the marker
    // survives to the next boot.
    (void)fc_app_guard_bump(s_app.id);
    if (marker_valid() && !s_marker.counted) {
        s_marker.counted = 1;
        marker_write((MarkerState)s_marker.state);
    }
    return false;
}

void fc_loader_poll(void) {
    if (!s_app.running) return;
    app_lock();
    const bool hung = s_app.running && s_app.exit_requested && !s_app.exit_soft &&
                      fc_ms_elapsed(fc_svc_millis(), s_app.exit_since_ms, EXIT_GRACE_MS);
    app_unlock();
    if (!hung) return;
    fc_evlog("app hung %s", s_app.id);
    fc_api_files_close_all();  // M5: land what can be landed before the restart
    marker_write(MarkerHung);
    restart_device();
}

void fc_loader_post(const FcEvent* ev) {
    if (ev == NULL || !s_app.running) return;
    app_lock();
    const bool queued = s_app.running && fc_evq_push(&s_app.q, ev);
    app_unlock();
    if (queued) (void)fc_semaphore_release(s_app.signal);
}

int fc_loader_queue_room(void) {
    if (s_app.lock == NULL) return fc_desktop_queue_room();
    app_lock();
    const bool running = s_app.running;
    const int room = FC_EVQ_CAPACITY - fc_evq_count(&s_app.q);
    app_unlock();
    return running ? room : fc_desktop_queue_room();
}

/* ---- fc_services_app.h: what fc_api forwards to ---- */

bool fc_svc_app_next_event(FcEvent* event, uint32_t timeout_ms) {
    if (event == NULL || s_app.lock == NULL) return false;
    const uint32_t start = fc_svc_millis();
    for (;;) {
        app_lock();
        bool got = false;
        if (s_app.exit_requested && !s_app.exit_delivered) {
            s_app.exit_delivered = true;
            memset(event, 0, sizeof(*event));
            event->type = FcEventExit;
            event->time_ms = fc_svc_millis();
            got = true;
        } else {
            got = fc_evq_pop(&s_app.q, event);
        }
        app_unlock();
        if (got) return true;
        uint32_t wait = FC_FOREVER;
        if (timeout_ms != FC_APP_FOREVER) {
            const uint32_t spent = fc_svc_millis() - start;
            if (spent >= timeout_ms) return false;
            wait = timeout_ms - spent;
        }
        (void)fc_semaphore_acquire(s_app.signal, wait);
    }
}

bool fc_svc_app_exit_requested(void) { return s_app.exit_requested; }

FcCanvas* fc_svc_app_canvas(void) { return s_app.canvas; }

int fc_svc_app_update(FcRefresh mode, const FcRect* area) {
    return fc_gui_update(FcGuiApp, mode, area) == ESP_OK ? 0 : -1;
}

const char* fc_svc_app_id(void) { return s_app.running ? s_app.id : ""; }

const char* fc_svc_app_dir(void) { return s_app.running ? s_app.dir : ""; }

_Static_assert(FC_APPS_PERM_FILES_SHARED == FC_APP_PERM_FILES_SHARED, "manifest permission bits");

uint32_t fc_svc_app_perms(void) { return s_app.running ? s_app.perms : 0u; }

bool fc_svc_app_time(uint32_t* unix_sec) {
    uint32_t t = 0;
    if (!fc_status_local_time(&t)) return false;
    if (unix_sec != NULL) *unix_sec = t;
    return true;
}

void* fc_svc_app_malloc(size_t size) {
    multi_heap_handle_t h = s_app.heap;
    return h != NULL ? multi_heap_malloc(h, size) : NULL;
}

void* fc_svc_app_calloc(size_t n, size_t size) {
    if (size != 0 && n > SIZE_MAX / size) return NULL;
    void* p = fc_svc_app_malloc(n * size);
    if (p != NULL) memset(p, 0, n * size);
    return p;
}

void* fc_svc_app_realloc(void* ptr, size_t size) {
    multi_heap_handle_t h = s_app.heap;
    return h != NULL ? multi_heap_realloc(h, ptr, size) : NULL;
}

void fc_svc_app_free(void* ptr) {
    multi_heap_handle_t h = s_app.heap;
    if (h != NULL && ptr != NULL) multi_heap_free(h, ptr);
}

void fc_svc_app_crash(const char* what) {
    fc_evlog("app crashed %s (%s)", s_app.id, what != NULL ? what : "abort");
    fc_api_files_close_all();  // M5
    if (!marker_valid()) {
        fc_utf8_copy(s_marker.id, sizeof(s_marker.id), s_app.id);
        fc_utf8_copy(s_marker.name, sizeof(s_marker.name), s_app.name);
    }
    s_marker.counted = 0;  // a new incident: counted at the next boot
    marker_write(MarkerCrashed);
    restart_device();
}

/* ---- Init ---- */

esp_err_t fc_loader_init(void) {
    s_launch_lock = fc_mutex_alloc();
    s_app.lock = fc_mutex_alloc();
    s_app.signal = fc_semaphore_alloc(1, 0);
    if (s_launch_lock == NULL || s_app.lock == NULL || s_app.signal == NULL) return ESP_ERR_NO_MEM;
    fc_evq_init(&s_app.q);

    // A marker left by the previous boot: an app hung or crashed.
    if (marker_valid()) {
        const bool hung = s_marker.state == MarkerHung;
        char notice[128];
        fc_evlog(hung ? "app hung %s (restarted)" : "app crashed %s", s_marker.id);
        // M5: a crash (abort, assert, exception reset) or a hang counts one (spec §4);
        // when that disables the app, the notice says so instead.
        bool disabled_now = false;
        if (!s_marker.counted) {
            disabled_now = fc_app_guard_bump(s_marker.id);
            fc_app_guard_flush();
        } else {
            // Counted before the power went (a hang at sleep / shutdown): that one may have disabled it.
            disabled_now = fc_cg_disabled(fc_app_guard_crashes(s_marker.id));
        }
        if (disabled_now) {
            fc_format_disabled_notice(notice, sizeof(notice), s_marker.name, FC_CG_LIMIT);
        } else {
            fc_format_crash_notice(notice, sizeof(notice), s_marker.name, hung);
        }
        fc_notice_set(notice);
    }
    marker_clear();

    s_region = heap_caps_aligned_alloc(16, APP_REGION_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (s_region == NULL) {
        fc_evlog("app region alloc failed (%u bytes): apps cannot start", (unsigned)APP_REGION_BYTES);
    }
    elf_set_symbol_resolver(resolve);
    ESP_LOGI(TAG, "M2: loader ready, %u whitelisted symbols, app region %s", (unsigned)fc_api_symbol_count(),
             s_region != NULL ? "3 MB" : "missing");
    return ESP_OK;
}
