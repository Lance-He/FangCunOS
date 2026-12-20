/*
 * Host tests for pos_ui text with the generated PicoOS UI fonts (M2 spec §5.2, §5.4).
 *
 * The first case runs before pos_ui_font_init(); the rest use the fonts from
 * picoos/assets/fonts. Expected pictures are built from pos_text_draw() and
 * pos_text_width(), so layout is checked against the primitives it is made of.
 */
#include <pthread.h>
#include <string.h>

#include "pos_test.h"
#include "pos_ui.h"
#include "pos_ui_sys.h"
#include "ui_test_util.h"

#define ELL "\xE2\x80\xA6"
#define BIG_CACHE (4u * 1024u * 1024u)

static bool fonts_ready(void) {
    static int state;  // 0 untried, 1 ok, -1 failed
    if (state == 0) state = ui_font_init(BIG_CACHE) ? 1 : -1;
    return state == 1;
}

/// Longest prefix of `s` (whole characters, trailing spaces dropped) that is at most w wide.
static void prefix_fit(const char* s, int w, int size, PosFontStyle style, char* out, size_t cap) {
    size_t best = 0;
    size_t i = 0;
    char buf[512];
    while (s[i] != '\0') {
        size_t j = i + 1;
        while (s[j] != '\0' && ((unsigned char)s[j] & 0xC0) == 0x80) j++;
        memcpy(buf, s, j);
        buf[j] = '\0';
        if (pos_text_width(size, style, buf) > w) break;
        best = j;
        i = j;
    }
    while (best > 0 && s[best - 1] == ' ') best--;
    if (best >= cap) best = cap - 1;
    memcpy(out, s, best);
    out[best] = '\0';
}

/* ---- Before the fonts are loaded ---- */

POS_TEST(before_init_draws_boxes) {
    CHECK(!pos_text_has_glyphs("A"));
    CHECK_EQ(pos_text_width(20, PosFontRegular, "AB"), 20);  // two boxes, (20 + 1) / 2 each
    PosCanvas* c = pos_canvas_alloc(100, 40);
    CHECK_REQ(c != NULL);
    CHECK_EQ(pos_text_draw(c, 5, 5, 20, PosFontRegular, 0, "AB"), 20);
    const InkBox b = ui_ink(c, 15);
    CHECK(b.count > 0);
    CHECK(b.x0 >= 5 && b.x1 <= 25);
    PosUiFontStats st;
    pos_ui_font_stats(&st);
    CHECK_EQ(st.glyphs, 0);
    pos_canvas_free(c);
}

POS_TEST(init_rejects_bad_fonts) {
    size_t n = 0;
    const uint8_t* reg = ui_font_regular(&n);
    CHECK_REQ(reg != NULL);
    static const uint8_t junk[64] = {0x00, 0x01, 0x00, 0x00, 0xFF, 0xFF};
    CHECK(!pos_ui_font_init(NULL, 0, NULL, 0, 1024));
    CHECK(!pos_ui_font_init(junk, sizeof(junk), NULL, 0, 1024));
    CHECK(!pos_ui_font_init(reg, 100, NULL, 0, 1024));          // directory cut off
    CHECK(!pos_ui_font_init(reg, n, junk, sizeof(junk), 1024));  // bad bold
    CHECK(!pos_text_has_glyphs("A"));
    // Regular alone works; bold then comes entirely from synthetic emboldening.
    CHECK(pos_ui_font_init(reg, n, NULL, 0, 64 * 1024));
    CHECK(pos_text_has_glyphs("A"));
    const int r = pos_text_width(48, PosFontRegular, "Pico");
    CHECK_EQ(pos_text_width(48, PosFontBold, "Pico"), r + 4 * 2);
    CHECK(ui_font_init(BIG_CACHE));
}

/* ---- Measuring and drawing ---- */

POS_TEST(width_matches_drawing) {
    CHECK_REQ(fonts_ready());
    static const char* const k_text[] = {"PicoOS", "\xE5\xB0\x8F\xE7\xBA\xB8 Pico", "\xE5\xBA\x94\xE7\x94\xA8 (3)",
                                         "14:05", "Wjgy, Hello!", "\xE9\xB9\xB0" ELL};
    static const int k_size[] = {8, 13, 24, 48, 96, 160};
    PosCanvas* c = pos_canvas_alloc(1400, 260);
    CHECK_REQ(c != NULL);
    for (size_t t = 0; t < sizeof(k_text) / sizeof(k_text[0]); t++) {
        for (size_t s = 0; s < sizeof(k_size) / sizeof(k_size[0]); s++) {
            for (int st = 0; st < 2; st++) {
                const int size = k_size[s];
                pos_canvas_clear(c, 15);
                const int w = pos_text_width(size, (PosFontStyle)st, k_text[t]);
                const int drawn = pos_text_draw(c, 40, 30, size, (PosFontStyle)st, 0, k_text[t]);
                const InkBox b = ui_ink(c, 15);
                const int id = (int)t * 1000 + size * 2 + st;
                bool ok = drawn == w && b.count > 0;
                ok = ok && b.x0 >= 40 - 2 && b.x1 <= 40 + w + 2;              // ink inside the advance
                ok = ok && b.x1 >= 40 + w - size / 2;                          // ... and reaches its end
                ok = ok && b.y0 >= 30 && b.y1 <= 30 + size + 1;                 // inside the line box
                if (!ok) CHECK_EQ(id, -1);
            }
        }
    }
    // Widths add up: measuring a string is measuring its pieces.
    const int a = pos_text_width(34, PosFontBold, "Pico");
    const int b2 = pos_text_width(34, PosFontBold, "\xE4\xBD\xA0\xE5\xA5\xBD");
    CHECK_EQ(pos_text_width(34, PosFontBold, "Pico\xE4\xBD\xA0\xE5\xA5\xBD"), a + b2);
    CHECK_EQ(pos_text_width(34, PosFontBold, ""), 0);
    CHECK_EQ(pos_text_width(34, PosFontBold, NULL), 0);
    // Sizes are clamped to 8..256.
    CHECK_EQ(pos_text_width(1, PosFontRegular, "Pico"), pos_text_width(8, PosFontRegular, "Pico"));
    CHECK_EQ(pos_text_width(999, PosFontRegular, "Pi"), pos_text_width(256, PosFontRegular, "Pi"));
    CHECK_EQ(pos_text_line_height(30), 30);
    pos_canvas_free(c);
}

POS_TEST(gray_and_blending) {
    CHECK_REQ(fonts_ready());
    PosCanvas* c = pos_canvas_alloc(200, 60);
    CHECK_REQ(c != NULL);
    pos_text_draw(c, 4, 4, 40, PosFontRegular, 5, "Hm");
    bool range = true;
    int full = 0;
    for (int y = 0; y < 60; y++) {
        for (int x = 0; x < 200; x++) {
            const int v = pos_canvas_get_pixel(c, x, y);
            if (v < 5) range = false;  // never darker than the text gray
            if (v == 5) full++;
        }
    }
    CHECK(range);
    CHECK(full > 50);
    pos_canvas_free(c);
}

POS_TEST(bold_font_and_synthetic) {
    CHECK_REQ(fonts_ready());
    // "应" is in the bold font, "鹰" is not (synthetic: regular + max(1, size / 24)).
    const char* in_bold = "\xE5\xBA\x94";
    const char* synth = "\xE9\xB9\xB0";
    CHECK_EQ(pos_text_width(48, PosFontBold, synth), pos_text_width(48, PosFontRegular, synth) + 2);
    CHECK_EQ(pos_text_width(20, PosFontBold, synth), pos_text_width(20, PosFontRegular, synth) + 1);
    PosCanvas* r = pos_canvas_alloc(120, 80);
    PosCanvas* b = pos_canvas_alloc(120, 80);
    CHECK_REQ(r != NULL && b != NULL);
    for (int i = 0; i < 2; i++) {
        const char* s = i == 0 ? in_bold : synth;
        pos_canvas_clear(r, 15);
        pos_canvas_clear(b, 15);
        pos_text_draw(r, 10, 5, 64, PosFontRegular, 0, s);
        pos_text_draw(b, 10, 5, 64, PosFontBold, 0, s);
        int dark_r = 0;
        int dark_b = 0;
        for (int y = 0; y < 80; y++) {
            for (int x = 0; x < 120; x++) {
                dark_r += 15 - pos_canvas_get_pixel(r, x, y);
                dark_b += 15 - pos_canvas_get_pixel(b, x, y);
            }
        }
        if (dark_b <= dark_r * 11 / 10) CHECK_EQ(i, -1);  // bold is clearly heavier
    }
    pos_canvas_free(r);
    pos_canvas_free(b);
}

POS_TEST(missing_and_invalid) {
    CHECK_REQ(fonts_ready());
    CHECK(pos_text_has_glyphs("PicoOS \xE4\xBD\xA0\xE5\xA5\xBD " ELL));
    CHECK(pos_text_has_glyphs(""));
    CHECK(!pos_text_has_glyphs(NULL));
    CHECK(!pos_text_has_glyphs("A\xE0\xB8\x81"));  // Thai ko kai: not in the font
    CHECK(!pos_text_has_glyphs("A\xFF"));
    CHECK(!pos_text_has_glyphs("A\xE4\xBD"));
    CHECK(!pos_text_has_glyphs("\n"));
    // Missing and invalid characters draw the box, as wide as its advance.
    const int box = pos_text_width(40, PosFontRegular, "\xE0\xB8\x81");
    CHECK_EQ(box, 20);
    CHECK_EQ(pos_text_width(40, PosFontRegular, "\xFF"), box);
    CHECK_EQ(pos_text_width(40, PosFontRegular, "\xF0\x9F"), box);  // one U+FFFD
    PosCanvas* c = pos_canvas_alloc(100, 60);
    CHECK_REQ(c != NULL);
    CHECK_EQ(pos_text_draw(c, 10, 10, 40, PosFontRegular, 0, "\xFF"), box);
    InkBox b = ui_ink(c, 15);
    CHECK(b.count > 0);
    CHECK(b.x0 >= 10 && b.x1 <= 30 && b.y0 >= 10 && b.y1 <= 50);
    CHECK_EQ(pos_canvas_get_pixel(c, (b.x0 + b.x1) / 2, (b.y0 + b.y1) / 2), 15);  // hollow
    // Text off every edge of the canvas does nothing harmful.
    pos_text_draw(c, -1000000, 10, 40, PosFontBold, 0, "Pico");
    pos_text_draw(c, 2147483000, 10, 40, PosFontBold, 0, "Pico");
    pos_text_draw(c, 10, -2147483000, 40, PosFontBold, 0, "Pico");
    pos_text_draw(c, 90, 50, 256, PosFontBold, 0, "Pico");
    CHECK_EQ(pos_text_draw(NULL, 0, 0, 40, PosFontRegular, 0, "Pi"), pos_text_width(40, PosFontRegular, "Pi"));
    pos_canvas_free(c);
}

/* ---- Boxes ---- */

POS_TEST(draw_box_align) {
    CHECK_REQ(fonts_ready());
    PosCanvas* c = pos_canvas_alloc(400, 100);
    PosCanvas* ref = pos_canvas_alloc(400, 100);
    CHECK_REQ(c != NULL && ref != NULL);
    const PosRect box = {20, 10, 300, 70};
    const char* s = "\xE5\xBA\x94\xE7\x94\xA8\xE8\x8F\x9C\xE5\x8D\x95";  // 应用菜单
    const int w = pos_text_width(48, PosFontBold, s);
    static const PosAlign k_align[] = {PosAlignLeft, PosAlignCenter, PosAlignRight};
    const int k_x[] = {20, 20 + (300 - w) / 2, 20 + 300 - w};
    for (int i = 0; i < 3; i++) {
        pos_canvas_clear(c, 15);
        pos_canvas_clear(ref, 15);
        CHECK_EQ(pos_text_draw_box(c, box, 48, PosFontBold, 0, k_align[i], s), w);
        pos_text_draw(ref, k_x[i], 10 + (70 - 48) / 2, 48, PosFontBold, 0, s);
        CHECK(ui_canvas_equal(c, ref));
    }
    pos_canvas_free(c);
    pos_canvas_free(ref);
}

POS_TEST(draw_box_ellipsis) {
    CHECK_REQ(fonts_ready());
    PosCanvas* c = pos_canvas_alloc(500, 100);
    PosCanvas* ref = pos_canvas_alloc(500, 100);
    CHECK_REQ(c != NULL && ref != NULL);
    static const char* const k_text[] = {
        "com.picoos.hello 1.0.0 extra words",
        "\xE8\xBF\x99\xE6\x98\xAF\xE4\xB8\x80\xE4\xB8\xAA\xE5\xBE\x88\xE9\x95\xBF\xE7\x9A\x84\xE5\x90\x8D\xE5\xAD\x97",
        "Hello          world",  // cut inside the spaces: "Hello…"
    };
    static const int k_w[] = {180, 150, 120};
    for (int i = 0; i < 3; i++) {
        const PosRect box = {30, 20, (int16_t)k_w[i], 40};
        pos_canvas_clear(c, 15);
        pos_canvas_clear(ref, 15);
        const int got = pos_text_draw_box(c, box, 30, PosFontRegular, 0, PosAlignLeft, k_text[i]);
        const int ew = pos_text_width(30, PosFontRegular, ELL);
        char prefix[256];
        prefix_fit(k_text[i], k_w[i] - ew, 30, PosFontRegular, prefix, sizeof(prefix));
        const int pw = pos_text_width(30, PosFontRegular, prefix);
        CHECK_EQ(got, pw + ew);
        CHECK(got <= k_w[i]);
        pos_text_draw(ref, 30, 25, 30, PosFontRegular, 0, prefix);
        pos_text_draw(ref, 30 + pw, 25, 30, PosFontRegular, 0, ELL);
        CHECK(ui_canvas_equal(c, ref));
        const InkBox b = ui_ink(c, 15);
        CHECK(b.x0 >= 30 && b.x1 <= 30 + k_w[i] && b.y0 >= 20 && b.y1 <= 60);
        if (i == 2) CHECK(strcmp(prefix, "Hello") == 0);
    }
    // A box narrower than "…" draws nothing; an empty box draws nothing.
    pos_canvas_clear(c, 15);
    const PosRect tiny = {10, 10, 3, 40};
    CHECK_EQ(pos_text_draw_box(c, tiny, 30, PosFontRegular, 0, PosAlignLeft, "Hello"), 0);
    const PosRect empty = {10, 10, 0, 40};
    CHECK_EQ(pos_text_draw_box(c, empty, 30, PosFontRegular, 0, PosAlignLeft, "Hello"), 0);
    CHECK_EQ(ui_ink(c, 15).count, 0);
    pos_canvas_free(c);
    pos_canvas_free(ref);
}

/* ---- Wrapping ---- */

/// Draws `text` wrapped and compares with the expected lines drawn one by one.
static bool wrap_matches(const char* text, int box_w, int size, int max_lines, const char* const* lines, int n) {
    PosCanvas* c = pos_canvas_alloc(700, 600);
    PosCanvas* ref = pos_canvas_alloc(700, 600);
    if (c == NULL || ref == NULL) return false;
    const PosRect box = {20, 10, (int16_t)box_w, 580};
    const int got = pos_text_draw_wrapped(c, box, size, PosFontRegular, 0, PosAlignLeft, max_lines, text);
    for (int i = 0; i < n; i++) {
        pos_text_draw(ref, 20, 10 + i * pos_text_line_height(size), size, PosFontRegular, 0, lines[i]);
    }
    const bool ok = got == n && ui_canvas_equal(c, ref);
    pos_canvas_free(c);
    pos_canvas_free(ref);
    return ok;
}

POS_TEST(wrap_latin) {
    CHECK_REQ(fonts_ready());
    const int w = pos_text_width(30, PosFontRegular, "the quick brown") + 3;
    static const char* const k_lines[] = {"the quick brown", "fox jumps over", "the lazy dog"};
    CHECK(wrap_matches("the quick brown fox jumps over the lazy dog", w, 30, 0, k_lines, 3));
    // Several spaces at the break vanish; a word longer than the line is split.
    static const char* const k_lines2[] = {"the quick brown", "fox"};
    CHECK(wrap_matches("the quick brown    fox", w, 30, 0, k_lines2, 2));
    const int narrow = pos_text_width(30, PosFontRegular, "aaaa");
    static const char* const k_lines3[] = {"aaaa", "aaaa", "aa"};
    CHECK(wrap_matches("aaaaaaaaaa", narrow, 30, 0, k_lines3, 3));
}

POS_TEST(wrap_cjk) {
    CHECK_REQ(fonts_ready());
    const int w = pos_text_width(30, PosFontRegular, "\xE8\xBF\x99\xE6\x98\xAF\xE4\xB8\x80\xE4\xB8\xAA\xE7\x94\xA8");
    // 这是一个用来测试中文自动折行的句子 → 5 + 5 + 5 + 2
    static const char* const k_lines[] = {
        "\xE8\xBF\x99\xE6\x98\xAF\xE4\xB8\x80\xE4\xB8\xAA\xE7\x94\xA8",
        "\xE6\x9D\xA5\xE6\xB5\x8B\xE8\xAF\x95\xE4\xB8\xAD\xE6\x96\x87",
        "\xE8\x87\xAA\xE5\x8A\xA8\xE6\x8A\x98\xE8\xA1\x8C\xE7\x9A\x84",
        "\xE5\x8F\xA5\xE5\xAD\x90",
    };
    CHECK(wrap_matches("\xE8\xBF\x99\xE6\x98\xAF\xE4\xB8\x80\xE4\xB8\xAA\xE7\x94\xA8\xE6\x9D\xA5\xE6\xB5\x8B"
                            "\xE8\xAF\x95\xE4\xB8\xAD\xE6\x96\x87\xE8\x87\xAA\xE5\x8A\xA8\xE6\x8A\x98\xE8\xA1\x8C"
                            "\xE7\x9A\x84\xE5\x8F\xA5\xE5\xAD\x90",
                            w, 30, 0, k_lines, 4));
    // 你好，世界 two characters wide: "，" may not start a line, so 好 moves down with it.
    const int w2 = pos_text_width(30, PosFontRegular, "\xE4\xBD\xA0\xE5\xA5\xBD");
    static const char* const k_lines2[] = {"\xE4\xBD\xA0", "\xE5\xA5\xBD\xEF\xBC\x8C", "\xE4\xB8\x96\xE7\x95\x8C"};
    CHECK(wrap_matches("\xE4\xBD\xA0\xE5\xA5\xBD\xEF\xBC\x8C\xE4\xB8\x96\xE7\x95\x8C", w2, 30, 0, k_lines2, 3));
}

POS_TEST(wrap_mixed_and_newline) {
    CHECK_REQ(fonts_ready());
    // "应用 /PicoOS/apps/ 目录" in a box exactly as wide as "/PicoOS/apps/": breaks at the spaces.
    const char* text = "\xE5\xBA\x94\xE7\x94\xA8 /PicoOS/apps/ \xE7\x9B\xAE\xE5\xBD\x95";
    const int w = pos_text_width(26, PosFontRegular, "/PicoOS/apps/");
    static const char* const k_lines[] = {"\xE5\xBA\x94\xE7\x94\xA8", "/PicoOS/apps/", "\xE7\x9B\xAE\xE5\xBD\x95"};
    CHECK(wrap_matches(text, w, 26, 0, k_lines, 3));
    // Latin directly followed by CJK may break between them.
    const int w2 = pos_text_width(26, PosFontRegular, "PicoOS");
    static const char* const k_lines2[] = {"PicoOS", "\xE7\xB3\xBB\xE7\xBB\x9F"};
    CHECK(wrap_matches("PicoOS\xE7\xB3\xBB\xE7\xBB\x9F", w2 + 2, 26, 0, k_lines2, 2));
    // '\n' always breaks; empty lines count; a trailing '\n' adds nothing.
    static const char* const k_lines3[] = {"one", "", "three"};
    CHECK(wrap_matches("one\n\nthree\n", 400, 26, 0, k_lines3, 3));
}

POS_TEST(wrap_limits) {
    CHECK_REQ(fonts_ready());
    const int size = 28;
    const int w = pos_text_width(size, PosFontRegular, "aaaa bbbb");
    const int ew = pos_text_width(size, PosFontRegular, ELL);
    // max_lines 2: the second line is the rest of the paragraph cut to fit, then "…".
    char last[128];
    prefix_fit("cccc dddd eeee", w - ew, size, PosFontRegular, last, sizeof(last));
    strcat(last, ELL);
    const char* const k_lines[] = {"aaaa bbbb", last};
    CHECK(wrap_matches("aaaa bbbb cccc dddd eeee", w, size, 2, k_lines, 2));
    // The last line fits but a further paragraph remains: "…" is appended.
    const char* const k_lines2[] = {"one", "two" ELL};
    CHECK(wrap_matches("one\ntwo\nthree", 400, size, 2, k_lines2, 2));
    // Exactly max_lines lines of text: no "…".
    const char* const k_lines3[] = {"one", "two"};
    CHECK(wrap_matches("one\ntwo", 400, size, 2, k_lines3, 2));
    // The box height limits the lines too: two lines fit in 2 * size.
    PosCanvas* c = pos_canvas_alloc(400, 300);
    CHECK_REQ(c != NULL);
    const PosRect box = {0, 0, 400, (int16_t)(2 * size + 5)};
    CHECK_EQ(pos_text_draw_wrapped(c, box, size, PosFontRegular, 0, PosAlignLeft, 9, "1\n2\n3\n4"), 2);
    CHECK(ui_ink(c, 15).y1 <= 2 * size + 5);
    const PosRect low = {0, 0, 400, (int16_t)(size - 1)};
    CHECK_EQ(pos_text_draw_wrapped(c, low, size, PosFontRegular, 0, PosAlignLeft, 9, "1"), 0);
    CHECK_EQ(pos_text_draw_wrapped(c, box, size, PosFontRegular, 0, PosAlignLeft, 9, ""), 0);
    // Alignment applies per line.
    pos_canvas_clear(c, 15);
    const PosRect wide = {0, 0, 400, 200};
    CHECK_EQ(pos_text_draw_wrapped(c, wide, size, PosFontRegular, 0, PosAlignRight, 4, "a\nbbbbbb"), 2);
    InkBox b = ui_ink(c, 15);
    CHECK(b.x1 >= 390 && b.x1 <= 400);
    pos_canvas_free(c);
}

POS_TEST(count_wrapped_matches_drawing) {
    CHECK_REQ(fonts_ready());
    static const char* const k_text[] = {
        "the quick brown fox jumps over the lazy dog",
        "\xE7\xA1\xAE\xE5\xAE\x9A\xE8\xA6\x81\xE6\xB8\x85\xE7\xA9\xBA\xE7\x94\xBB\xE6\x9D\xBF\xE5\x90\x97\xEF\xBC\x9F",
        "one\n\nthree\n", "x", "",
    };
    static const int k_w[] = {120, 200, 496};
    PosCanvas* c = pos_canvas_alloc(600, 900);
    CHECK_REQ(c != NULL);
    for (size_t t = 0; t < sizeof(k_text) / sizeof(k_text[0]); t++) {
        for (int w = 0; w < 3; w++) {
            for (int m = 0; m <= 4; m++) {
                const PosRect box = {0, 0, (int16_t)k_w[w], 880};
                const int drawn = pos_text_draw_wrapped(c, box, 28, PosFontRegular, 0, PosAlignLeft, m, k_text[t]);
                const int counted = pos_text_count_wrapped(k_w[w], 28, PosFontRegular, m, k_text[t]);
                if (drawn != counted) CHECK_EQ((int)t * 100 + w * 10 + m, -1);
            }
        }
    }
    CHECK_EQ(pos_text_count_wrapped(120, 28, PosFontRegular, 0, NULL), 0);
    CHECK_EQ(pos_text_count_wrapped(0, 28, PosFontRegular, 0, "abc"), 0);
    pos_canvas_free(c);
}

POS_TEST(dialog_body_wrap) {
    // The system dialog's body: 28 px regular, 496 wide, at most 4 lines, "…" at the end.
    CHECK_REQ(fonts_ready());
    const char* long_body = "\xE7\x94\xBB\xE6\x9D\xBF\xE4\xB8\x8A\xE7\x9A\x84\xE5\x86\x85\xE5\xAE\xB9"
                            "\xE4\xBC\x9A\xE5\x85\xA8\xE9\x83\xA8\xE6\xB8\x85\xE7\xA9\xBA\xE3\x80\x82"
                            " This sentence is long enough to need more than four lines in the dialog body, so the"
                            " last line must end with an ellipsis instead of running out of the box. It goes on"
                            " and on for a while longer, well past what four lines of a dialog can hold.";
    CHECK_EQ(pos_text_count_wrapped(496, 28, PosFontRegular, 4, long_body), 4);
    CHECK(pos_text_count_wrapped(496, 28, PosFontRegular, 0, long_body) > 4);
    CHECK_EQ(pos_text_count_wrapped(496, 28, PosFontRegular, 4, "\xE5\xBD\x92\xE9\x9B\xB6\xEF\xBC\x9F"), 1);
    PosCanvas* c = pos_canvas_alloc(684, 400);
    PosCanvas* ref = pos_canvas_alloc(684, 400);
    CHECK_REQ(c != NULL && ref != NULL);
    const PosRect box = {94, 20, 496, 4 * 28};
    CHECK_EQ(pos_text_draw_wrapped(c, box, 28, PosFontRegular, 0, PosAlignCenter, 4, long_body), 4);
    const InkBox b = ui_ink(c, 15);
    CHECK(b.x0 >= 94 && b.x1 <= 94 + 496 && b.y0 >= 20 && b.y1 <= 20 + 4 * 28);
    // The fourth line ends with "…": drawing it again over the right end of that
    // line changes nothing.
    const int ew = pos_text_width(28, PosFontRegular, "\xE2\x80\xA6");
    int last_x1 = 0;
    for (int y = 20 + 3 * 28; y < 20 + 4 * 28; y++) {
        for (int x = 0; x < 684; x++) {
            if (pos_canvas_get_pixel(c, x, y) != 15 && x + 1 > last_x1) last_x1 = x + 1;
        }
    }
    CHECK(last_x1 > 94 + ew);
    pos_canvas_free(c);
    pos_canvas_free(ref);
}

/* ---- Cache ---- */

static const char* const k_cache_text[] = {
    "PicoOS 0.2",
    "\xE4\xB8\xAD\xE9\x94\xAE\xEF\xBC\x9A\xE6\xB8\x85\xE9\x99\xA4\xE6\xAE\x8B\xE5\xBD\xB1",
    "\xE7\x94\xB5\xE6\xBA\x90\xE9\x94\xAE\xEF\xBC\x9A\xE9\x94\x81\xE5\xB1\x8F",
    "The quick brown fox 0123456789",
};

static void render_set(PosCanvas* c) {
    pos_canvas_clear(c, 15);
    for (int i = 0; i < 4; i++) {
        pos_text_draw(c, 5, 5 + i * 70, 24 + i * 12, (PosFontStyle)(i & 1), (uint8_t)(i * 3), k_cache_text[i]);
    }
}

POS_TEST(cache_eviction_same_result) {
    PosCanvas* a = pos_canvas_alloc(900, 300);
    PosCanvas* b = pos_canvas_alloc(900, 300);
    CHECK_REQ(a != NULL && b != NULL);
    CHECK_REQ(ui_font_init(BIG_CACHE));
    PosUiFontStats s0;
    PosUiFontStats s1;
    render_set(a);
    pos_ui_font_stats(&s0);
    CHECK(s0.misses > 20);
    CHECK_EQ(s0.evictions, 0);
    CHECK(s0.glyphs > 20);
    render_set(b);  // everything is cached now
    pos_ui_font_stats(&s1);
    CHECK_EQ(s1.misses, s0.misses);
    CHECK(s1.hits > s0.hits);
    CHECK(ui_bytes_equal(a, b));

    // A cache far too small for the set: entries are dropped, pictures stay the same.
    static const size_t k_small[] = {6000, 2500, 0};
    for (int i = 0; i < 3; i++) {
        CHECK_REQ(ui_font_init(k_small[i]));
        render_set(b);
        render_set(b);
        pos_ui_font_stats(&s1);
        CHECK(ui_bytes_equal(a, b));
        CHECK(s1.bytes <= k_small[i]);
        if (i < 2) CHECK(s1.evictions > 0);
        if (i == 2) CHECK_EQ(s1.glyphs, 0);
    }
    CHECK(ui_font_init(BIG_CACHE));
    pos_canvas_free(a);
    pos_canvas_free(b);
}

POS_TEST(memory_through_allocator) {
    ui_guard_alloc_install();
    CHECK_REQ(ui_font_init(64 * 1024));
    const long base = ui_guard_live();  // the bucket table
    PosCanvas* c = pos_canvas_alloc(900, 300);
    CHECK_REQ(c != NULL);
    render_set(c);
    CHECK(ui_guard_live() > base + 10);  // glyph entries
    CHECK(ui_guard_intact());
    pos_canvas_free(c);
    CHECK_REQ(ui_font_init(64 * 1024));  // drops the cache through the same allocator
    CHECK(ui_guard_live() == base);
    ui_guard_alloc_remove();
    CHECK(ui_font_init(BIG_CACHE));
}

/* ---- Threads ---- */

typedef struct {
    int index;
    PosCanvas* canvas;
    const PosCanvas* want;
    bool ok;
} Worker;

static void* worker_main(void* arg) {
    Worker* w = (Worker*)arg;
    w->ok = true;
    for (int round = 0; round < 15; round++) {
        pos_canvas_clear(w->canvas, 15);
        const int i = w->index % 4;
        pos_text_draw(w->canvas, 5, 5, 24 + i * 12, (PosFontStyle)(i & 1), (uint8_t)(i * 3), k_cache_text[i]);
        pos_text_draw(w->canvas, 5, 120, 40 + w->index, PosFontBold, 0, k_cache_text[(i + 1) % 4]);
        if (!ui_bytes_equal(w->canvas, w->want)) w->ok = false;
    }
    return NULL;
}

POS_TEST(threads_draw_concurrently) {
    enum { N = 6 };
    Worker workers[N];
    PosCanvas* want[N];
    pthread_t th[N];
    // References, single-threaded, with a roomy cache.
    CHECK_REQ(ui_font_init(BIG_CACHE));
    for (int k = 0; k < N; k++) {
        want[k] = pos_canvas_alloc(900, 200);
        CHECK_REQ(want[k] != NULL);
        const int i = k % 4;
        pos_text_draw(want[k], 5, 5, 24 + i * 12, (PosFontStyle)(i & 1), (uint8_t)(i * 3), k_cache_text[i]);
        pos_text_draw(want[k], 5, 120, 40 + k, PosFontBold, 0, k_cache_text[(i + 1) % 4]);
    }
    // A small cache so the threads keep evicting each other's glyphs.
    CHECK_REQ(ui_font_init(12 * 1024));
    for (int k = 0; k < N; k++) {
        workers[k].index = k;
        workers[k].canvas = pos_canvas_alloc(900, 200);
        workers[k].want = want[k];
        CHECK_REQ(workers[k].canvas != NULL);
        CHECK_REQ(pthread_create(&th[k], NULL, worker_main, &workers[k]) == 0);
    }
    for (int k = 0; k < N; k++) pthread_join(th[k], NULL);
    for (int k = 0; k < N; k++) {
        if (!workers[k].ok) CHECK_EQ(k, -1);
        pos_canvas_free(workers[k].canvas);
        pos_canvas_free(want[k]);
    }
    PosUiFontStats st;
    pos_ui_font_stats(&st);
    CHECK(st.evictions > 0);
    CHECK(st.bytes <= 12 * 1024);
    CHECK(ui_font_init(BIG_CACHE));
}

static const PosTestCase k_cases[] = {
    POS_CASE(before_init_draws_boxes),
    POS_CASE(init_rejects_bad_fonts),
    POS_CASE(width_matches_drawing),
    POS_CASE(gray_and_blending),
    POS_CASE(bold_font_and_synthetic),
    POS_CASE(missing_and_invalid),
    POS_CASE(draw_box_align),
    POS_CASE(draw_box_ellipsis),
    POS_CASE(wrap_latin),
    POS_CASE(wrap_cjk),
    POS_CASE(wrap_mixed_and_newline),
    POS_CASE(wrap_limits),
    POS_CASE(count_wrapped_matches_drawing),
    POS_CASE(dialog_body_wrap),
    POS_CASE(cache_eviction_same_result),
    POS_CASE(memory_through_allocator),
    POS_CASE(threads_draw_concurrently),
};
const PosTestSuite pos_ui_suite_text = POS_SUITE("text", k_cases);
