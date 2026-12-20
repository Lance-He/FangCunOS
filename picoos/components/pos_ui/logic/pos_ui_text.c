/*
 * pos_ui text layout: single lines, boxes with "…", word / CJK wrapping
 * (M2 spec §5.2, pos_ui.h).
 *
 * Widths are sums of whole-pixel glyph advances (no kerning), so the width of a
 * string is exactly where the next glyph would start and measuring always agrees
 * with drawing.
 */
#include <stdint.h>
#include <string.h>

#include "pos_ui_internal.h"
#include "pos_ui_sys.h"
#include "pos_ui_utf8.h"

#define ELLIPSIS "\xE2\x80\xA6"  // U+2026
/// Glyphs whose pen is further than this outside the clip are skipped (no glyph
/// reaches that far from its pen at 256 px), which also keeps pen arithmetic far
/// from int overflow.
#define PEN_MARGIN 1024

/// Width of [s, end) (end NULL: up to the NUL).
static int run_width(const char* s, const char* end, int size_px, PosFontStyle style) {
    int w = 0;
    while (*s != '\0' && (end == NULL || s < end)) {
        const uint32_t cp = pos_ui_utf8_next(&s);
        w += pos_ui_glyph_advance(cp, size_px, style);
    }
    return w;
}

/// Draw [s, end) with the pen starting at x; returns the advance.
static int run_draw(PosCanvas* c, const PosUiClip* clip, int64_t x, int64_t top, int size_px,
                    PosFontStyle style, uint8_t gray, const char* s, const char* end) {
    const int64_t baseline = top + pos_ui_font_ascent(size_px);
    const bool rows_visible = !pos_ui_clip_empty(clip) && baseline > (int64_t)clip->y0 - PEN_MARGIN &&
                              baseline < (int64_t)clip->y1 + PEN_MARGIN;
    int64_t pen = x;
    while (*s != '\0' && (end == NULL || s < end)) {
        const uint32_t cp = pos_ui_utf8_next(&s);
        if (rows_visible && pen > (int64_t)clip->x0 - PEN_MARGIN && pen < (int64_t)clip->x1 + PEN_MARGIN) {
            pos_ui_glyph_draw(c, clip, (int)pen, (int)baseline, cp, size_px, style, gray);
        }
        pen += pos_ui_glyph_advance(cp, size_px, style);
    }
    return (int)(pen - x);
}

/// End of the longest prefix of [s, end) that is at most max_w wide, with trailing
/// spaces removed. *out_w gets its width.
static const char* fit_prefix(const char* s, const char* end, int max_w, int size_px, PosFontStyle style,
                              int* out_w) {
    const char* fit = s;
    int w = 0;
    const char* p = s;
    while (*p != '\0' && (end == NULL || p < end)) {
        const char* q = p;
        const uint32_t cp = pos_ui_utf8_next(&q);
        const int adv = pos_ui_glyph_advance(cp, size_px, style);
        if (w + adv > max_w) break;
        w += adv;
        p = q;
        fit = p;
    }
    // Drop trailing spaces so "word …" becomes "word…".
    while (fit > s && fit[-1] == ' ') {
        fit--;
        w -= pos_ui_glyph_advance(' ', size_px, style);
    }
    *out_w = w;
    return fit;
}

static int64_t align_x(PosRect box, int w, PosAlign align) {
    switch (align) {
        case PosAlignCenter: return (int64_t)box.x + (box.w - w) / 2;
        case PosAlignRight: return (int64_t)box.x + box.w - w;
        case PosAlignLeft:
        default: return box.x;
    }
}

/// Draw [s, end) followed by "…" when `ellipsis`, cut to fit box.w, aligned in box.
static int draw_line_in_box(PosCanvas* c, const PosUiClip* clip, PosRect box, int64_t top, int size_px,
                            PosFontStyle style, uint8_t gray, PosAlign align, const char* s,
                            const char* end, bool ellipsis) {
    int w = run_width(s, end, size_px, style);
    if (!ellipsis && w <= box.w) {
        run_draw(c, clip, align_x(box, w, align), top, size_px, style, gray, s, end);
        return w;
    }
    const int ew = run_width(ELLIPSIS, NULL, size_px, style);
    if (ew > box.w) return 0;
    const char* cut = fit_prefix(s, end, box.w - ew, size_px, style, &w);
    const int64_t x = align_x(box, w + ew, align);
    run_draw(c, clip, x, top, size_px, style, gray, s, cut);
    run_draw(c, clip, x + w, top, size_px, style, gray, ELLIPSIS, NULL);
    return w + ew;
}

static PosUiClip box_clip(const PosCanvas* canvas, PosRect box) {
    return pos_ui_clip_rect(canvas, box.x, box.y, box.w, box.h);
}

/* ---- Public text API ---- */

int pos_text_line_height(int size_px) {
    // The font's line box (ascent - descent + line gap) is size_px by definition of
    // size_px, and this font has no line gap.
    return pos_ui_clamp_size(size_px);
}

int pos_text_width(int size_px, PosFontStyle style, const char* utf8) {
    if (utf8 == NULL) return 0;
    return run_width(utf8, NULL, pos_ui_clamp_size(size_px), style);
}

int pos_text_draw(PosCanvas* canvas, int x, int y, int size_px, PosFontStyle style, uint8_t gray,
                  const char* utf8) {
    if (utf8 == NULL) return 0;
    size_px = pos_ui_clamp_size(size_px);
    if (canvas == NULL) return run_width(utf8, NULL, size_px, style);
    const PosUiClip clip = pos_ui_clip_canvas(canvas);
    return run_draw(canvas, &clip, x, y, size_px, style, gray, utf8, NULL);
}

int pos_text_draw_box(PosCanvas* canvas, PosRect box, int size_px, PosFontStyle style, uint8_t gray,
                      PosAlign align, const char* utf8) {
    if (canvas == NULL || utf8 == NULL || box.w <= 0 || box.h <= 0) return 0;
    size_px = pos_ui_clamp_size(size_px);
    const PosUiClip clip = box_clip(canvas, box);
    const int64_t top = (int64_t)box.y + (box.h - size_px) / 2;
    return draw_line_in_box(canvas, &clip, box, top, size_px, style, gray, align, utf8, NULL, false);
}

/*
 * One wrapped line starting at p. Sets *line_end (exclusive, trailing spaces
 * removed) and *next (start of the following line; '\n' consumed, leading spaces of
 * a soft-wrapped line skipped). Break opportunities: after a run of spaces, and
 * before or after a CJK character, except before closing / after opening
 * punctuation. A line always takes at least one character.
 */
static void layout_line(const char* p, int max_w, int size_px, PosFontStyle style, const char** line_end,
                        const char** next) {
    const char* q = p;
    const char* brk = NULL;
    int w = 0;
    uint32_t prev = 0;
    bool soft = false;
    while (*q != '\0' && *q != '\n') {
        const char* r = q;
        const uint32_t cp = pos_ui_utf8_next(&r);
        if (q != p) {
            if (prev == ' ' && cp != ' ') {
                brk = q;
            } else if (cp != ' ' && prev != ' ' && (pos_ui_is_cjk(prev) || pos_ui_is_cjk(cp)) &&
                       !pos_ui_no_break_before(cp) && !pos_ui_no_break_after(prev)) {
                brk = q;
            }
        }
        const int adv = pos_ui_glyph_advance(cp, size_px, style);
        if (cp != ' ' && q != p && w + adv > max_w) {
            q = brk != NULL ? brk : q;
            soft = true;
            break;
        }
        w += adv;
        prev = cp;
        q = r;
    }
    const char* end = q;
    while (end > p && end[-1] == ' ') end--;
    *line_end = end;
    if (soft) {
        while (*q == ' ') q++;
    } else if (*q == '\n') {
        q++;
    }
    *next = q;
}

/// Wrapped layout of utf8 in box, at most `limit` lines. canvas NULL only counts
/// (the empty clip keeps run_draw() from touching any canvas).
static int wrap_lines(PosCanvas* canvas, PosRect box, int size_px, PosFontStyle style, uint8_t gray,
                      PosAlign align, int limit, const char* utf8) {
    const int lh = pos_text_line_height(size_px);
    const PosUiClip none = {0, 0, 0, 0};
    const PosUiClip clip = canvas != NULL ? box_clip(canvas, box) : none;

    const char* p = utf8;
    int lines = 0;
    while (lines < limit && *p != '\0') {
        const char* end = NULL;
        const char* next = NULL;
        layout_line(p, box.w, size_px, style, &end, &next);
        const int64_t top = (int64_t)box.y + (int64_t)lines * lh;
        if (lines == limit - 1 && *next != '\0') {
            // Last line and text remains: as much of this paragraph as fits, then "…".
            const char* para_end = p;
            while (*para_end != '\0' && *para_end != '\n') para_end++;
            draw_line_in_box(canvas, &clip, box, top, size_px, style, gray, align, p, para_end, true);
        } else {
            draw_line_in_box(canvas, &clip, box, top, size_px, style, gray, align, p, end, false);
        }
        lines++;
        p = next;
    }
    return lines;
}

int pos_text_draw_wrapped(PosCanvas* canvas, PosRect box, int size_px, PosFontStyle style, uint8_t gray,
                          PosAlign align, int max_lines, const char* utf8) {
    if (canvas == NULL || utf8 == NULL || box.w <= 0 || box.h <= 0 || *utf8 == '\0') return 0;
    size_px = pos_ui_clamp_size(size_px);
    const int lh = pos_text_line_height(size_px);
    const int fit = box.h >= size_px ? 1 + (box.h - size_px) / lh : 0;
    const int limit = (max_lines > 0 && max_lines < fit) ? max_lines : fit;
    return wrap_lines(canvas, box, size_px, style, gray, align, limit, utf8);
}

int pos_text_count_wrapped(int box_w, int size_px, PosFontStyle style, int max_lines, const char* utf8) {
    if (utf8 == NULL || box_w <= 0 || *utf8 == '\0') return 0;
    size_px = pos_ui_clamp_size(size_px);
    const PosRect box = {0, 0, (int16_t)(box_w > 32767 ? 32767 : box_w), 0};
    return wrap_lines(NULL, box, size_px, style, 0, PosAlignLeft, max_lines > 0 ? max_lines : 0x7FFFFFFF, utf8);
}

bool pos_text_has_glyphs(const char* utf8) {
    if (utf8 == NULL) return false;
    const char* s = utf8;
    while (*s != '\0') {
        const char* before = s;
        const uint32_t cp = pos_ui_utf8_next(&s);
        // Malformed input decodes to U+FFFD; count it as missing even if the font
        // happened to have U+FFFD.
        if (cp == POS_UI_REPLACEMENT &&
            !(before[0] == '\xEF' && before[1] == '\xBF' && before[2] == '\xBD')) {
            return false;
        }
        if (!pos_ui_font_has(cp)) return false;
    }
    return true;
}
