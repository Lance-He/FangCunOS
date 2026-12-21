/*
 * fc_hal_display: framebuffer and the present path.
 *
 * Refresh policy is fixed here, identical to the official firmware's display.c:
 *   - every 14th soft update (FAST/PAGE) is promoted to a full-pixel GC16;
 *   - the high-voltage rails power down after 8 s without a present;
 *   - a line-queue underrun drops the pixel clock to the safe value, clears the
 *     panel and repaints;
 *   - VCOM_EN gating is the driver's, untouched;
 *   - while bulk I/O runs (PC connection, 0.6.4) the scan prefill is the official
 *     127-line margin, so network traffic does not starve the line queue.
 * Callers pick a refresh mode, never a waveform table.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/// Gray levels: 0 = black ... 15 = white.
#define FC_HAL_GRAY_BLACK 0
#define FC_HAL_GRAY_WHITE 15

typedef struct {
    int16_t x;
    int16_t y;
    int16_t w;
    int16_t h;
} FcHalRect;

typedef enum {
    FcHalRefreshFast = 0,  ///< DU: black/white only, fast, leaves ghosting. Area or whole screen.
    FcHalRefreshPage,      ///< GL16: 16 grays, page turn. Whole screen, or only `area` when given
                            ///< (FangCunOS 2026-12-16: the same GL16 waveform, full-pixel inside the area).
    FcHalRefreshFull,      ///< GC16 full-pixel: clears ghosting. Whole screen (area is ignored).
    FcHalRefreshFollow,    ///< 0.6.4: the official 8-frame follow DU (E0470_FOLLOW_WAVEFORM, FAST
                           ///< scan, about 50 ms) for black/white press feedback. Area only; it
                           ///< neither counts towards nor triggers the GC16 promotion.
} FcHalRefreshMode;

typedef struct {
    uint32_t presents;       ///< successful present calls
    uint32_t promoted;       ///< soft updates promoted to GC16
    uint32_t underruns;      ///< line-queue underruns (each one triggered the fallback)
    uint32_t rails_on;       ///< rail power-ups
    uint32_t rails_off;      ///< rail power-downs (idle timeout or explicit)
    uint32_t last_ms;        ///< duration of the last present
    int pclk_mhz;            ///< current pixel clock
    bool rails_are_on;
} FcHalDisplayStats;

/// Logical size, portrait: 684 x 1216.
int fc_hal_display_width(void);
int fc_hal_display_height(void);

/* ---- Drawing into the framebuffer. Not locked: one thread owns the framebuffer
 * (the gui service from M2 on). Coordinates are logical; out-of-range pixels are
 * clipped. Nothing reaches the panel until present. ---- */
void fc_hal_display_fill(uint8_t gray);
void fc_hal_display_fill_rect(FcHalRect rect, uint8_t gray);
void fc_hal_display_draw_rect(FcHalRect rect, uint8_t gray);
void fc_hal_display_draw_pixel(int x, int y, uint8_t gray);

/// Copy a packed 4-bit logical-orientation image into the framebuffer.
/// `src` holds area.w x area.h gray pixels (0 = black .. 15 = white), two per byte,
/// the even pixel of each pair in the low nibble, `src_stride` bytes per row; its
/// first pixel (low nibble of src[0]) lands at (area.x, area.y). Parts outside the
/// screen are clipped. Rotation to the panel is done here (M2 spec §6.1).
void fc_hal_display_blit(FcHalRect area, const uint8_t* src, int src_stride);

/* ---- Panel. Serialised by the display lock, and holding the board lock for the
 * whole operation. Callable from any thread. ---- */

/// Wipe the physical panel to white, set the framebuffer to white and reset the
/// driver's reference frame. Use at boot, after a wake, and before
/// present_from_white().
esp_err_t fc_hal_display_clear(void);

/// GC16 against a white reference: the first frame after clear().
esp_err_t fc_hal_display_present_from_white(void);

/// Push the framebuffer. area == NULL means the whole screen.
/// ESP_ERR_INVALID_ARG for an empty or fully off-screen area.
esp_err_t fc_hal_display_present(const FcHalRect* area, FcHalRefreshMode mode);

/// 0.6.4: official display_set_bulk_io(). While true, every scan prefills 127 lines
/// (the official margin for concurrent network transfers) instead of 32 / 64.
/// Waveforms and the pixel clock are not changed. Takes effect at the next present.
void fc_hal_display_set_bulk_io(bool active);

/// 0.6.5: which official table / mode FcHalRefreshPage uses. Only existing vendor
/// tables are chosen; no table, phase or timing is changed.
typedef enum {
    FcHalPageGray16 = 0,   ///< GL16, E0470_WAVEFORM (default, 37 phases)
    FcHalPageGray8 = 1,    ///< GL16, E0470_GRAY8_WAVEFORM (vendor "optional faster page mode", 30 phases)
    FcHalPageMono = 2,     ///< DU, E0470_WAVEFORM (official ALL_DU experiment: black/white only)
} FcHalPageStyle;
void fc_hal_display_set_page_style(FcHalPageStyle style);

/// 0.6.5: promote to a full GC16 after this many soft updates (official
/// APP_GC16_EVERY); 0 never promotes. Out-of-range values are clamped to 0..100.
void fc_hal_display_set_gc16_every(int every);

/// Power the rails down now instead of waiting for the idle timeout (before sleep).
esp_err_t fc_hal_display_rails_off(void);

void fc_hal_display_get_stats(FcHalDisplayStats* out);

#ifdef __cplusplus
}
#endif
