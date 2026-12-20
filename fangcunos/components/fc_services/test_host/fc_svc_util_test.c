/*
 * Host tests for logic/fc_svc_util.c.
 */
#include <string.h>

#include "fc_svc_util.h"
#include "fc_test.h"

FC_TEST(crc32_reference) {
    FC_EXPECT(fc_crc32_update(0, "123456789", 9) == 0xCBF43926u);
    // Incremental equals one-shot.
    uint32_t c = fc_crc32_update(0, "1234", 4);
    c = fc_crc32_update(c, "56789", 5);
    FC_EXPECT(c == 0xCBF43926u);
    FC_EXPECT(fc_crc32_update(0, "", 0) == 0u);
}

FC_TEST(utf8_copy_never_cuts_a_character) {
    char buf[8];
    fc_utf8_copy(buf, sizeof(buf), "abc");
    FC_EXPECT(strcmp(buf, "abc") == 0);
    // "你好世界" is 12 bytes; 7 usable bytes hold two characters.
    fc_utf8_copy(buf, sizeof(buf), "你好世界");
    FC_EXPECT(strcmp(buf, "你好") == 0);
    fc_utf8_copy(buf, 4, "a你");
    FC_EXPECT(strcmp(buf, "a") == 0);
    fc_utf8_copy(buf, 1, "abc");
    FC_EXPECT(buf[0] == '\0');
    fc_utf8_copy(buf, sizeof(buf), NULL);
    FC_EXPECT(buf[0] == '\0');
}

FC_TEST(minute_tick_valid_clock) {
    FcMinuteTracker t = { 0 };
    FC_EXPECT(!fc_minute_tick(&t, true, 600, 0));
    FC_EXPECT(!fc_minute_tick(&t, true, 659, 1000));
    FC_EXPECT(fc_minute_tick(&t, true, 660, 2000));
    FC_EXPECT(!fc_minute_tick(&t, true, 661, 3000));
}

FC_TEST(minute_tick_unset_clock_every_60_s) {
    FcMinuteTracker t = { 0 };
    FC_EXPECT(!fc_minute_tick(&t, false, 0, 1000));
    FC_EXPECT(!fc_minute_tick(&t, false, 0, 60999));
    FC_EXPECT(fc_minute_tick(&t, false, 0, 61000));
    FC_EXPECT(!fc_minute_tick(&t, false, 0, 62000));
    // Clock becomes valid: tick at once.
    FC_EXPECT(fc_minute_tick(&t, true, 1234, 63000));
}

FC_TEST(format_hhmm_and_notice) {
    char buf[64];
    fc_format_hhmm(buf, sizeof(buf), 86400u * 3u + 14u * 3600u + 5u * 60u + 59u);
    FC_EXPECT(strcmp(buf, "14:05") == 0);
    fc_format_date(buf, sizeof(buf), 1797343500u);   // 2026-12-15 Tue
    FC_EXPECT(strcmp(buf, "12月15日 星期二") == 0);
    fc_format_crash_notice(buf, sizeof(buf), "画板", true);
    FC_EXPECT(strcmp(buf, "画板 未响应，系统已重启") == 0);
    fc_format_crash_notice(buf, sizeof(buf), "你好", false);
    FC_EXPECT(strcmp(buf, "你好 异常退出") == 0);
    // M5: the crash / hang that disabled the app says so.
    fc_format_disabled_notice(buf, sizeof(buf), "崩溃测试", 2);
    FC_EXPECT(strcmp(buf, "崩溃测试 连续出错 2 次，已停用") == 0);
    fc_format_disabled_notice(buf, sizeof(buf), "", 2);
    FC_EXPECT(strcmp(buf, "应用 连续出错 2 次，已停用") == 0);
    fc_format_disabled_notice(buf, sizeof(buf), NULL, 2);
    FC_EXPECT(strcmp(buf, "应用 连续出错 2 次，已停用") == 0);
}

FC_TEST(eventlog_rotation) {
    FC_EXPECT(!fc_eventlog_should_rotate(0, 100));
    FC_EXPECT(!fc_eventlog_should_rotate(-1, 100));
    FC_EXPECT(!fc_eventlog_should_rotate(64 * 1024 - 100, 100));
    FC_EXPECT(fc_eventlog_should_rotate(64 * 1024 - 100, 101));
}

FC_TEST(ms_elapsed_wraps) {
    FC_EXPECT(fc_ms_elapsed(100, 0xFFFFFF00u, 300));
    FC_EXPECT(!fc_ms_elapsed(100, 0xFFFFFF00u, 400));
}

static const FcTestCase k_cases[] = {
    FC_CASE(crc32_reference),
    FC_CASE(utf8_copy_never_cuts_a_character),
    FC_CASE(minute_tick_valid_clock),
    FC_CASE(minute_tick_unset_clock_every_60_s),
    FC_CASE(format_hhmm_and_notice),
    FC_CASE(eventlog_rotation),
    FC_CASE(ms_elapsed_wraps),
};

const FcTestSuite fc_svc_suite_util = FC_SUITE("util", k_cases);
