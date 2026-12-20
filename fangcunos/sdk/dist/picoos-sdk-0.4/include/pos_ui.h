/*
 * pos_ui: off-screen canvas, drawing primitives and text (M2 spec §5).
 *
 * Contract header, written by the acceptance side. Implementations must not
 * change any declaration here; ask first.
 *
 * Everything in this header is part of the app ABI (pos_api.h includes it), so it
 * follows the ABI rules of the technical plan §8.5: opaque handles, plain C types,
 * enums only ever appended to.
 *
 * Pixel model
 *   - Gray levels 0..15: 0 = black, 15 = white. Values above 15 are clamped to 15.
 *   - Logical portrait coordinates, origin top-left, x to the right, y down.
 *   - Every primitive clips to the canvas; nothing here can write outside it.
 *   - A canvas is memory only. Nothing reaches the panel until the owner of the
 *     canvas asks for an update (pos_app_update() / pos_gui_update()).
 *
 * Threads
 *   - A canvas must be drawn by one thread at a time (its owner).
 *   - Text functions may be called from any thread; the glyph cache is locked
 *     internally.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define POS_GRAY_BLACK 0
#define POS_GRAY_WHITE 15

typedef struct {
    int16_t x;
    int16_t y;
    int16_t w;
    int16_t h;
} PosRect;

typedef struct PosCanvas PosCanvas;

typedef enum {
    PosFontRegular = 0,
    PosFontBold = 1,
} PosFontStyle;

typedef enum {
    PosAlignLeft = 0,
    PosAlignCenter = 1,
    PosAlignRight = 2,
} PosAlign;

/* ---- Canvas ---- */

int pos_canvas_width(const PosCanvas* canvas);
int pos_canvas_height(const PosCanvas* canvas);

void pos_canvas_clear(PosCanvas* canvas, uint8_t gray);
void pos_canvas_pixel(PosCanvas* canvas, int x, int y, uint8_t gray);
/// Gray of one pixel; POS_GRAY_WHITE outside the canvas.
uint8_t pos_canvas_get_pixel(const PosCanvas* canvas, int x, int y);

void pos_canvas_fill_rect(PosCanvas* canvas, int x, int y, int w, int h, uint8_t gray);
/// Outline drawn inside the rectangle. thickness <= 0 fills it.
void pos_canvas_rect(PosCanvas* canvas, int x, int y, int w, int h, int thickness, uint8_t gray);
/// Rounded rectangle, outline inside the rectangle. thickness <= 0 fills it.
/// radius is clamped to min(w, h) / 2.
void pos_canvas_round_rect(PosCanvas* canvas, int x, int y, int w, int h, int radius, int thickness,
                           uint8_t gray);
/// Line with square caps; thickness < 1 is treated as 1.
void pos_canvas_line(PosCanvas* canvas, int x0, int y0, int x1, int y1, int thickness, uint8_t gray);
/// Circle outline inside radius r. thickness <= 0 fills it.
void pos_canvas_circle(PosCanvas* canvas, int cx, int cy, int r, int thickness, uint8_t gray);
/// Swap every pixel in the rectangle with 15 - gray (pressed-button feedback).
void pos_canvas_invert_rect(PosCanvas* canvas, int x, int y, int w, int h);

/// Packed 4-bit gray bitmap: two pixels per byte, the even-x pixel in the low
/// nibble, rows padded to whole bytes (stride = (w + 1) / 2). This is the format
/// of icon.g4 (96 x 96, 4608 bytes).
void pos_canvas_bitmap_g4(PosCanvas* canvas, int x, int y, int w, int h, const uint8_t* data);

/* ---- Text (UTF-8) ----
 *
 * size_px is the line height in pixels (8..256, clamped). y is the top of the line
 * box. Code points the built-in font lacks are drawn as a hollow box. Invalid UTF-8
 * bytes are drawn as U+FFFD and never read past the terminating NUL.
 */

/// Draw one line; '\n' is not special. Returns the advance width in pixels.
int pos_text_draw(PosCanvas* canvas, int x, int y, int size_px, PosFontStyle style, uint8_t gray,
                  const char* utf8);
/// Advance width the same string would take.
int pos_text_width(int size_px, PosFontStyle style, const char* utf8);
/// Recommended distance between baselines of consecutive lines.
int pos_text_line_height(int size_px);
/// One line inside `box`, vertically centred, aligned horizontally. If the text is
/// wider than the box it is cut and ends with "…". Returns the width drawn.
int pos_text_draw_box(PosCanvas* canvas, PosRect box, int size_px, PosFontStyle style, uint8_t gray,
                      PosAlign align, const char* utf8);
/// Wrap at spaces (Latin) or between any two CJK characters, honour '\n', at most
/// max_lines lines (the last one ends with "…" if text remains). Lines start at
/// box.y and do not go below box.y + box.h. Returns the number of lines drawn.
int pos_text_draw_wrapped(PosCanvas* canvas, PosRect box, int size_px, PosFontStyle style, uint8_t gray,
                          PosAlign align, int max_lines, const char* utf8);
/// True if the font has a glyph for every code point of the string.
bool pos_text_has_glyphs(const char* utf8);

#ifdef __cplusplus
}
#endif
