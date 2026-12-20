/*
 * Log ring (M4 PicoLink, design §4.2): every esp_log line also goes into a 64 KB
 * ring in PSRAM, with a sequence number, for /api/v1/logs. The serial output is
 * unchanged: the hook calls the previous vprintf first.
 *
 * The hook (esp_log_set_vprintf) runs on whatever task logs. It allocates nothing
 * and has no big locals: the line is formatted into one static scratch buffer and
 * parsed in place, under a mutex taken with a 2 ms timeout (0 inside a critical
 * section). A line that cannot get the mutex in time is only printed, not stored.
 * From an interrupt nothing is stored either.
 */
#include <stdio.h>
#include <string.h>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "pos_link_logic.h"
#include "pos_svc_internal.h"

#define RING_BYTES (64u * 1024u)
#define RING_LINES (RING_BYTES / sizeof(PosLogLine))
#define WAIT_POLL_MS 50u

static PosLogLine* s_store;            // PSRAM, RING_LINES lines
static PosLogRing s_ring;
static SemaphoreHandle_t s_mutex;
static StaticSemaphore_t s_mutex_buf;
static vprintf_like_t s_prev;
static char s_scratch[POS_LOGRING_LINE_MAX + 96];  // one formatted line, under s_mutex
static PosLogLine s_line;                           // its parsed form, under s_mutex
static volatile uint32_t s_newest;                  // copy of the newest seq, read without the lock

static int hook(const char* fmt, va_list ap) {
    va_list copy;
    va_copy(copy, ap);
    const int ret = s_prev != NULL ? s_prev(fmt, ap) : vprintf(fmt, ap);
    if (s_store != NULL && !xPortInIsrContext() && xTaskGetSchedulerState() != taskSCHEDULER_NOT_STARTED) {
        const TickType_t wait = xPortCanYield() && xTaskGetSchedulerState() == taskSCHEDULER_RUNNING ? pdMS_TO_TICKS(2) : 0;
        if (xSemaphoreTake(s_mutex, wait) == pdTRUE) {
            const int n = vsnprintf(s_scratch, sizeof(s_scratch), fmt, copy);
            if (n > 0) {
                pos_logline_parse(s_scratch, &s_line);
                s_line.ms = pos_svc_millis();
                s_newest = pos_logring_push(&s_ring, &s_line);
            }
            xSemaphoreGive(s_mutex);
        }
    }
    va_end(copy);
    return ret;
}

void pos_logring_init(void) {
    if (s_mutex != NULL) return;
    s_mutex = xSemaphoreCreateMutexStatic(&s_mutex_buf);
    s_store = heap_caps_malloc(RING_LINES * sizeof(PosLogLine), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    pos_logring_reset(&s_ring, s_store, s_store != NULL ? (uint32_t)RING_LINES : 0u);
    s_prev = esp_log_set_vprintf(hook);
    if (s_store == NULL) ESP_LOGW(POS_SVC_TAG, "M4: log ring: no PSRAM, lines are not kept");
}

int pos_logring_read(uint32_t after, PosLogLine* out, int max, uint32_t* dropped) {
    if (dropped != NULL) *dropped = 0;
    if (s_mutex == NULL || out == NULL || max <= 0) return 0;
    (void)xSemaphoreTake(s_mutex, portMAX_DELAY);
    const int n = pos_logring_copy(&s_ring, after, out, max, dropped);
    xSemaphoreGive(s_mutex);
    return n;
}

uint32_t pos_logring_wait(uint32_t after, uint32_t timeout_ms) {
    const uint32_t start = pos_svc_millis();
    for (;;) {
        const uint32_t newest = s_newest;
        if (newest > after || s_store == NULL) return newest;
        if ((uint32_t)(pos_svc_millis() - start) >= timeout_ms) return newest;
        vTaskDelay(pdMS_TO_TICKS(WAIT_POLL_MS));
    }
}
