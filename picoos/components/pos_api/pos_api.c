/*
 * pos_api: the functions of pos_api.h for apps loaded from the card (M2 spec §6.6).
 * Thin forwards to pos_services (pos_services_app.h).
 */
#include "pos_api.h"

#include <stdarg.h>
#include <stdio.h>

#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "pos_api_sys.h"
#include "pos_services_app.h"
#include "pos_sound_sys.h"

static const char* TAG = "picoos";

#define LOG_LINE_MAX 200

bool pos_app_next_event(PosEvent* event, uint32_t timeout_ms) { return pos_svc_app_next_event(event, timeout_ms); }

bool pos_app_exit_requested(void) { return pos_svc_app_exit_requested(); }

PosCanvas* pos_app_canvas(void) { return pos_svc_app_canvas(); }

int pos_app_update(PosRefresh mode, const PosRect* area) { return pos_svc_app_update(mode, area); }

uint32_t pos_app_millis(void) { return (uint32_t)(esp_timer_get_time() / 1000); }

void pos_app_sleep_ms(uint32_t ms) {
    TickType_t ticks = pdMS_TO_TICKS(ms);
    if (ticks == 0 && ms > 0) ticks = 1;
    vTaskDelay(ticks);
}

bool pos_app_time(uint32_t* unix_sec) { return pos_svc_app_time(unix_sec); }

uint32_t pos_app_random(void) { return esp_random(); }

void pos_app_log(const char* format, ...) {
    char line[LOG_LINE_MAX + 1];
    va_list ap;
    va_start(ap, format);
    vsnprintf(line, sizeof(line), format != NULL ? format : "", ap);
    va_end(ap);
    ESP_LOGI(TAG, "app %s: %s", pos_svc_app_id(), line);
}

const char* pos_app_id(void) { return pos_svc_app_id(); }

/* ---- Sound (API 0.3, M3 spec §6): the sound service copies and plays ---- */

int pos_app_beep(uint32_t freq_hz, uint32_t ms) { return pos_sound_app_beep(freq_hz, ms); }

int pos_app_play(const PosNote* notes, int count) { return pos_sound_app_play(notes, count); }

void pos_app_sound_stop(void) { pos_sound_app_stop(); }

/* ---- Mapped names (api_symbols.csv third column) ---- */

void* pos_app_malloc(size_t size) { return pos_svc_app_malloc(size); }
void* pos_app_calloc(size_t n, size_t size) { return pos_svc_app_calloc(n, size); }
void* pos_app_realloc(void* ptr, size_t size) { return pos_svc_app_realloc(ptr, size); }
void pos_app_free(void* ptr) { pos_svc_app_free(ptr); }

void pos_app_abort(void) { pos_svc_app_crash("abort"); }

void pos_app_assert_func(const char* file, int line, const char* func, const char* expr) {
    ESP_LOGE(TAG, "app %s: assert failed: %s at %s:%d (%s)", pos_svc_app_id(), expr != NULL ? expr : "?",
             file != NULL ? file : "?", line, func != NULL ? func : "?");
    pos_svc_app_crash("assert");
}
