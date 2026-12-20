/*
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 *
 * ported from read_pico_firmware @ 6a247cc, main/display.c (via the line-by-line
 * M0 port main/m0/m0_display.c)
 *
 * pos_hal_display: framebuffer drawing and the present path.
 *
 * PicoOS changes against the official file, everything else is the same sequence:
 *   - every panel operation runs under the display lock and, for its whole
 *     duration, the board lock (the official IO-expander output shadow is unlocked);
 *   - the promote-to-GC16 count and the rail idle deadline live in
 *     logic/pos_hal_refresh.c (pure, host-tested);
 *   - the rail idle power-down is done by the hal_rails task instead of the
 *     official main loop's rails_idle_check();
 *   - each rail power-up / power-down is counted and logged;
 *   - only the entry points the HAL needs are kept (no waveform A/B, no bulk-I/O
 *     scan margin, no white-exit hold).
 */
#include "pos_hal_display.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "e0470_epaper_waveform.h"
#include "epd_highlevel.h"
#include "epd_lcd.h"
#include "epdiy.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "pos_hal_board.h"
#include "pos_hal_internal.h"
#include "pos_hal_refresh.h"
#include "read_pico_board.h"
#include "read_pico_epd_timing.h"

static const char* TAG = POS_HAL_TAG;

// Pixel clock. It only sets how much of the line the active pixels occupy; the
// line-end pad fills the rest, so it does not make refresh faster, it only changes
// DMA slack. read_pico_init() locks 18 MHz (stable with PSRAM at 120 MHz).
#define DISPLAY_PCLK_DEFAULT_MHZ 18
// Fall back to this known-safe clock on underrun (EPD_DRAW_EMPTY_LINE_QUEUE).
#define DISPLAY_PCLK_SAFE_MHZ READ_PICO_EPD_PCLK_MIN_MHZ

// Temperature argument of every epd_hl_update_* call in the official firmware.
#define DISPLAY_TEMPERATURE 25

#define RAILS_TASK_NAME "hal_rails"
#define RAILS_TASK_STACK 4096
#define RAILS_TASK_PRIO 1

static EpdiyHighlevelState* s_hl;
static PosHalRefreshCounter s_counter;
static PosHalRailsTimer s_rails_timer;
static TaskHandle_t s_rails_task;
static int s_pclk_mhz = DISPLAY_PCLK_DEFAULT_MHZ;
static PosHalDisplayStats s_stats;

static int64_t now_ms(void) { return esp_timer_get_time() / 1000; }

/* ---- Locks ---- */

static void lock_panel(void) {
    xSemaphoreTakeRecursive(pos_hal_display_lock_handle(), portMAX_DELAY);
    pos_hal_board_lock();
}

static void unlock_panel(void) {
    pos_hal_board_unlock();
    xSemaphoreGiveRecursive(pos_hal_display_lock_handle());
}

/* ---- Rails (caller holds both locks) ---- */

static void rails_up(void) {
    const bool was_on = read_pico_rails_on();
    epd_poweron();
    if (!was_on && read_pico_rails_on()) {
        s_stats.rails_on++;
        ESP_LOGI(TAG, "display: rails on (count=%lu)", (unsigned long)s_stats.rails_on);
    }
}

static void rails_down(const char* why) {
    const bool was_on = read_pico_rails_on();
    epd_poweroff();
    pos_hal_rails_disarm(&s_rails_timer);
    if (was_on) {
        s_stats.rails_off++;
        ESP_LOGI(TAG, "display: rails off, %s (count=%lu)", why, (unsigned long)s_stats.rails_off);
    }
}

static void rails_keepalive(void) {
    pos_hal_rails_keepalive(&s_rails_timer, now_ms());
    if (s_rails_task != NULL) xTaskNotifyGive(s_rails_task);
}

/* ---- Official present path (caller holds both locks) ---- */

// 20-phase full / vendor DU uses FULL timing; only the 8-frame follow DU uses FAST.
static void use_scan_for(const EpdWaveform* waveform, enum EpdDrawMode mode) {
    const bool fast = (mode & 0xF) == MODE_DU && waveform == &E0470_FOLLOW_WAVEFORM;
    read_pico_epd_use_scan(fast ? READ_PICO_EPD_SCAN_FAST : READ_PICO_EPD_SCAN_FULL);
    // High-level updates scan the full panel; two 63-slot queues start before line
    // 127 is enqueued. (The official bulk-I/O margin of 127 is not used here.)
    epd_lcd_set_prefill_lines(fast ? 64 : 32);
}

// Every framebuffer present goes through here. GL16 must be full-pixel. After the
// promote count, this update becomes a full-pixel GC16: area and framebuffer stay
// the same, only the mode changes.
static enum EpdDrawError hl_update(const EpdWaveform* waveform, enum EpdDrawMode mode, bool full,
                                   const EpdRect* area) {
    full = full || (mode & 0xF) == MODE_GL16;
    PosHalUpdateKind kind = PosHalUpdateSoft;
    if (waveform == &E0470_FOLLOW_WAVEFORM) {
        kind = PosHalUpdateFollow;
    } else if ((mode & 0xF) == MODE_GC16) {
        kind = PosHalUpdateGc16;
    }
    if (pos_hal_refresh_note(&s_counter, kind)) {
        mode = (enum EpdDrawMode)((mode & ~0xF) | MODE_GC16);
        full = true;
        s_stats.promoted++;
        ESP_LOGI(TAG, "display: promote to GC16 after %d soft refreshes", POS_HAL_REFRESH_GC16_EVERY);
    }
    if (area != NULL) {
        return full ? epd_hl_update_area_full(s_hl, mode, DISPLAY_TEMPERATURE, *area)
                    : epd_hl_update_area(s_hl, mode, DISPLAY_TEMPERATURE, *area);
    }
    return full ? epd_hl_update_screen_full(s_hl, mode, DISPLAY_TEMPERATURE)
                : epd_hl_update_screen(s_hl, mode, DISPLAY_TEMPERATURE);
}

static enum EpdDrawError update_display_mode(enum EpdDrawMode mode) {
    use_scan_for(&E0470_WAVEFORM, mode);
    rails_up();
    enum EpdDrawError result = hl_update(&E0470_WAVEFORM, mode, false, NULL);
    rails_keepalive();
    return result;
}

static enum EpdDrawError update_display_from_white(void) {
    use_scan_for(&E0470_WAVEFORM, MODE_GC16);
    rails_up();
    epd_hl_waveform(s_hl, &E0470_WAVEFORM);
    enum EpdDrawError result = epd_hl_update_screen_from_white(s_hl, MODE_GC16, DISPLAY_TEMPERATURE);
    epd_hl_waveform(s_hl, &E0470_WAVEFORM);
    pos_hal_refresh_reset(&s_counter);
    rails_keepalive();
    return result;
}

static enum EpdDrawError update_display_full(void) {
    use_scan_for(&E0470_WAVEFORM, MODE_GC16);
    rails_up();
    enum EpdDrawError result = hl_update(&E0470_WAVEFORM, MODE_GC16, true, NULL);
    rails_keepalive();
    return result;
}

static enum EpdDrawError update_display_area_with(const EpdWaveform* waveform, enum EpdDrawMode mode,
                                                  EpdRect area) {
    use_scan_for(waveform, mode);
    rails_up();
    epd_hl_waveform(s_hl, waveform);
    enum EpdDrawError result = hl_update(waveform, mode, false, &area);
    epd_hl_waveform(s_hl, &E0470_WAVEFORM);
    rails_keepalive();
    return result;
}

// Underrun fallback: drop to the safe clock and wipe the panel white so later
// differentials have a clean reference. Other error bits are left to the caller.
static void guard_draw_result(enum EpdDrawError result) {
    if (!(result & EPD_DRAW_EMPTY_LINE_QUEUE)) return;
    s_stats.underruns++;
    s_pclk_mhz = DISPLAY_PCLK_SAFE_MHZ;
    read_pico_epd_set_pclk(DISPLAY_PCLK_SAFE_MHZ);
    use_scan_for(&E0470_WAVEFORM, MODE_GC16);
    rails_up();
    epd_clear();
    // Reset only the old-frame baseline after clearing; keeping the target prevents
    // blank pages after partial updates.
    epd_hl_update_screen_from_white(s_hl, MODE_GC16, DISPLAY_TEMPERATURE);
    pos_hal_refresh_reset(&s_counter);
    rails_keepalive();
    ESP_LOGW(TAG, "display: line queue underrun, pclk back to %d MHz", DISPLAY_PCLK_SAFE_MHZ);
}

// The underrun is handled by guard_draw_result(); anything else is a failure.
static esp_err_t draw_result_to_err(enum EpdDrawError result) {
    const unsigned rest = (unsigned)result & ~(unsigned)EPD_DRAW_EMPTY_LINE_QUEUE;
    if (rest == 0) return ESP_OK;
    ESP_LOGE(TAG, "display: draw error 0x%X", rest);
    return ESP_FAIL;
}

/* ---- Binding and the rail task ---- */

void pos_hal_display_bind(void) {
    read_pico_handle_t* hw = pos_hal_hw();
    s_hl = hw != NULL ? &hw->hl : NULL;
    pos_hal_refresh_reset(&s_counter);
    pos_hal_rails_disarm(&s_rails_timer);
    s_pclk_mhz = read_pico_epd_pclk_mhz();
}

void pos_hal_display_note_boot_rails_on(void) {
    if (read_pico_rails_on()) {
        s_stats.rails_on++;
        ESP_LOGI(TAG, "display: rails on (count=%lu)", (unsigned long)s_stats.rails_on);
    }
    pos_hal_rails_keepalive(&s_rails_timer, now_ms());
}

// Sleeps until the idle deadline, then powers the rails down under both locks.
static void rails_task(void* arg) {
    (void)arg;
    for (;;) {
        xSemaphoreTakeRecursive(pos_hal_display_lock_handle(), portMAX_DELAY);
        const int64_t wait = pos_hal_rails_wait_ms(&s_rails_timer, now_ms());
        xSemaphoreGiveRecursive(pos_hal_display_lock_handle());

        // A keepalive (present) notifies the task so a disarmed wait is re-evaluated.
        const TickType_t ticks = wait < 0 ? portMAX_DELAY : pdMS_TO_TICKS((uint32_t)wait) + 1;
        (void)ulTaskNotifyTake(pdTRUE, ticks);

        lock_panel();
        if (pos_hal_rails_expired(&s_rails_timer, now_ms())) {
            rails_down("idle timeout");
        }
        unlock_panel();
    }
}

esp_err_t pos_hal_display_start_rails_task(void) {
    if (s_rails_task != NULL) return ESP_OK;
    BaseType_t ok = xTaskCreate(rails_task, RAILS_TASK_NAME, RAILS_TASK_STACK, NULL, RAILS_TASK_PRIO,
                                &s_rails_task);
    return ok == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}

/* ---- Public: geometry and drawing ---- */

int pos_hal_display_width(void) { return epd_rotated_display_width(); }
int pos_hal_display_height(void) { return epd_rotated_display_height(); }

static uint8_t* framebuffer(void) {
    read_pico_handle_t* hw = pos_hal_hw();
    return hw != NULL ? hw->framebuffer : NULL;
}

// Gray 0..15 into the epdiy 8-bit colour (upper nibble).
static uint8_t gray_to_color(uint8_t gray) {
    if (gray > POS_HAL_GRAY_WHITE) gray = POS_HAL_GRAY_WHITE;
    return (uint8_t)(gray << 4);
}

// Clip to the logical screen. False when nothing is left.
static bool clip_rect(int* x, int* y, int* w, int* h) {
    const int sw = pos_hal_display_width();
    const int sh = pos_hal_display_height();
    if (*w <= 0 || *h <= 0) return false;
    if (*x < 0) { *w += *x; *x = 0; }
    if (*y < 0) { *h += *y; *y = 0; }
    if (*x + *w > sw) *w = sw - *x;
    if (*y + *h > sh) *h = sh - *y;
    return *w > 0 && *h > 0;
}

void pos_hal_display_fill(uint8_t gray) {
    PosHalRect r = { 0, 0, (int16_t)pos_hal_display_width(), (int16_t)pos_hal_display_height() };
    pos_hal_display_fill_rect(r, gray);
}

void pos_hal_display_fill_rect(PosHalRect rect, uint8_t gray) {
    uint8_t* fb = framebuffer();
    int x = rect.x, y = rect.y, w = rect.w, h = rect.h;
    if (fb == NULL || !clip_rect(&x, &y, &w, &h)) return;
    epd_fill_rect((EpdRect){ .x = x, .y = y, .width = w, .height = h }, gray_to_color(gray), fb);
}

void pos_hal_display_draw_rect(PosHalRect rect, uint8_t gray) {
    uint8_t* fb = framebuffer();
    int x = rect.x, y = rect.y, w = rect.w, h = rect.h;
    if (fb == NULL || !clip_rect(&x, &y, &w, &h)) return;
    epd_draw_rect((EpdRect){ .x = x, .y = y, .width = w, .height = h }, gray_to_color(gray), fb);
}

void pos_hal_display_draw_pixel(int x, int y, uint8_t gray) {
    uint8_t* fb = framebuffer();
    if (fb == NULL || x < 0 || y < 0 || x >= pos_hal_display_width() || y >= pos_hal_display_height()) {
        return;
    }
    epd_draw_pixel(x, y, gray_to_color(gray), fb);
}

/* ---- Public: blit (M2 spec §6.1) ----
 *
 * epdiy's epd_copy_to_framebuffer() takes the same packed format (two pixels per
 * byte, even pixel in the low nibble, padded rows) but writes physical
 * coordinates: it ignores the rotation. read_pico_init() sets
 * EPD_ROT_INVERTED_PORTRAIT, so it cannot be used for logical images. This does
 * the same copy with epdiy's own _rotate() mapping for that rotation:
 *   physical x = logical y,  physical y = epd_height() - 1 - logical x
 * and falls back to epd_draw_pixel() (which rotates) for any other rotation.
 * Framebuffer nibble layout as in epd_draw_pixel(): row stride epd_width() / 2,
 * even physical x in the low nibble.
 */

// Logical columns per pass: each pass reads one short run of every source row and
// writes BLIT_BAND physical rows sequentially, which keeps both sides in cache.
#define BLIT_BAND 32

static inline uint8_t src_nibble(const uint8_t* src, int stride, int i, int j) {
    const uint8_t b = src[(size_t)j * (size_t)stride + (size_t)(i >> 1)];
    return (i & 1) ? (uint8_t)(b >> 4) : (uint8_t)(b & 0x0F);
}

void pos_hal_display_blit(PosHalRect area, const uint8_t* src, int src_stride) {
    uint8_t* fb = framebuffer();
    if (fb == NULL || src == NULL || src_stride <= 0) return;
    int x = area.x, y = area.y, w = area.w, h = area.h;
    if (w <= 0 || h <= 0 || src_stride < (w + 1) / 2) return;
    if (!clip_rect(&x, &y, &w, &h)) return;
    // Offset of the clipped corner inside the source image.
    const int ox = x - area.x;
    const int oy = y - area.y;

    SemaphoreHandle_t lock = pos_hal_display_lock_handle();
    if (lock != NULL) xSemaphoreTakeRecursive(lock, portMAX_DELAY);
    if (epd_get_rotation() == EPD_ROT_INVERTED_PORTRAIT) {
        const int pw = epd_width();
        const int ph = epd_height();
        for (int band = 0; band < w; band += BLIT_BAND) {
            const int band_end = band + BLIT_BAND < w ? band + BLIT_BAND : w;
            for (int j = 0; j < h; j++) {
                const int px = y + j;  // physical column
                if (px < 0 || px >= pw) continue;
                const int shift = (px & 1) ? 4 : 0;
                const uint8_t keep = (px & 1) ? 0x0F : 0xF0;
                for (int i = band; i < band_end; i++) {
                    const int py = ph - 1 - (x + i);
                    if (py < 0 || py >= ph) continue;
                    uint8_t* p = &fb[(size_t)py * (size_t)(pw / 2) + (size_t)(px >> 1)];
                    const uint8_t v = src_nibble(src, src_stride, ox + i, oy + j);
                    *p = (uint8_t)((*p & keep) | (uint8_t)(v << shift));
                }
            }
        }
    } else {
        for (int j = 0; j < h; j++) {
            for (int i = 0; i < w; i++) {
                const uint8_t v = src_nibble(src, src_stride, ox + i, oy + j);
                epd_draw_pixel(x + i, y + j, (uint8_t)(v << 4), fb);
            }
        }
    }
    if (lock != NULL) xSemaphoreGiveRecursive(lock);
}

/* ---- Public: panel ---- */

esp_err_t pos_hal_display_clear(void) {
    if (!pos_hal_display_allowed() || s_hl == NULL) return ESP_ERR_INVALID_STATE;
    lock_panel();
    const int64_t t0 = now_ms();
    // Official wipe sequence (enter_lock_and_sleep / app_main).
    rails_up();
    epd_clear();
    epd_hl_set_all_white(s_hl);
    pos_hal_refresh_reset(&s_counter);
    rails_keepalive();
    s_stats.last_ms = (uint32_t)(now_ms() - t0);
    unlock_panel();
    return ESP_OK;
}

esp_err_t pos_hal_display_present_from_white(void) {
    if (!pos_hal_display_allowed() || s_hl == NULL) return ESP_ERR_INVALID_STATE;
    lock_panel();
    const int64_t t0 = now_ms();
    const enum EpdDrawError result = update_display_from_white();
    guard_draw_result(result);
    const esp_err_t err = draw_result_to_err(result);
    s_stats.last_ms = (uint32_t)(now_ms() - t0);
    if (err == ESP_OK) s_stats.presents++;
    unlock_panel();
    return err;
}

esp_err_t pos_hal_display_present(const PosHalRect* area, PosHalRefreshMode mode) {
    if (!pos_hal_display_allowed() || s_hl == NULL) return ESP_ERR_INVALID_STATE;
    if (mode != PosHalRefreshFast && mode != PosHalRefreshPage && mode != PosHalRefreshFull) {
        return ESP_ERR_INVALID_ARG;
    }
    EpdRect rect = { 0 };
    if (area != NULL) {
        int x = area->x, y = area->y, w = area->w, h = area->h;
        if (!clip_rect(&x, &y, &w, &h)) return ESP_ERR_INVALID_ARG;
        rect = (EpdRect){ .x = x, .y = y, .width = w, .height = h };
    }

    lock_panel();
    const int64_t t0 = now_ms();
    enum EpdDrawError result;
    switch (mode) {
        case PosHalRefreshFast:
            result = area == NULL ? update_display_mode(MODE_DU)
                                  : update_display_area_with(&E0470_WAVEFORM, MODE_DU, rect);
            break;
        case PosHalRefreshPage:
            // An area keeps the rest of the panel untouched (desktop status changes).
            result = area == NULL ? update_display_mode(MODE_GL16)
                                  : update_display_area_with(&E0470_WAVEFORM, MODE_GL16, rect);
            break;
        case PosHalRefreshFull:
        default:
            result = update_display_full();
            break;
    }
    guard_draw_result(result);
    const esp_err_t err = draw_result_to_err(result);
    s_stats.last_ms = (uint32_t)(now_ms() - t0);
    if (err == ESP_OK) s_stats.presents++;
    unlock_panel();
    return err;
}

esp_err_t pos_hal_display_rails_off(void) {
    if (!pos_hal_display_allowed()) return ESP_ERR_INVALID_STATE;
    lock_panel();
    rails_down("explicit");
    unlock_panel();
    return ESP_OK;
}

void pos_hal_display_get_stats(PosHalDisplayStats* out) {
    if (out == NULL) return;
    SemaphoreHandle_t lock = pos_hal_display_lock_handle();
    if (lock != NULL) xSemaphoreTakeRecursive(lock, portMAX_DELAY);
    *out = s_stats;
    out->pclk_mhz = s_pclk_mhz;
    out->rails_are_on = read_pico_rails_on();
    if (lock != NULL) xSemaphoreGiveRecursive(lock);
}
