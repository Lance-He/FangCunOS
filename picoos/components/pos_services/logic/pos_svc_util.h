/*
 * Small pure helpers of pos_services (M2 spec §6). Host-tested.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/// CRC-32 (IEEE 802.3, the zlib / Python binascii.crc32 one). Start with crc = 0.
uint32_t pos_crc32_update(uint32_t crc, const void* data, size_t len);

/// Copy at most dst_size - 1 bytes of `src` without cutting a UTF-8 sequence.
void pos_utf8_copy(char* dst, size_t dst_size, const char* src);

/// Wall-clock minute tracking for PosSysEventMinute: true when the minute of the
/// local clock changed since the last call, or, with the clock unset, when 60 s
/// of uptime have passed since the last tick.
typedef struct {
    bool started;
    bool last_valid;
    uint32_t last_minute;      ///< unix_sec / 60 when the clock is valid
    uint32_t last_tick_ms;     ///< uptime of the last tick when it is not
} PosMinuteTracker;
bool pos_minute_tick(PosMinuteTracker* t, bool time_valid, uint32_t unix_sec, uint32_t now_ms);

/// "HH:MM" of a local unix time.
void pos_format_hhmm(char* out, size_t out_size, uint32_t unix_sec);
/// "12月16日 星期三" of a local unix time.
void pos_format_date(char* out, size_t out_size, uint32_t unix_sec);

/// User notice after a restart caused by an app (spec §6.5).
void pos_format_crash_notice(char* out, size_t out_size, const char* name, bool hung);
/// M5: the notice when that crash / hang disabled the app (spec §4):
/// "<名称> 连续出错 2 次，已停用".
void pos_format_disabled_notice(char* out, size_t out_size, const char* name, int crashes);

/// The event log is rotated (renamed to events.old.log) once it reaches this size.
#define POS_EVENTLOG_MAX_BYTES (64u * 1024u)
bool pos_eventlog_should_rotate(long current_size, size_t line_len);

/// Time-window helper with wrap-safe millisecond arithmetic.
static inline bool pos_ms_elapsed(uint32_t now_ms, uint32_t since_ms, uint32_t span_ms) {
    return (uint32_t)(now_ms - since_ms) >= span_ms;
}

#ifdef __cplusplus
}
#endif
