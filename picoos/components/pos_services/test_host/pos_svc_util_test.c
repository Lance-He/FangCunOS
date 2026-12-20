/*
 * Host tests for logic/pos_svc_util.c.
 */
#include <string.h>

#include "pos_svc_util.h"
#include "pos_test.h"

POS_TEST(crc32_reference) {
    POS_EXPECT(pos_crc32_update(0, "123456789", 9) == 0xCBF43926u);
    // Incremental equals one-shot.
    uint32_t c = pos_crc32_update(0, "1234", 4);
    c = pos_crc32_update(c, "56789", 5);
    POS_EXPECT(c == 0xCBF43926u);
    POS_EXPECT(pos_crc32_update(0, "", 0) == 0u);
}

POS_TEST(utf8_copy_never_cuts_a_character) {
    char buf[8];
    pos_utf8_copy(buf, sizeof(buf), "abc");
    POS_EXPECT(strcmp(buf, "abc") == 0);
    // "你好世界" is 12 bytes; 7 usable bytes hold two characters.
    pos_utf8_copy(buf, sizeof(buf), "你好世界");
    POS_EXPECT(strcmp(buf, "你好") == 0);
    pos_utf8_copy(buf, 4, "a你");
    POS_EXPECT(strcmp(buf, "a") == 0);
    pos_utf8_copy(buf, 1, "abc");
    POS_EXPECT(buf[0] == '\0');
    pos_utf8_copy(buf, sizeof(buf), NULL);
    POS_EXPECT(buf[0] == '\0');
}

POS_TEST(minute_tick_valid_clock) {
    PosMinuteTracker t = { 0 };
    POS_EXPECT(!pos_minute_tick(&t, true, 600, 0));
    POS_EXPECT(!pos_minute_tick(&t, true, 659, 1000));
    POS_EXPECT(pos_minute_tick(&t, true, 660, 2000));
    POS_EXPECT(!pos_minute_tick(&t, true, 661, 3000));
}

POS_TEST(minute_tick_unset_clock_every_60_s) {
    PosMinuteTracker t = { 0 };
    POS_EXPECT(!pos_minute_tick(&t, false, 0, 1000));
    POS_EXPECT(!pos_minute_tick(&t, false, 0, 60999));
    POS_EXPECT(pos_minute_tick(&t, false, 0, 61000));
    POS_EXPECT(!pos_minute_tick(&t, false, 0, 62000));
    // Clock becomes valid: tick at once.
    POS_EXPECT(pos_minute_tick(&t, true, 1234, 63000));
}

POS_TEST(format_hhmm_and_notice) {
    char buf[64];
    pos_format_hhmm(buf, sizeof(buf), 86400u * 3u + 14u * 3600u + 5u * 60u + 59u);
    POS_EXPECT(strcmp(buf, "14:05") == 0);
    pos_format_date(buf, sizeof(buf), 1797343500u);   // 2026-12-15 Tue
    POS_EXPECT(strcmp(buf, "12月15日 星期二") == 0);
    pos_format_crash_notice(buf, sizeof(buf), "画板", true);
    POS_EXPECT(strcmp(buf, "画板 未响应，系统已重启") == 0);
    pos_format_crash_notice(buf, sizeof(buf), "你好", false);
    POS_EXPECT(strcmp(buf, "你好 异常退出") == 0);
    // M5: the crash / hang that disabled the app says so.
    pos_format_disabled_notice(buf, sizeof(buf), "崩溃测试", 2);
    POS_EXPECT(strcmp(buf, "崩溃测试 连续出错 2 次，已停用") == 0);
    pos_format_disabled_notice(buf, sizeof(buf), "", 2);
    POS_EXPECT(strcmp(buf, "应用 连续出错 2 次，已停用") == 0);
    pos_format_disabled_notice(buf, sizeof(buf), NULL, 2);
    POS_EXPECT(strcmp(buf, "应用 连续出错 2 次，已停用") == 0);
}

POS_TEST(eventlog_rotation) {
    POS_EXPECT(!pos_eventlog_should_rotate(0, 100));
    POS_EXPECT(!pos_eventlog_should_rotate(-1, 100));
    POS_EXPECT(!pos_eventlog_should_rotate(64 * 1024 - 100, 100));
    POS_EXPECT(pos_eventlog_should_rotate(64 * 1024 - 100, 101));
}

POS_TEST(ms_elapsed_wraps) {
    POS_EXPECT(pos_ms_elapsed(100, 0xFFFFFF00u, 300));
    POS_EXPECT(!pos_ms_elapsed(100, 0xFFFFFF00u, 400));
}

static const PosTestCase k_cases[] = {
    POS_CASE(crc32_reference),
    POS_CASE(utf8_copy_never_cuts_a_character),
    POS_CASE(minute_tick_valid_clock),
    POS_CASE(minute_tick_unset_clock_every_60_s),
    POS_CASE(format_hhmm_and_notice),
    POS_CASE(eventlog_rotation),
    POS_CASE(ms_elapsed_wraps),
};

const PosTestSuite pos_svc_suite_util = POS_SUITE("util", k_cases);
