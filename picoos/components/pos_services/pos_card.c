/*
 * TF card details and the read/write speed test (M2.2 spec §4.3).
 *
 * The speed test writes only /PicoOS/system/.speed.tmp (1 MiB), reads it back,
 * compares and deletes it. Nothing else on the card is touched; never formats.
 * FAT type and cluster size come from ESP-IDF's FatFs (f_getfree), not vendor code.
 */
#include <dirent.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "ff.h"
#include "pos_hal_storage.h"
#include "pos_m22_logic.h"
#include "pos_mutex.h"
#include "pos_svc_internal.h"
#include "pos_svc_util.h"
#include "pos_thread.h"

static const char* TAG = POS_SVC_TAG;

#define SPEED_PATH POS_SVC_SYSTEM_DIR "/.speed.tmp"
#define SPEED_BYTES (1024u * 1024u)
#define SPEED_CHUNK (16u * 1024u)
#define WALK_DEPTH_MAX 4

/* ---- Details ---- */

// The FatFs volume of the card: the one whose size matches what the HAL reports
// (the card is the only FAT volume PicoOS mounts, so normally "0:").
static void fat_info(uint64_t capacity, uint8_t* fat_type, uint32_t* cluster_bytes) {
    for (int v = 0; v < FF_VOLUMES; v++) {
        char drv[4] = { (char)('0' + v), ':', '\0', '\0' };
        DWORD free_clusters = 0;
        FATFS* fs = NULL;
        if (f_getfree(drv, &free_clusters, &fs) != FR_OK || fs == NULL) continue;
#if FF_MAX_SS != FF_MIN_SS
        const uint32_t ssize = fs->ssize;
#else
        const uint32_t ssize = FF_MIN_SS;
#endif
        const uint32_t cluster = (uint32_t)fs->csize * ssize;
        const uint64_t total = (uint64_t)(fs->n_fatent - 2) * cluster;
        // Same volume if within 1% (the HAL may count from the card's CSD).
        const uint64_t diff = total > capacity ? total - capacity : capacity - total;
        if (capacity != 0 && diff > capacity / 100u) continue;
        *fat_type = pos_fat_bits(fs->fs_type);
        *cluster_bytes = cluster;
        return;
    }
}

static uint64_t dir_bytes(const char* path, int depth) {
    if (depth > WALK_DEPTH_MAX) return 0;
    DIR* d = opendir(path);
    if (d == NULL) return 0;
    uint64_t sum = 0;
    char child[256];
    struct dirent* e;
    while ((e = readdir(d)) != NULL) {
        if (e->d_name[0] == '.' && (e->d_name[1] == '\0' || (e->d_name[1] == '.' && e->d_name[2] == '\0'))) continue;
        const int n = snprintf(child, sizeof(child), "%s/%s", path, e->d_name);
        if (n < 0 || (size_t)n >= sizeof(child)) continue;
        struct stat st;
        if (stat(child, &st) != 0) continue;
        if (S_ISDIR(st.st_mode)) {
            sum += dir_bytes(child, depth + 1);
        } else {
            sum += (uint64_t)st.st_size;
        }
    }
    closedir(d);
    return sum;
}

static uint32_t file_bytes(const char* path) {
    struct stat st;
    return stat(path, &st) == 0 ? (uint32_t)st.st_size : 0;
}

esp_err_t pos_card_detail(PosCardDetail* out) {
    if (out == NULL) return ESP_ERR_INVALID_ARG;
    memset(out, 0, sizeof(*out));
    PosHalCardInfo info;
    memset(&info, 0, sizeof(info));
    const esp_err_t err = pos_hal_storage_info(&info);
    if (err != ESP_OK && err != ESP_ERR_NOT_FINISHED) return err;
    out->present = info.present;
    out->mounted = info.mounted;
    out->needs_format = info.needs_format;
    memcpy(out->name, info.name, sizeof(out->name));
    out->name[sizeof(out->name) - 1] = '\0';
    if (!info.mounted) return ESP_ERR_INVALID_STATE;
    out->capacity_bytes = info.capacity_bytes;
    out->free_bytes = info.free_bytes;
    fat_info(info.capacity_bytes, &out->fat_type, &out->cluster_bytes);
    out->apps_count = (uint32_t)pos_apps_count();
    out->apps_bytes = dir_bytes(POS_SVC_APPS_DIR, 0);
    out->log_bytes = file_bytes(POS_SVC_SYSTEM_DIR "/events.log") + file_bytes(POS_SVC_SYSTEM_DIR "/events.old.log");
    return ESP_OK;
}

/* ---- Speed test ---- */

static PosMutex* s_lock;
static PosThread* s_thread;
static volatile bool s_running;
static volatile bool s_cancel;
static PosCardSpeed s_result;

static void speed_lock(void) { (void)pos_mutex_acquire(s_lock, POS_FOREVER); }
static void speed_unlock(void) { (void)pos_mutex_release(s_lock); }

static esp_err_t write_pass(uint8_t* buf, uint64_t* us) {
    FILE* f = fopen(SPEED_PATH, "wb");
    if (f == NULL) return ESP_ERR_NOT_FOUND;
    esp_err_t err = ESP_OK;
    const int64_t t0 = esp_timer_get_time();
    for (uint32_t off = 0; off < SPEED_BYTES && err == ESP_OK; off += SPEED_CHUNK) {
        if (s_cancel) {
            err = ESP_ERR_INVALID_STATE;
            break;
        }
        pos_speed_fill(buf, SPEED_CHUNK, off);
        if (fwrite(buf, 1, SPEED_CHUNK, f) != SPEED_CHUNK) err = ESP_FAIL;
    }
    if (fflush(f) != 0 && err == ESP_OK) err = ESP_FAIL;
    if (fsync(fileno(f)) != 0 && err == ESP_OK) err = ESP_FAIL;  // count the time to land on the card
    if (fclose(f) != 0 && err == ESP_OK) err = ESP_FAIL;
    *us = (uint64_t)(esp_timer_get_time() - t0);
    return err;
}

static esp_err_t read_pass(uint8_t* buf, uint64_t* us) {
    FILE* f = fopen(SPEED_PATH, "rb");
    if (f == NULL) return ESP_ERR_NOT_FOUND;
    esp_err_t err = ESP_OK;
    const int64_t t0 = esp_timer_get_time();
    for (uint32_t off = 0; off < SPEED_BYTES && err == ESP_OK; off += SPEED_CHUNK) {
        if (s_cancel) {
            err = ESP_ERR_INVALID_STATE;
            break;
        }
        if (fread(buf, 1, SPEED_CHUNK, f) != SPEED_CHUNK) err = ESP_FAIL;
        else if (!pos_speed_check(buf, SPEED_CHUNK, off)) err = ESP_ERR_INVALID_CRC;
    }
    *us = (uint64_t)(esp_timer_get_time() - t0);
    fclose(f);
    return err;
}

static int32_t speed_thread(void* ctx) {
    (void)ctx;
    PosCardSpeed r = { .done = true, .err = ESP_OK };
    // PSRAM first: internal RAM is the scarce one (M2.2 acceptance, low-water mark
    // 19 KB). The SD driver bounces through its own small DMA buffer, which is what
    // apps reading files see as well.
    uint8_t* buf = pos_svc_psram_alloc(SPEED_CHUNK);
    if (buf == NULL) buf = heap_caps_malloc(SPEED_CHUNK, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    if (buf == NULL) {
        r.err = ESP_ERR_NO_MEM;
    } else {
        mkdir(POS_SVC_SYSTEM_DIR, 0775);
        uint64_t wus = 0, rus = 0;
        r.err = write_pass(buf, &wus);
        if (r.err == ESP_OK) r.err = read_pass(buf, &rus);
        (void)unlink(SPEED_PATH);
        if (r.err == ESP_OK) {
            r.write_kib_s = pos_speed_kib_s(SPEED_BYTES, wus);
            r.read_kib_s = pos_speed_kib_s(SPEED_BYTES, rus);
        }
        heap_caps_free(buf);
    }
    if (r.err == ESP_OK) {
        pos_evlog("card speed write=%u read=%u KiB/s internal_min=%u", (unsigned)r.write_kib_s,
                  (unsigned)r.read_kib_s, (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL));
    } else {
        pos_evlog("card speed failed %s", esp_err_to_name(r.err));
    }
    speed_lock();
    s_result = r;
    s_running = false;
    speed_unlock();
    pos_desktop_post_sys(PosSysEventCardTest);
    return 0;
}

esp_err_t pos_card_speed_start(void) {
    if (s_lock == NULL) {
        s_lock = pos_mutex_alloc();
        if (s_lock == NULL) return ESP_ERR_NO_MEM;
    }
    if (!pos_status_card_mounted() || pos_loader_running()) return ESP_ERR_INVALID_STATE;
    speed_lock();
    if (s_running) {
        speed_unlock();
        return ESP_ERR_NOT_FINISHED;
    }
    // The previous run's thread has finished (s_running false): release its handle.
    if (s_thread != NULL) {
        (void)pos_thread_join(s_thread, POS_FOREVER, NULL);
        pos_thread_free(s_thread);
        s_thread = NULL;
    }
    s_running = true;
    s_cancel = false;
    memset(&s_result, 0, sizeof(s_result));
    const PosThreadConfig cfg = {
        .name = "card_speed",
        .stack_size = 4096,
        .priority = PosPriorityLow,
        .core = POS_CORE_ANY,
        .app_id = POS_APP_NONE,
    };
    s_thread = pos_thread_start(&cfg, speed_thread, NULL);
    if (s_thread == NULL) s_running = false;
    speed_unlock();
    if (s_thread == NULL) return ESP_ERR_NO_MEM;
    ESP_LOGI(TAG, "M2: card speed test started");
    return ESP_OK;
}

void pos_card_speed_result(PosCardSpeed* out) {
    if (out == NULL) return;
    memset(out, 0, sizeof(*out));
    if (s_lock == NULL) return;
    speed_lock();
    *out = s_result;
    if (s_running) out->done = false;
    speed_unlock();
}

void pos_card_speed_stop(uint32_t timeout_ms) {
    if (s_lock == NULL || !s_running) return;
    s_cancel = true;
    const uint32_t t0 = pos_svc_millis();
    while (s_running && !pos_ms_elapsed(pos_svc_millis(), t0, timeout_ms)) vTaskDelay(pdMS_TO_TICKS(20));
}
