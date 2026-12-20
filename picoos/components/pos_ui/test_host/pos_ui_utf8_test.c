/*
 * Host tests for the UTF-8 decoder and line-break classes (M2 spec §5.2, §5.4).
 */
#include "pos_test.h"
#include "pos_ui_utf8.h"

#define RC POS_UI_REPLACEMENT

/// Decode everything; returns the count and fills cps. *consumed = bytes used.
static int decode_all(const char* s, uint32_t* cps, int max, int* consumed) {
    const char* p = s;
    int n = 0;
    while (n < max) {
        const uint32_t cp = pos_ui_utf8_next(&p);
        if (cp == 0) break;
        cps[n++] = cp;
    }
    *consumed = (int)(p - s);
    return n;
}

POS_TEST(ascii_and_multibyte) {
    uint32_t cp[8];
    int used = 0;
    // "A" "é" "中" "😀" "~"
    const int n = decode_all("A\xC3\xA9\xE4\xB8\xAD\xF0\x9F\x98\x80~", cp, 8, &used);
    POS_EXPECT_EQ_INT(n, 5);
    POS_EXPECT_EQ_INT(cp[0], 'A');
    POS_EXPECT_EQ_INT(cp[1], 0xE9);
    POS_EXPECT_EQ_INT(cp[2], 0x4E2D);
    POS_EXPECT_EQ_INT(cp[3], 0x1F600);
    POS_EXPECT_EQ_INT(cp[4], '~');
    POS_EXPECT_EQ_INT(used, 11);
    // Boundaries: U+007F, U+0080, U+07FF, U+0800, U+FFFF, U+10000, U+10FFFF.
    const int m = decode_all("\x7F\xC2\x80\xDF\xBF\xE0\xA0\x80\xEF\xBF\xBF\xF0\x90\x80\x80\xF4\x8F\xBF\xBF", cp, 8,
                             &used);
    POS_EXPECT_EQ_INT(m, 7);
    POS_EXPECT_EQ_INT(cp[1], 0x80);
    POS_EXPECT_EQ_INT(cp[2], 0x7FF);
    POS_EXPECT_EQ_INT(cp[3], 0x800);
    POS_EXPECT_EQ_INT(cp[4], 0xFFFF);
    POS_EXPECT_EQ_INT(cp[5], 0x10000);
    POS_EXPECT_EQ_INT(cp[6], 0x10FFFF);
}

POS_TEST(truncated_stops_at_nul) {
    // Lead bytes cut short by the terminator: one U+FFFD, then the end. The bytes
    // after the NUL ("X") must never be read as part of the sequence.
    static const char k2[] = "\xC3\0X";
    static const char k3[] = "\xE4\xB8\0X";
    static const char k4[] = "\xF0\x9F\x98\0X";
    const char* const cases[] = {k2, k3, k4};
    const int lens[] = {1, 2, 3};
    for (int i = 0; i < 3; i++) {
        const char* p = cases[i];
        POS_EXPECT_EQ_INT(pos_ui_utf8_next(&p), RC);
        POS_EXPECT_EQ_INT(p - cases[i], lens[i]);
        POS_EXPECT_EQ_INT(pos_ui_utf8_next(&p), 0);
        POS_EXPECT_EQ_INT(p - cases[i], lens[i]);  // does not advance past the NUL
    }
    // Truncated in the middle of text: the next character survives.
    uint32_t cp[4];
    int used = 0;
    const int n = decode_all("\xE4\xB8" "A", cp, 4, &used);
    POS_EXPECT_EQ_INT(n, 2);
    POS_EXPECT_EQ_INT(cp[0], RC);
    POS_EXPECT_EQ_INT(cp[1], 'A');
}

POS_TEST(invalid_bytes) {
    uint32_t cp[16];
    int used = 0;
    // Stray continuation, 0xC0 / 0xC1 overlong leads, 0xF5 / 0xFF.
    int n = decode_all("\x80" "a" "\xC0\xAF" "\xC1\xBF" "\xF5\x80" "\xFF", cp, 16, &used);
    POS_EXPECT_EQ_INT(cp[0], RC);
    POS_EXPECT_EQ_INT(cp[1], 'a');
    for (int i = 2; i < n; i++) POS_EXPECT_EQ_INT(cp[i], RC);
    POS_EXPECT_EQ_INT(used, 9);
    POS_EXPECT_EQ_INT(n, 9);  // each bad byte becomes its own U+FFFD
    // Overlong 3-byte, surrogate, above U+10FFFF: one U+FFFD each.
    n = decode_all("\xE0\x80\xAF" "\xED\xA0\x80" "\xF4\x90\x80\x80" "z", cp, 16, &used);
    POS_EXPECT_EQ_INT(n, 4);
    POS_EXPECT_EQ_INT(cp[0], RC);
    POS_EXPECT_EQ_INT(cp[1], RC);
    POS_EXPECT_EQ_INT(cp[2], RC);
    POS_EXPECT_EQ_INT(cp[3], 'z');
    // A lead byte followed by a non-continuation keeps that byte.
    n = decode_all("\xE4" "b", cp, 16, &used);
    POS_EXPECT_EQ_INT(n, 2);
    POS_EXPECT_EQ_INT(cp[1], 'b');
}

POS_TEST(break_classes) {
    POS_EXPECT(pos_ui_is_cjk(0x4E2D));   // 中
    POS_EXPECT(pos_ui_is_cjk(0x3002));   // 。
    POS_EXPECT(pos_ui_is_cjk(0xFF0C));   // ，
    POS_EXPECT(!pos_ui_is_cjk('A'));
    POS_EXPECT(!pos_ui_is_cjk(0x2026));  // …
    POS_EXPECT(pos_ui_no_break_before(0xFF0C));
    POS_EXPECT(pos_ui_no_break_before(0x3002));
    POS_EXPECT(pos_ui_no_break_before(0x2026));
    POS_EXPECT(!pos_ui_no_break_before(0x4E2D));
    POS_EXPECT(pos_ui_no_break_after(0x300A));  // 《
    POS_EXPECT(!pos_ui_no_break_after(0x300B));
}

static const PosTestCase k_cases[] = {
    POS_CASE(ascii_and_multibyte),
    POS_CASE(truncated_stops_at_nul),
    POS_CASE(invalid_bytes),
    POS_CASE(break_classes),
};
const PosTestSuite pos_ui_suite_utf8 = POS_SUITE("utf8", k_cases);
