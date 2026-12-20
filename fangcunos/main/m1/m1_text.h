/*
 * FangCunOS M1 test firmware: 5x7 bitmap text and simple drawing through fc_hal_display.
 * Moved from main/m0/m0_text.[ch] (M1 spec §8). Screen text is upper-case English
 * and digits only.
 *
 * Coordinates are logical portrait (fc_hal_display_width/height). Colours are the
 * HAL gray levels 0 (black) .. 15 (white).
 */
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define M1_BLACK 0
#define M1_DARK 5
#define M1_GRAY 10
#define M1_WHITE 15

#define M1_GLYPH_W 5
#define M1_GLYPH_H 7
/// Horizontal advance per character (glyph + 1 column gap), times scale.
#define M1_TEXT_ADVANCE(scale) ((M1_GLYPH_W + 1) * (scale))
/// Line height (glyph + 3 row gap), times scale.
#define M1_TEXT_LINE(scale) ((M1_GLYPH_H + 3) * (scale))

int m1_text_width(void);
int m1_text_height(void);

/// Fill the whole logical screen with one gray level.
void m1_text_clear(uint8_t gray);
void m1_text_fill(int x, int y, int w, int h, uint8_t gray);
void m1_text_frame(int x, int y, int w, int h, uint8_t gray);
void m1_text_pixel(int x, int y, uint8_t gray);

/// Draw ASCII 0x20..0x5F (lower case is drawn upper case; anything else as '?').
/// Returns the x just after the last character.
int m1_text_draw(int x, int y, int scale, uint8_t gray, const char* str);
/// printf-style convenience on top of m1_text_draw (formatted text max 127 chars).
int m1_text_drawf(int x, int y, int scale, uint8_t gray, const char* fmt, ...)
    __attribute__((format(printf, 5, 6)));

/// Pixel width of `str` at `scale`.
int m1_text_measure(const char* str, int scale);

/// 16-level gray bar: 16 equal cells from black to white, framed.
void m1_text_gray_bar(int x, int y, int w, int h);

/// Checkerboard of `cell`-pixel squares over the given area.
void m1_text_checker(int x, int y, int w, int h, int cell, uint8_t a, uint8_t b);

#ifdef __cplusplus
}
#endif
