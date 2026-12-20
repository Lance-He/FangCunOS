/*
 * pos_ui internals shared by the canvas, font and text files. Not installed.
 *
 * Everything under logic/ is plain C: no ESP-IDF or FreeRTOS headers. The only
 * dependency is pos_core's mutex (FreeRTOS on the device, pthreads on the host).
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "pos_ui.h"

#ifdef __cplusplus
extern "C" {
#endif

/// Largest canvas side accepted by pos_canvas_alloc().
#define POS_UI_CANVAS_MAX_SIDE 8192

struct PosCanvas {
    int width;
    int height;
    int stride;        ///< bytes per row = (width + 1) / 2
    uint8_t* data;     ///< stride * height bytes, right after this header
};

/// Half-open clip rectangle [x0, x1) x [y0, y1), always inside the canvas.
typedef struct {
    int x0;
    int y0;
    int x1;
    int y1;
} PosUiClip;

/* Allocator installed by pos_ui_set_allocator() (malloc / free by default). */
void* pos_ui_alloc(size_t size);
void pos_ui_free(void* ptr);

/* Canvas helpers. */
static inline uint8_t pos_ui_clamp_gray(uint8_t gray) {
    return gray > 15 ? 15 : gray;
}

static inline uint8_t pos_ui_px_get(const PosCanvas* c, int x, int y) {
    const uint8_t b = c->data[(size_t)y * (size_t)c->stride + (size_t)(x >> 1)];
    return (x & 1) ? (uint8_t)(b >> 4) : (uint8_t)(b & 0x0F);
}

static inline void pos_ui_px_set(PosCanvas* c, int x, int y, uint8_t gray) {
    uint8_t* b = &c->data[(size_t)y * (size_t)c->stride + (size_t)(x >> 1)];
    if (x & 1) {
        *b = (uint8_t)((*b & 0x0F) | (uint8_t)(gray << 4));
    } else {
        *b = (uint8_t)((*b & 0xF0) | gray);
    }
}

/// Clip of the whole canvas.
PosUiClip pos_ui_clip_canvas(const PosCanvas* canvas);
/// Intersection of a rectangle with the canvas (empty clip when they do not meet).
PosUiClip pos_ui_clip_rect(const PosCanvas* canvas, int x, int y, int w, int h);
static inline bool pos_ui_clip_empty(const PosUiClip* clip) {
    return clip->x0 >= clip->x1 || clip->y0 >= clip->y1;
}

/// Integer square root: largest r with r * r <= v (v >= 0).
uint32_t pos_ui_isqrt(uint64_t v);

/* ---- Font back end (pos_ui_font.c) ---- */

/// size_px clamped to 8..256.
int pos_ui_clamp_size(int size_px);
/// Distance from the top of the line box to the baseline.
int pos_ui_font_ascent(int size_px);
/// Advance of one code point (missing glyphs: the hollow box's advance).
int pos_ui_glyph_advance(uint32_t cp, int size_px, PosFontStyle style);
/// Draw one code point with its pen at (pen_x, baseline), blending `gray` into the
/// canvas by glyph coverage, clipped to `clip`.
void pos_ui_glyph_draw(PosCanvas* canvas, const PosUiClip* clip, int pen_x, int baseline, uint32_t cp,
                       int size_px, PosFontStyle style, uint8_t gray);
/// True if the regular font has a glyph for cp (false before pos_ui_font_init()).
bool pos_ui_font_has(uint32_t cp);

#ifdef __cplusplus
}
#endif
