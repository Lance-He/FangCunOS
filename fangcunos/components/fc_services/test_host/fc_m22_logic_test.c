/*
 * Host tests for logic/fc_m22_logic.c (M2.2 spec §4.2, §4.3, §5.1).
 */
#include <stdio.h>
#include <string.h>

#include "fc_m22_logic.h"
#include "fc_test.h"

FC_TEST(reset_reason_text) {
    char b[32];
    FC_EXPECT(strcmp(fc_reset_reason_text(FC_RST_POWERON, b, sizeof(b)), "上电") == 0);
    FC_EXPECT(strcmp(fc_reset_reason_text(FC_RST_SW, b, sizeof(b)), "软件重启") == 0);
    FC_EXPECT(strcmp(fc_reset_reason_text(FC_RST_PANIC, b, sizeof(b)), "崩溃后重启") == 0);
    FC_EXPECT(strcmp(fc_reset_reason_text(FC_RST_INT_WDT, b, sizeof(b)), "看门狗") == 0);
    FC_EXPECT(strcmp(fc_reset_reason_text(FC_RST_TASK_WDT, b, sizeof(b)), "看门狗") == 0);
    FC_EXPECT(strcmp(fc_reset_reason_text(FC_RST_WDT, b, sizeof(b)), "看门狗") == 0);
    FC_EXPECT(strcmp(fc_reset_reason_text(FC_RST_USB, b, sizeof(b)), "烧录后复位") == 0);
    FC_EXPECT(strcmp(fc_reset_reason_text(FC_RST_JTAG, b, sizeof(b)), "烧录后复位") == 0);
    FC_EXPECT(strcmp(fc_reset_reason_text(FC_RST_DEEPSLEEP, b, sizeof(b)), "唤醒") == 0);
    FC_EXPECT(strcmp(fc_reset_reason_text(FC_RST_BROWNOUT, b, sizeof(b)), "其它（9）") == 0);
    FC_EXPECT(strcmp(fc_reset_reason_text(FC_RST_UNKNOWN, b, sizeof(b)), "其它（0）") == 0);
    char tiny[4];
    fc_reset_reason_text(FC_RST_POWERON, tiny, sizeof(tiny));  // room for one character, never half of one
    FC_EXPECT(strcmp(tiny, "上") == 0);
}

FC_TEST(cpu_load_and_build_text) {
    FC_EXPECT(fc_cpu_load_pct(0, 0) == 0);
    FC_EXPECT(fc_cpu_load_pct(1000, 1000) == 0);
    FC_EXPECT(fc_cpu_load_pct(2000, 1000) == 0);   // clock skew: never negative
    FC_EXPECT(fc_cpu_load_pct(0, 1000) == 100);
    FC_EXPECT(fc_cpu_load_pct(880, 1000) == 12);
    FC_EXPECT(fc_cpu_load_pct(995, 1000) == 1);    // rounds 0.5 up
    char b[32];
    FC_EXPECT(strcmp(fc_build_text("Dec 15 2026", "20:30:12", b, sizeof(b)), "Dec 15 2026 20:30") == 0);
    FC_EXPECT(strcmp(fc_build_text("Dec  5 2026", "08:01:59", b, sizeof(b)), "Dec 5 2026 08:01") == 0);
}

FC_TEST(healthy_needs_everything) {
    FcHealthInputs in = { true, true, true, true, true, true, 5, 5 };
    FC_EXPECT(fc_sys_healthy_eval(&in));
    FcHealthInputs t = in;
    t.guard_sealed = false;
    FC_EXPECT(!fc_sys_healthy_eval(&t));
    t = in;
    t.i2c_online = 4;
    FC_EXPECT(!fc_sys_healthy_eval(&t));
    t = in;
    t.i2c_total = 0;
    t.i2c_online = 0;
    FC_EXPECT(!fc_sys_healthy_eval(&t));
    t = in;
    t.imu_ok = false;
    FC_EXPECT(!fc_sys_healthy_eval(&t));
    FC_EXPECT(!fc_sys_healthy_eval(NULL));
}

FC_TEST(app_image_len) {
    FC_EXPECT(fc_app_image_len(24, false) == 32);    // 24 + checksum -> 25 -> 32
    FC_EXPECT(fc_app_image_len(31, false) == 32);    // checksum is byte 31
    FC_EXPECT(fc_app_image_len(32, false) == 48);
    FC_EXPECT(fc_app_image_len(32, true) == 80);
}

FC_TEST(card_speed_math) {
    FC_EXPECT(fc_fat_bits(1) == 12 && fc_fat_bits(2) == 16 && fc_fat_bits(3) == 32);
    FC_EXPECT(fc_fat_bits(4) == 0 && fc_fat_bits(0) == 0);
    // 1 MiB in 1 s = 1024 KiB/s; in 0.25 s = 4096 KiB/s.
    FC_EXPECT(fc_speed_kib_s(1048576u, 1000000u) == 1024u);
    FC_EXPECT(fc_speed_kib_s(1048576u, 250000u) == 4096u);
    FC_EXPECT(fc_speed_kib_s(1048576u, 0) == 0);
    FC_EXPECT(fc_speed_kib_s(1048576u, 312500u) == 3276u);   // 3.2 MB/s
    FC_EXPECT(fc_speed_kib_s(1ull << 40, 1) == UINT32_MAX);   // saturates
    uint8_t buf[1024];
    fc_speed_fill(buf, sizeof(buf), 4096);
    FC_EXPECT(fc_speed_check(buf, sizeof(buf), 4096));
    FC_EXPECT(!fc_speed_check(buf, sizeof(buf), 4096 + 512));   // a sector off is caught
    buf[700] ^= 1;
    FC_EXPECT(!fc_speed_check(buf, sizeof(buf), 4096));
    // Two sectors differ even at the same in-sector offset.
    FC_EXPECT(fc_speed_pattern(0) != fc_speed_pattern(512) || fc_speed_pattern(1) != fc_speed_pattern(513));
}

static FcNetRawAp ap(const char* name, int rssi, bool secured) {
    FcNetRawAp a;
    memset(&a, 0, sizeof(a));
    snprintf((char*)a.ssid, sizeof(a.ssid), "%s", name);
    a.rssi = (int8_t)rssi;
    a.secured = secured;
    return a;
}

FC_TEST(scan_sort_and_merge) {
    const FcNetRawAp raw[] = {
        ap("Home", -70, true), ap("", -30, true), ap("Cafe", -50, false), ap("Home", -55, true),
        ap("Office", -80, true), ap("Cafe", -65, true), ap("Bee", -80, true),
    };
    FcNetAp out[FC_NET_SCAN_MAX];
    const int n = fc_net_merge_scan(raw, (int)(sizeof(raw) / sizeof(raw[0])), out, FC_NET_SCAN_MAX);
    FC_EXPECT(n == 4);
    FC_EXPECT(strcmp(out[0].ssid, "Cafe") == 0 && out[0].rssi == -50 && !out[0].secured);
    FC_EXPECT(strcmp(out[1].ssid, "Home") == 0 && out[1].rssi == -55 && out[1].secured);
    FC_EXPECT(strcmp(out[2].ssid, "Bee") == 0 && strcmp(out[3].ssid, "Office") == 0);  // tie: by name
    // Cut to max keeps the strongest.
    const int m = fc_net_merge_scan(raw, 7, out, 2);
    FC_EXPECT(m == 2 && strcmp(out[1].ssid, "Home") == 0);
    // Never more than FC_NET_SCAN_MAX, and a 32-byte name keeps all 32 bytes.
    FcNetRawAp many[40];
    for (int i = 0; i < 40; i++) {
        char nm[8];
        snprintf(nm, sizeof(nm), "n%02d", i);
        many[i] = ap(nm, -40 - i, true);
    }
    memset(many[0].ssid, 'x', 32);
    many[0].ssid[32] = '\0';
    FC_EXPECT(fc_net_merge_scan(many, 40, out, 100) == FC_NET_SCAN_MAX);
    FC_EXPECT(strlen(out[0].ssid) == 32 && out[FC_NET_SCAN_MAX - 1].rssi == -63);
    FC_EXPECT(fc_net_merge_scan(raw, 0, out, 5) == 0);
}

FC_TEST(signal_strength) {
    FC_EXPECT(fc_net_signal(-40) == FcNetSignalStrong);
    FC_EXPECT(fc_net_signal(-60) == FcNetSignalStrong);
    FC_EXPECT(fc_net_signal(-61) == FcNetSignalMedium);
    FC_EXPECT(fc_net_signal(-75) == FcNetSignalMedium);
    FC_EXPECT(fc_net_signal(-76) == FcNetSignalWeak);
    FC_EXPECT(fc_net_signal_bars(-50) == 4 && fc_net_signal_bars(-65) == 3);
    FC_EXPECT(fc_net_signal_bars(-70) == 2 && fc_net_signal_bars(-90) == 1);
}

FC_TEST(connect_failure_mapping) {
    FC_EXPECT(fc_net_connect_failure(FC_WIFI_REASON_NO_AP_FOUND, false) == FcNetResultNotFound);
    FC_EXPECT(fc_net_connect_failure(FC_WIFI_REASON_NO_AP_FOUND_W_COMPATIBLE_SECURITY, false) ==
               FcNetResultNotFound);
    FC_EXPECT(fc_net_connect_failure(FC_WIFI_REASON_AUTH_FAIL, false) == FcNetResultAuthFailed);
    FC_EXPECT(fc_net_connect_failure(FC_WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT, true) == FcNetResultAuthFailed);
    FC_EXPECT(fc_net_connect_failure(0, true) == FcNetResultNoIp);
    FC_EXPECT(fc_net_connect_failure(0, false) == FcNetResultError);
    FC_EXPECT(fc_net_connect_failure(FC_WIFI_REASON_CONNECTION_FAIL, false) == FcNetResultError);
}

FC_TEST(sync_schedule) {
    FcNetSched s;
    fc_net_sched_init(&s, 1000);
    FC_EXPECT(!fc_net_sched_due(&s, 30999, true, false));
    FC_EXPECT(fc_net_sched_due(&s, 31000, true, false));
    FC_EXPECT(!fc_net_sched_due(&s, 31000, false, false));   // no saved network
    FC_EXPECT(!fc_net_sched_due(&s, 31000, true, true));     // something runs
    fc_net_sched_done(&s, 40000, FcNetResultOk, true);
    FC_EXPECT(!fc_net_sched_due(&s, 40000 + 6u * 3600u * 1000u - 1, true, false));
    FC_EXPECT(fc_net_sched_due(&s, 40000 + 6u * 3600u * 1000u, true, false));
    fc_net_sched_done(&s, 50000, FcNetResultNtpTimeout, false);   // time not valid: 10 min
    FC_EXPECT(fc_net_sched_due(&s, 50000 + 600000u, true, false));
    FC_EXPECT(!fc_net_sched_due(&s, 50000 + 599999u, true, false));
    fc_net_sched_done(&s, 50000, FcNetResultNotFound, true);      // time valid: 6 h
    FC_EXPECT(!fc_net_sched_due(&s, 50000 + 600000u, true, false));
    fc_net_sched_done(&s, 50000, FcNetResultCancelled, true);     // lock: soon after waking
    FC_EXPECT(fc_net_sched_due(&s, 50000 + 60000u, true, false));
    // Uptime wrap.
    fc_net_sched_init(&s, 0xFFFFF000u);
    FC_EXPECT(!fc_net_sched_due(&s, 0xFFFFFFFFu, true, false));
    FC_EXPECT(fc_net_sched_due(&s, 0xFFFFF000u + 30000u, true, false));
}

FC_TEST(auto_sync_after_connect) {
    FcNetSched s;
    fc_net_sched_init(&s, 1000);
    // Connected at 5 s: due right away, not 30 s after boot.
    fc_net_sched_connected(&s, 5000);
    FC_EXPECT(fc_net_auto_sync_due(&s, 5000, true, true, false));
    FC_EXPECT(!fc_net_auto_sync_due(&s, 5000, false, true, false));   // ntp_auto off
    FC_EXPECT(!fc_net_auto_sync_due(&s, 5000, true, false, false));   // not connected
    FC_EXPECT(!fc_net_auto_sync_due(&s, 5000, true, true, true));     // connect / scan runs
    // Good sync: next one 6 h later while connected.
    fc_net_sched_done(&s, 6000, FcNetResultOk, true);
    FC_EXPECT(!fc_net_auto_sync_due(&s, 6000 + FC_NET_SYNC_PERIOD_MS - 1u, true, true, false));
    FC_EXPECT(fc_net_auto_sync_due(&s, 6000 + FC_NET_SYNC_PERIOD_MS, true, true, false));
    // Reconnect 1 h later (link drop / wake): due again at once.
    fc_net_sched_connected(&s, 6000 + 3600000u);
    FC_EXPECT(fc_net_auto_sync_due(&s, 6000 + 3600000u, true, true, false));
    // Failure without a valid clock: 10 min; with a valid clock: 6 h.
    fc_net_sched_done(&s, 10000, FcNetResultNtpTimeout, false);
    FC_EXPECT(!fc_net_auto_sync_due(&s, 10000 + FC_NET_SYNC_RETRY_MS - 1u, true, true, false));
    FC_EXPECT(fc_net_auto_sync_due(&s, 10000 + FC_NET_SYNC_RETRY_MS, true, true, false));
    fc_net_sched_done(&s, 10000, FcNetResultNtpTimeout, true);
    FC_EXPECT(!fc_net_auto_sync_due(&s, 10000 + FC_NET_SYNC_RETRY_MS, true, true, false));
    FC_EXPECT(fc_net_auto_sync_due(&s, 10000 + FC_NET_SYNC_PERIOD_MS, true, true, false));
    // Uptime wrap.
    fc_net_sched_connected(&s, 0xFFFFFFF0u);
    fc_net_sched_done(&s, 0xFFFFFFF0u, FcNetResultOk, true);
    FC_EXPECT(!fc_net_auto_sync_due(&s, 0x10u, true, true, false));
    FC_EXPECT(fc_net_auto_sync_due(&s, 0xFFFFFFF0u + FC_NET_SYNC_PERIOD_MS, true, true, false));
}

FC_TEST(auto_connect_gate) {
    FC_EXPECT(fc_net_auto_connect_ok(true, true, true, false, false));
    FC_EXPECT(!fc_net_auto_connect_ok(false, true, true, false, false));  // wifi_auto off
    FC_EXPECT(!fc_net_auto_connect_ok(true, false, true, false, false));  // NVS unavailable
    FC_EXPECT(!fc_net_auto_connect_ok(true, true, false, false, false));  // nothing saved
    FC_EXPECT(!fc_net_auto_connect_ok(true, true, true, true, false));    // already connected
    FC_EXPECT(!fc_net_auto_connect_ok(true, true, true, false, true));    // user disconnected
}

static bool order_is(const FcNetOrder* o, const char* want) {
    char text[FC_NET_SAVED_MAX + 2];
    fc_net_order_format(o, text, sizeof text);
    return strcmp(text, want) == 0;
}

FC_TEST(saved_order_text) {
    FcNetOrder o;
    fc_net_order_parse("-", &o);
    FC_EXPECT_EQ_INT(o.n, 0);
    FC_EXPECT(order_is(&o, "-"));
    fc_net_order_parse(NULL, &o);
    FC_EXPECT_EQ_INT(o.n, 0);
    fc_net_order_parse("203", &o);
    FC_EXPECT_EQ_INT(o.n, 3);
    FC_EXPECT_EQ_INT(o.slot[0], 2);
    FC_EXPECT(order_is(&o, "203"));
    fc_net_order_parse("2x279530144", &o);   // junk, repeat, out of range, more than 5
    FC_EXPECT(order_is(&o, "23014"));
}

FC_TEST(saved_order_touch_evict_remove) {
    FcNetOrder o;
    fc_net_order_parse("-", &o);
    FC_EXPECT_EQ_INT(fc_net_order_slot_for_new(&o), 0);
    fc_net_order_touch(&o, 0);
    FC_EXPECT_EQ_INT(fc_net_order_slot_for_new(&o), 1);
    fc_net_order_touch(&o, 1);
    fc_net_order_touch(&o, 2);
    FC_EXPECT(order_is(&o, "210"));
    fc_net_order_touch(&o, 0);               // reconnect to the oldest: now newest
    FC_EXPECT(order_is(&o, "021"));
    fc_net_order_touch(&o, 3);
    fc_net_order_touch(&o, 4);
    FC_EXPECT(order_is(&o, "43021"));
    FC_EXPECT_EQ_INT(fc_net_order_slot_for_new(&o), 1);   // full: least recently used
    fc_net_order_touch(&o, fc_net_order_slot_for_new(&o));
    FC_EXPECT(order_is(&o, "14302"));
    fc_net_order_remove(&o, 3);
    FC_EXPECT(order_is(&o, "1402"));
    FC_EXPECT_EQ_INT(fc_net_order_slot_for_new(&o), 3);   // the freed slot
    fc_net_order_remove(&o, 3);              // not there: no change
    FC_EXPECT(order_is(&o, "1402"));
    fc_net_order_touch(&o, 7);               // out of range: ignored
    FC_EXPECT(order_is(&o, "1402"));
}

FC_TEST(auto_pick_strongest_saved) {
    FcNetAp aps[5];
    memset(aps, 0, sizeof aps);
    const int8_t rssi[5] = { -40, -50, -60, -70, -80 };
    const bool saved[5] = { false, true, false, true, true };
    for (int i = 0; i < 5; i++) {
        aps[i].rssi = rssi[i];
        aps[i].saved = saved[i];
    }
    int pick[FC_NET_AUTO_NETS_PER_ROUND];
    FC_EXPECT_EQ_INT(fc_net_auto_pick(aps, 5, FC_NET_AUTO_NETS_PER_ROUND, pick), 2);
    FC_EXPECT_EQ_INT(pick[0], 1);
    FC_EXPECT_EQ_INT(pick[1], 3);
    FC_EXPECT_EQ_INT(fc_net_auto_saved_count(aps, 5), 3);
    FC_EXPECT_EQ_INT(fc_net_auto_pick(aps, 1, FC_NET_AUTO_NETS_PER_ROUND, pick), 0);
    FC_EXPECT_EQ_INT(fc_net_auto_saved_count(aps, 0), 0);
}

FC_TEST(auto_connect_cadence) {
    FcNetAuto a = { 0 };
    FC_EXPECT(!fc_net_auto_due(&a, 0));
    fc_net_auto_kick(&a, 1000, 2000);        // boot: after the boot delay
    FC_EXPECT(!fc_net_auto_due(&a, 2999));
    FC_EXPECT(fc_net_auto_due(&a, 3000));
    fc_net_auto_round_done(&a, 3000);
    FC_EXPECT(!fc_net_auto_due(&a, 3000 + FC_NET_AUTO_FAST_MS - 1u));
    FC_EXPECT(fc_net_auto_due(&a, 3000 + FC_NET_AUTO_FAST_MS));
    // Still in the first 10 min: 60 s.
    const uint32_t t9 = 1000 + 9u * 60u * 1000u;
    fc_net_auto_round_done(&a, t9);
    FC_EXPECT(fc_net_auto_due(&a, t9 + FC_NET_AUTO_FAST_MS));
    // After 10 min: 5 min.
    const uint32_t t10 = 1000 + FC_NET_AUTO_FAST_SPAN_MS;
    fc_net_auto_round_done(&a, t10);
    FC_EXPECT(!fc_net_auto_due(&a, t10 + FC_NET_AUTO_FAST_MS));
    FC_EXPECT(!fc_net_auto_due(&a, t10 + FC_NET_AUTO_SLOW_MS - 1u));
    FC_EXPECT(fc_net_auto_due(&a, t10 + FC_NET_AUTO_SLOW_MS));
    // Connected: stopped.
    fc_net_auto_stop(&a);
    FC_EXPECT(!fc_net_auto_due(&a, t10 + 10u * FC_NET_AUTO_SLOW_MS));
    // Link drop: a new series, at once, fast again.
    const uint32_t drop = t10 + 3600000u;
    fc_net_auto_kick(&a, drop, 0);
    FC_EXPECT(fc_net_auto_due(&a, drop));
    fc_net_auto_round_done(&a, drop);
    FC_EXPECT(fc_net_auto_due(&a, drop + FC_NET_AUTO_FAST_MS));
    // Uptime wrap.
    fc_net_auto_kick(&a, 0xFFFFFF00u, 0);
    fc_net_auto_round_done(&a, 0xFFFFFF00u);
    FC_EXPECT(!fc_net_auto_due(&a, 0x100u));
    FC_EXPECT(fc_net_auto_due(&a, 0xFFFFFF00u + FC_NET_AUTO_FAST_MS));
    fc_net_auto_round_done(&a, 0xFFFFFF00u + FC_NET_AUTO_FAST_SPAN_MS);   // across the wrap
    FC_EXPECT(!fc_net_auto_due(&a, 0xFFFFFF00u + FC_NET_AUTO_FAST_SPAN_MS + FC_NET_AUTO_FAST_MS));
}

FC_TEST(lock_timeout_options) {
    FC_EXPECT(fc_lock_timeout_valid(0u));
    FC_EXPECT(fc_lock_timeout_valid(30u));
    FC_EXPECT(fc_lock_timeout_valid(60u));
    FC_EXPECT(fc_lock_timeout_valid(180u));
    FC_EXPECT(fc_lock_timeout_valid(300u));
    FC_EXPECT(fc_lock_timeout_valid(600u));
    FC_EXPECT(!fc_lock_timeout_valid(1u));
    FC_EXPECT(!fc_lock_timeout_valid(15u));
    FC_EXPECT(!fc_lock_timeout_valid(120u));
    FC_EXPECT(!fc_lock_timeout_valid(999u));
}

static const FcTestCase k_cases[] = {
    FC_CASE(reset_reason_text),   FC_CASE(cpu_load_and_build_text), FC_CASE(healthy_needs_everything),
    FC_CASE(card_speed_math),     FC_CASE(app_image_len),          FC_CASE(scan_sort_and_merge),
    FC_CASE(signal_strength),     FC_CASE(connect_failure_mapping), FC_CASE(sync_schedule),
    FC_CASE(auto_sync_after_connect), FC_CASE(auto_connect_gate),
    FC_CASE(saved_order_text), FC_CASE(saved_order_touch_evict_remove), FC_CASE(auto_pick_strongest_saved),
    FC_CASE(auto_connect_cadence), FC_CASE(lock_timeout_options),
};

const FcTestSuite fc_svc_suite_m22 = FC_SUITE("m22", k_cases);
