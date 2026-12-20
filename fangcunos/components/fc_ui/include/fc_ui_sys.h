/*
 * fc_ui system side: canvas allocation, raw access, font set-up (M2 spec §5).
 *
 * Contract header, written by the acceptance side. Not part of the app ABI: apps
 * never see this file and none of these symbols may appear in api_symbols.csv.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "fc_ui.h"

#ifdef __cplusplus
extern "C" {
#endif

/// Allocator for canvases and the glyph cache. Defaults to malloc / free. The
/// device build installs a PSRAM allocator before anything else is allocated.
typedef void* (*FcUiAllocFn)(size_t size);
typedef void (*FcUiFreeFn)(void* ptr);
void fc_ui_set_allocator(FcUiAllocFn alloc, FcUiFreeFn free_fn);

/// New canvas, filled white. NULL on bad size or no memory.
FcCanvas* fc_canvas_alloc(int width, int height);
void fc_canvas_free(FcCanvas* canvas);

/// Raw packed 4-bit data in the fc_canvas_bitmap_g4() layout, for the gui service
/// to copy into the framebuffer.
const uint8_t* fc_canvas_data(const FcCanvas* canvas);
int fc_canvas_stride(const FcCanvas* canvas);

/// Fonts. `regular` is required and must stay valid for the program's life (it is
/// used in place, e.g. from flash). `bold` is optional: code points it lacks, or
/// all of them when it is NULL, are drawn from `regular` with synthetic emboldening.
/// cache_bytes bounds the glyph cache (least recently used glyphs are dropped).
/// Returns false if a font cannot be parsed. Call once, before any text function;
/// text functions draw boxes for every glyph until this has succeeded.
bool fc_ui_font_init(const uint8_t* regular, size_t regular_size, const uint8_t* bold, size_t bold_size,
                      size_t cache_bytes);

typedef struct {
    uint32_t glyphs;         ///< glyphs currently cached
    uint32_t bytes;          ///< bytes they use
    uint32_t hits;
    uint32_t misses;
    uint32_t evictions;
} FcUiFontStats;
void fc_ui_font_stats(FcUiFontStats* out);

/* ---- Added in M3 (system dialog, M3 spec §3). System side only: not in the app
 * whitelist. ---- */

/// Bytes fc_canvas_copy_rect() writes for a w x h rectangle: ((w + 1) / 2) * h,
/// 0 when w or h <= 0.
size_t fc_canvas_rect_bytes(int w, int h);
/// Copy the pixels of `rect` into `out` in the fc_canvas_bitmap_g4() layout.
/// Pixels outside the canvas read as white. `out` holds fc_canvas_rect_bytes().
void fc_canvas_copy_rect(const FcCanvas* canvas, FcRect rect, uint8_t* out);
/// Put back what fc_canvas_copy_rect() saved (clipped to the canvas).
void fc_canvas_paste_rect(FcCanvas* canvas, FcRect rect, const uint8_t* data);
/// Number of lines fc_text_draw_wrapped() would draw for `utf8` in a box `box_w`
/// wide and tall enough for max_lines lines (max_lines <= 0: no limit).
int fc_text_count_wrapped(int box_w, int size_px, FcFontStyle style, int max_lines, const char* utf8);

#ifdef __cplusplus
}
#endif
