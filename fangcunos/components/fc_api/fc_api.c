/*
 * fc_api: the functions of fc_api.h for apps loaded from the card (M2 spec §6.6).
 * Thin forwards to fc_services (fc_services_app.h).
 */
#include "fc_api.h"

#include <stdarg.h>
#include <stdio.h>

#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "fc_api_sys.h"
#include "fc_services_app.h"
#include "fc_sound_sys.h"

static const char* TAG = "fangcunos";

#define LOG_LINE_MAX 200

bool fc_app_next_event(FcEvent* event, uint32_t timeout_ms) { return fc_svc_app_next_event(event, timeout_ms); }

bool fc_app_exit_requested(void) { return fc_svc_app_exit_requested(); }

FcCanvas* fc_app_canvas(void) { return fc_svc_app_canvas(); }

int fc_app_update(FcRefresh mode, const FcRect* area) { return fc_svc_app_update(mode, area); }

uint32_t fc_app_millis(void) { return (uint32_t)(esp_timer_get_time() / 1000); }

void fc_app_sleep_ms(uint32_t ms) {
    TickType_t ticks = pdMS_TO_TICKS(ms);
    if (ticks == 0 && ms > 0) ticks = 1;
    vTaskDelay(ticks);
}

bool fc_app_time(uint32_t* unix_sec) { return fc_svc_app_time(unix_sec); }

uint32_t fc_app_random(void) { return esp_random(); }

void fc_app_log(const char* format, ...) {
    char line[LOG_LINE_MAX + 1];
    va_list ap;
    va_start(ap, format);
    vsnprintf(line, sizeof(line), format != NULL ? format : "", ap);
    va_end(ap);
    ESP_LOGI(TAG, "app %s: %s", fc_svc_app_id(), line);
}

const char* fc_app_id(void) { return fc_svc_app_id(); }

/* ---- Sound (API 0.3, M3 spec §6): the sound service copies and plays ---- */

int fc_app_beep(uint32_t freq_hz, uint32_t ms) { return fc_sound_app_beep(freq_hz, ms); }

int fc_app_play(const FcNote* notes, int count) { return fc_sound_app_play(notes, count); }

void fc_app_sound_stop(void) { fc_sound_app_stop(); }

/* ---- Mapped names (api_symbols.csv third column) ---- */

void* fc_app_malloc(size_t size) { return fc_svc_app_malloc(size); }
void* fc_app_calloc(size_t n, size_t size) { return fc_svc_app_calloc(n, size); }
void* fc_app_realloc(void* ptr, size_t size) { return fc_svc_app_realloc(ptr, size); }
void fc_app_free(void* ptr) { fc_svc_app_free(ptr); }

void fc_app_abort(void) { fc_svc_app_crash("abort"); }

void fc_app_assert_func(const char* file, int line, const char* func, const char* expr) {
    ESP_LOGE(TAG, "app %s: assert failed: %s at %s:%d (%s)", fc_svc_app_id(), expr != NULL ? expr : "?",
             file != NULL ? file : "?", line, func != NULL ? func : "?");
    fc_svc_app_crash("assert");
}
