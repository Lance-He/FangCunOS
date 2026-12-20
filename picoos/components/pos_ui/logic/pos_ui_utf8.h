/*
 * UTF-8 decoding and line-break classes for pos_ui text. Pure C, host-tested.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define POS_UI_REPLACEMENT 0xFFFDu

/// Decode one code point at *s and advance *s past it. At the terminating NUL it
/// returns 0 and does not advance. Malformed input (stray continuation byte, bad
/// lead byte, truncated / overlong sequence, surrogate, > U+10FFFF) yields U+FFFD
/// and advances past the lead byte and the continuation bytes that were valid so
/// far; it never reads past a NUL.
uint32_t pos_ui_utf8_next(const char** s);

/// Hanzi, kana, hangul, CJK punctuation and full-width forms: a line may break
/// before or after them.
bool pos_ui_is_cjk(uint32_t cp);
/// Closing punctuation that must not start a line ("，。）" ...).
bool pos_ui_no_break_before(uint32_t cp);
/// Opening punctuation that must not end a line ("（《" ...).
bool pos_ui_no_break_after(uint32_t cp);

#ifdef __cplusplus
}
#endif
