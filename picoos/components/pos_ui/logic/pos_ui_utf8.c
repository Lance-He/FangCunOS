/*
 * UTF-8 decoding and line-break classes for pos_ui text.
 */
#include "pos_ui_utf8.h"

#include <stddef.h>

uint32_t pos_ui_utf8_next(const char** s) {
    const unsigned char* p = (const unsigned char*)*s;
    const unsigned char b0 = p[0];
    if (b0 == 0) return 0;
    if (b0 < 0x80) {
        *s = (const char*)(p + 1);
        return b0;
    }
    int len;
    uint32_t cp;
    uint32_t min;
    if (b0 >= 0xC2 && b0 <= 0xDF) {
        len = 2;
        cp = b0 & 0x1Fu;
        min = 0x80;
    } else if (b0 >= 0xE0 && b0 <= 0xEF) {
        len = 3;
        cp = b0 & 0x0Fu;
        min = 0x800;
    } else if (b0 >= 0xF0 && b0 <= 0xF4) {
        len = 4;
        cp = b0 & 0x07u;
        min = 0x10000;
    } else {
        // 0x80..0xC1 (continuation or overlong 2-byte lead) or 0xF5..0xFF.
        *s = (const char*)(p + 1);
        return POS_UI_REPLACEMENT;
    }
    for (int i = 1; i < len; i++) {
        const unsigned char b = p[i];  // a NUL is not a continuation byte: we stop on it
        if ((b & 0xC0) != 0x80) {
            *s = (const char*)(p + i);
            return POS_UI_REPLACEMENT;
        }
        cp = (cp << 6) | (b & 0x3Fu);
    }
    *s = (const char*)(p + len);
    if (cp < min || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) return POS_UI_REPLACEMENT;
    return cp;
}

bool pos_ui_is_cjk(uint32_t cp) {
    return (cp >= 0x2E80 && cp <= 0x9FFF)      // radicals, CJK punctuation, kana, hanzi
           || (cp >= 0xAC00 && cp <= 0xD7AF)   // hangul
           || (cp >= 0xF900 && cp <= 0xFAFF)   // compatibility ideographs
           || (cp >= 0xFE30 && cp <= 0xFE4F)   // vertical / compatibility forms
           || (cp >= 0xFF00 && cp <= 0xFFEF)   // full-width forms
           || (cp >= 0x20000 && cp <= 0x3FFFF);
}

static bool in_list(uint32_t cp, const uint32_t* list, size_t n) {
    for (size_t i = 0; i < n; i++) {
        if (list[i] == cp) return true;
    }
    return false;
}

bool pos_ui_no_break_before(uint32_t cp) {
    static const uint32_t k[] = {
        0xFF0C, 0x3002, 0x3001, 0xFF1B, 0xFF1A, 0xFF1F, 0xFF01, 0xFF09, 0x300B, 0x300D, 0x300F,
        0x3011, 0x3015, 0x3009, 0x2026, 0x2019, 0x201D, 0xFF5E, 0xFF05, 0x00B7, 0x30FB,
        ',', '.', ';', ':', '?', '!', ')', ']', '}', '%',
    };
    return in_list(cp, k, sizeof(k) / sizeof(k[0]));
}

bool pos_ui_no_break_after(uint32_t cp) {
    static const uint32_t k[] = {
        0xFF08, 0x300A, 0x300C, 0x300E, 0x3010, 0x3014, 0x3008, 0x2018, 0x201C, '(', '[', '{',
    };
    return in_list(cp, k, sizeof(k) / sizeof(k[0]));
}
