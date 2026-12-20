/*
 * Small pure helpers of pos_services, see pos_svc_util.h.
 */
#include "pos_svc_util.h"

#include <stdio.h>
#include <string.h>

uint32_t pos_crc32_update(uint32_t crc, const void* data, size_t len) {
    const uint8_t* p = data;
    crc = ~crc;
    for (size_t i = 0; i < len; i++) {
        crc ^= p[i];
        for (int k = 0; k < 8; k++) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}

void pos_utf8_copy(char* dst, size_t dst_size, const char* src) {
    if (dst == NULL || dst_size == 0) return;
    dst[0] = '\0';
    if (src == NULL) return;
    size_t n = strlen(src);
    if (n >= dst_size) {
        n = dst_size - 1;
        // Back off over continuation bytes, then drop the lead byte they belong to.
        while (n > 0 && ((unsigned char)src[n] & 0xC0) == 0x80) n--;
    }
    memcpy(dst, src, n);
    dst[n] = '\0';
}

bool pos_minute_tick(PosMinuteTracker* t, bool time_valid, uint32_t unix_sec, uint32_t now_ms) {
    if (t == NULL) return false;
    const uint32_t minute = unix_sec / 60u;
    if (!t->started) {
        t->started = true;
        t->last_valid = time_valid;
        t->last_minute = minute;
        t->last_tick_ms = now_ms;
        return false;
    }
    bool tick = false;
    if (time_valid) {
        tick = !t->last_valid || minute != t->last_minute;
    } else {
        tick = t->last_valid || pos_ms_elapsed(now_ms, t->last_tick_ms, 60000u);
    }
    if (tick) t->last_tick_ms = now_ms;
    t->last_valid = time_valid;
    t->last_minute = minute;
    return tick;
}

void pos_format_hhmm(char* out, size_t out_size, uint32_t unix_sec) {
    if (out == NULL || out_size == 0) return;
    const uint32_t day_sec = unix_sec % 86400u;
    snprintf(out, out_size, "%02u:%02u", (unsigned)(day_sec / 3600u), (unsigned)(day_sec / 60u % 60u));
}

void pos_format_date(char* out, size_t out_size, uint32_t unix_sec) {
    if (out == NULL || out_size == 0) return;
    const uint32_t days = unix_sec / 86400u;
    const int weekday = (int)((days + 4u) % 7u);
    const uint32_t z = days + 719468u;
    const uint32_t era = z / 146097u;
    const uint32_t doe = z - era * 146097u;
    const uint32_t yoe = (doe - doe / 1460u + doe / 36524u - doe / 146096u) / 365u;
    const uint32_t doy = doe - (365u * yoe + yoe / 4u - yoe / 100u);
    const uint32_t mp = (5u * doy + 2u) / 153u;
    const uint32_t d = doy - (153u * mp + 2u) / 5u + 1u;
    const uint32_t m = mp < 10u ? mp + 3u : mp - 9u;
    static const char* const k_week[7] = { "日", "一", "二", "三", "四", "五", "六" };
    snprintf(out, out_size, "%u月%u日 星期%s", (unsigned)m, (unsigned)d, k_week[weekday]);
}

void pos_format_crash_notice(char* out, size_t out_size, const char* name, bool hung) {
    if (out == NULL || out_size == 0) return;
    if (name == NULL || name[0] == '\0') name = "应用";
    snprintf(out, out_size, hung ? "%s 未响应，系统已重启" : "%s 异常退出", name);
}

void pos_format_disabled_notice(char* out, size_t out_size, const char* name, int crashes) {
    if (out == NULL || out_size == 0) return;
    if (name == NULL || name[0] == '\0') name = "应用";
    snprintf(out, out_size, "%s 连续出错 %d 次，已停用", name, crashes);
}

bool pos_eventlog_should_rotate(long current_size, size_t line_len) {
    if (current_size <= 0) return false;
    return (unsigned long)current_size + line_len > POS_EVENTLOG_MAX_BYTES;
}
