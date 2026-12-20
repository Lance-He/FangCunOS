/*
 * Event log (M2 spec §6.7): /sdcard/PicoOS/system/events.log, one line per event,
 * "<uptime ms> <event>", file closed after every line. Rotated to events.old.log
 * at 64 KB. Without a mounted card the line only goes to the serial log.
 */
#include <errno.h>
#include <stdio.h>
#include <sys/stat.h>

#include "esp_log.h"
#include "pos_mutex.h"
#include "pos_svc_internal.h"
#include "pos_svc_util.h"

static const char* TAG = POS_SVC_TAG;

#define LOG_PATH POS_SVC_SYSTEM_DIR "/events.log"
#define LOG_OLD_PATH POS_SVC_SYSTEM_DIR "/events.old.log"
#define LINE_MAX_LEN 200

static PosMutex* s_lock;

// M4 (pos_link_sys.h): for /api/v1/logs/events.
const char* pos_evlog_path(bool old) { return old ? LOG_OLD_PATH : LOG_PATH; }

void pos_evlog_init(void) {
    if (s_lock == NULL) s_lock = pos_mutex_alloc();
}

static void append(const char* text) {
    // The directories may be missing on a fresh card; mkdir fails harmlessly when they exist.
    (void)mkdir("/sdcard/PicoOS", 0775);
    (void)mkdir(POS_SVC_SYSTEM_DIR, 0775);
    char line[LINE_MAX_LEN + 16];
    const int len = snprintf(line, sizeof(line), "%lu %s\n", (unsigned long)pos_svc_millis(), text);
    if (len <= 0) return;
    struct stat st;
    if (stat(LOG_PATH, &st) == 0 && pos_eventlog_should_rotate((long)st.st_size, (size_t)len)) {
        (void)remove(LOG_OLD_PATH);
        if (rename(LOG_PATH, LOG_OLD_PATH) != 0) (void)remove(LOG_PATH);
    }
    FILE* f = fopen(LOG_PATH, "a");
    if (f == NULL) {
        ESP_LOGW(TAG, "M2: event log open failed errno=%d", errno);
        return;
    }
    (void)fputs(line, f);
    (void)fclose(f);
}

void pos_evlog(const char* format, ...) {
    char text[LINE_MAX_LEN];
    va_list ap;
    va_start(ap, format);
    vsnprintf(text, sizeof(text), format, ap);
    va_end(ap);
    ESP_LOGI(TAG, "M2: %s", text);
    if (s_lock == NULL || !pos_status_card_mounted()) return;
    (void)pos_mutex_acquire(s_lock, POS_FOREVER);
    append(text);
    (void)pos_mutex_release(s_lock);
}
