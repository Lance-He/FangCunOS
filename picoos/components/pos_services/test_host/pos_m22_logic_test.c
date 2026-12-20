/*
 * Host tests for logic/pos_m22_logic.c (M2.2 spec §4.2, §4.3, §5.1).
 */
#include <stdio.h>
#include <string.h>

#include "pos_m22_logic.h"
#include "pos_test.h"

POS_TEST(reset_reason_text) {
    char b[32];
    POS_EXPECT(strcmp(pos_reset_reason_text(POS_RST_POWERON, b, sizeof(b)), "上电") == 0);
    POS_EXPECT(strcmp(pos_reset_reason_text(POS_RST_SW, b, sizeof(b)), "软件重启") == 0);
    POS_EXPECT(strcmp(pos_reset_reason_text(POS_RST_PANIC, b, sizeof(b)), "崩溃后重启") == 0);
    POS_EXPECT(strcmp(pos_reset_reason_text(POS_RST_INT_WDT, b, sizeof(b)), "看门狗") == 0);
    POS_EXPECT(strcmp(pos_reset_reason_text(POS_RST_TASK_WDT, b, sizeof(b)), "看门狗") == 0);
    POS_EXPECT(strcmp(pos_reset_reason_text(POS_RST_WDT, b, sizeof(b)), "看门狗") == 0);
    POS_EXPECT(strcmp(pos_reset_reason_text(POS_RST_USB, b, sizeof(b)), "烧录后复位") == 0);
    POS_EXPECT(strcmp(pos_reset_reason_text(POS_RST_JTAG, b, sizeof(b)), "烧录后复位") == 0);
    POS_EXPECT(strcmp(pos_reset_reason_text(POS_RST_DEEPSLEEP, b, sizeof(b)), "唤醒") == 0);
    POS_EXPECT(strcmp(pos_reset_reason_text(POS_RST_BROWNOUT, b, sizeof(b)), "其它（9）") == 0);
    POS_EXPECT(strcmp(pos_reset_reason_text(POS_RST_UNKNOWN, b, sizeof(b)), "其它（0）") == 0);
    char tiny[4];
    pos_reset_reason_text(POS_RST_POWERON, tiny, sizeof(tiny));  // room for one character, never half of one
    POS_EXPECT(strcmp(tiny, "上") == 0);
}

POS_TEST(cpu_load_and_build_text) {
    POS_EXPECT(pos_cpu_load_pct(0, 0) == 0);
    POS_EXPECT(pos_cpu_load_pct(1000, 1000) == 0);
    POS_EXPECT(pos_cpu_load_pct(2000, 1000) == 0);   // clock skew: never negative
    POS_EXPECT(pos_cpu_load_pct(0, 1000) == 100);
    POS_EXPECT(pos_cpu_load_pct(880, 1000) == 12);
    POS_EXPECT(pos_cpu_load_pct(995, 1000) == 1);    // rounds 0.5 up
    char b[32];
    POS_EXPECT(strcmp(pos_build_text("Dec 15 2026", "20:30:12", b, sizeof(b)), "Dec 15 2026 20:30") == 0);
    POS_EXPECT(strcmp(pos_build_text("Dec  5 2026", "08:01:59", b, sizeof(b)), "Dec 5 2026 08:01") == 0);
}

POS_TEST(healthy_needs_everything) {
    PosHealthInputs in = { true, true, true, true, true, true, 5, 5 };
    POS_EXPECT(pos_sys_healthy_eval(&in));
    PosHealthInputs t = in;
    t.guard_sealed = false;
    POS_EXPECT(!pos_sys_healthy_eval(&t));
    t = in;
    t.i2c_online = 4;
    POS_EXPECT(!pos_sys_healthy_eval(&t));
    t = in;
    t.i2c_total = 0;
    t.i2c_online = 0;
    POS_EXPECT(!pos_sys_healthy_eval(&t));
    t = in;
    t.imu_ok = false;
    POS_EXPECT(!pos_sys_healthy_eval(&t));
    POS_EXPECT(!pos_sys_healthy_eval(NULL));
}

POS_TEST(app_image_len) {
    POS_EXPECT(pos_app_image_len(24, false) == 32);    // 24 + checksum -> 25 -> 32
    POS_EXPECT(pos_app_image_len(31, false) == 32);    // checksum is byte 31
    POS_EXPECT(pos_app_image_len(32, false) == 48);
    POS_EXPECT(pos_app_image_len(32, true) == 80);
}

POS_TEST(card_speed_math) {
    POS_EXPECT(pos_fat_bits(1) == 12 && pos_fat_bits(2) == 16 && pos_fat_bits(3) == 32);
    POS_EXPECT(pos_fat_bits(4) == 0 && pos_fat_bits(0) == 0);
    // 1 MiB in 1 s = 1024 KiB/s; in 0.25 s = 4096 KiB/s.
    POS_EXPECT(pos_speed_kib_s(1048576u, 1000000u) == 1024u);
    POS_EXPECT(pos_speed_kib_s(1048576u, 250000u) == 4096u);
    POS_EXPECT(pos_speed_kib_s(1048576u, 0) == 0);
    POS_EXPECT(pos_speed_kib_s(1048576u, 312500u) == 3276u);   // 3.2 MB/s
    POS_EXPECT(pos_speed_kib_s(1ull << 40, 1) == UINT32_MAX);   // saturates
    uint8_t buf[1024];
    pos_speed_fill(buf, sizeof(buf), 4096);
    POS_EXPECT(pos_speed_check(buf, sizeof(buf), 4096));
    POS_EXPECT(!pos_speed_check(buf, sizeof(buf), 4096 + 512));   // a sector off is caught
    buf[700] ^= 1;
    POS_EXPECT(!pos_speed_check(buf, sizeof(buf), 4096));
    // Two sectors differ even at the same in-sector offset.
    POS_EXPECT(pos_speed_pattern(0) != pos_speed_pattern(512) || pos_speed_pattern(1) != pos_speed_pattern(513));
}

static PosNetRawAp ap(const char* name, int rssi, bool secured) {
    PosNetRawAp a;
    memset(&a, 0, sizeof(a));
    snprintf((char*)a.ssid, sizeof(a.ssid), "%s", name);
    a.rssi = (int8_t)rssi;
    a.secured = secured;
    return a;
}

POS_TEST(scan_sort_and_merge) {
    const PosNetRawAp raw[] = {
        ap("Home", -70, true), ap("", -30, true), ap("Cafe", -50, false), ap("Home", -55, true),
        ap("Office", -80, true), ap("Cafe", -65, true), ap("Bee", -80, true),
    };
    PosNetAp out[POS_NET_SCAN_MAX];
    const int n = pos_net_merge_scan(raw, (int)(sizeof(raw) / sizeof(raw[0])), out, POS_NET_SCAN_MAX);
    POS_EXPECT(n == 4);
    POS_EXPECT(strcmp(out[0].ssid, "Cafe") == 0 && out[0].rssi == -50 && !out[0].secured);
    POS_EXPECT(strcmp(out[1].ssid, "Home") == 0 && out[1].rssi == -55 && out[1].secured);
    POS_EXPECT(strcmp(out[2].ssid, "Bee") == 0 && strcmp(out[3].ssid, "Office") == 0);  // tie: by name
    // Cut to max keeps the strongest.
    const int m = pos_net_merge_scan(raw, 7, out, 2);
    POS_EXPECT(m == 2 && strcmp(out[1].ssid, "Home") == 0);
    // Never more than POS_NET_SCAN_MAX, and a 32-byte name keeps all 32 bytes.
    PosNetRawAp many[40];
    for (int i = 0; i < 40; i++) {
        char nm[8];
        snprintf(nm, sizeof(nm), "n%02d", i);
        many[i] = ap(nm, -40 - i, true);
    }
    memset(many[0].ssid, 'x', 32);
    many[0].ssid[32] = '\0';
    POS_EXPECT(pos_net_merge_scan(many, 40, out, 100) == POS_NET_SCAN_MAX);
    POS_EXPECT(strlen(out[0].ssid) == 32 && out[POS_NET_SCAN_MAX - 1].rssi == -63);
    POS_EXPECT(pos_net_merge_scan(raw, 0, out, 5) == 0);
}

POS_TEST(signal_strength) {
    POS_EXPECT(pos_net_signal(-40) == PosNetSignalStrong);
    POS_EXPECT(pos_net_signal(-60) == PosNetSignalStrong);
    POS_EXPECT(pos_net_signal(-61) == PosNetSignalMedium);
    POS_EXPECT(pos_net_signal(-75) == PosNetSignalMedium);
    POS_EXPECT(pos_net_signal(-76) == PosNetSignalWeak);
    POS_EXPECT(pos_net_signal_bars(-50) == 4 && pos_net_signal_bars(-65) == 3);
    POS_EXPECT(pos_net_signal_bars(-70) == 2 && pos_net_signal_bars(-90) == 1);
}

POS_TEST(connect_failure_mapping) {
    POS_EXPECT(pos_net_connect_failure(POS_WIFI_REASON_NO_AP_FOUND, false) == PosNetResultNotFound);
    POS_EXPECT(pos_net_connect_failure(POS_WIFI_REASON_NO_AP_FOUND_W_COMPATIBLE_SECURITY, false) ==
               PosNetResultNotFound);
    POS_EXPECT(pos_net_connect_failure(POS_WIFI_REASON_AUTH_FAIL, false) == PosNetResultAuthFailed);
    POS_EXPECT(pos_net_connect_failure(POS_WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT, true) == PosNetResultAuthFailed);
    POS_EXPECT(pos_net_connect_failure(0, true) == PosNetResultNoIp);
    POS_EXPECT(pos_net_connect_failure(0, false) == PosNetResultError);
    POS_EXPECT(pos_net_connect_failure(POS_WIFI_REASON_CONNECTION_FAIL, false) == PosNetResultError);
}

POS_TEST(sync_schedule) {
    PosNetSched s;
    pos_net_sched_init(&s, 1000);
    POS_EXPECT(!pos_net_sched_due(&s, 30999, true, false));
    POS_EXPECT(pos_net_sched_due(&s, 31000, true, false));
    POS_EXPECT(!pos_net_sched_due(&s, 31000, false, false));   // no saved network
    POS_EXPECT(!pos_net_sched_due(&s, 31000, true, true));     // something runs
    pos_net_sched_done(&s, 40000, PosNetResultOk, true);
    POS_EXPECT(!pos_net_sched_due(&s, 40000 + 6u * 3600u * 1000u - 1, true, false));
    POS_EXPECT(pos_net_sched_due(&s, 40000 + 6u * 3600u * 1000u, true, false));
    pos_net_sched_done(&s, 50000, PosNetResultNtpTimeout, false);   // time not valid: 10 min
    POS_EXPECT(pos_net_sched_due(&s, 50000 + 600000u, true, false));
    POS_EXPECT(!pos_net_sched_due(&s, 50000 + 599999u, true, false));
    pos_net_sched_done(&s, 50000, PosNetResultNotFound, true);      // time valid: 6 h
    POS_EXPECT(!pos_net_sched_due(&s, 50000 + 600000u, true, false));
    pos_net_sched_done(&s, 50000, PosNetResultCancelled, true);     // lock: soon after waking
    POS_EXPECT(pos_net_sched_due(&s, 50000 + 60000u, true, false));
    // Uptime wrap.
    pos_net_sched_init(&s, 0xFFFFF000u);
    POS_EXPECT(!pos_net_sched_due(&s, 0xFFFFFFFFu, true, false));
    POS_EXPECT(pos_net_sched_due(&s, 0xFFFFF000u + 30000u, true, false));
}

POS_TEST(auto_sync_after_connect) {
    PosNetSched s;
    pos_net_sched_init(&s, 1000);
    // Connected at 5 s: due right away, not 30 s after boot.
    pos_net_sched_connected(&s, 5000);
    POS_EXPECT(pos_net_auto_sync_due(&s, 5000, true, true, false));
    POS_EXPECT(!pos_net_auto_sync_due(&s, 5000, false, true, false));   // ntp_auto off
    POS_EXPECT(!pos_net_auto_sync_due(&s, 5000, true, false, false));   // not connected
    POS_EXPECT(!pos_net_auto_sync_due(&s, 5000, true, true, true));     // connect / scan runs
    // Good sync: next one 6 h later while connected.
    pos_net_sched_done(&s, 6000, PosNetResultOk, true);
    POS_EXPECT(!pos_net_auto_sync_due(&s, 6000 + POS_NET_SYNC_PERIOD_MS - 1u, true, true, false));
    POS_EXPECT(pos_net_auto_sync_due(&s, 6000 + POS_NET_SYNC_PERIOD_MS, true, true, false));
    // Reconnect 1 h later (link drop / wake): due again at once.
    pos_net_sched_connected(&s, 6000 + 3600000u);
    POS_EXPECT(pos_net_auto_sync_due(&s, 6000 + 3600000u, true, true, false));
    // Failure without a valid clock: 10 min; with a valid clock: 6 h.
    pos_net_sched_done(&s, 10000, PosNetResultNtpTimeout, false);
    POS_EXPECT(!pos_net_auto_sync_due(&s, 10000 + POS_NET_SYNC_RETRY_MS - 1u, true, true, false));
    POS_EXPECT(pos_net_auto_sync_due(&s, 10000 + POS_NET_SYNC_RETRY_MS, true, true, false));
    pos_net_sched_done(&s, 10000, PosNetResultNtpTimeout, true);
    POS_EXPECT(!pos_net_auto_sync_due(&s, 10000 + POS_NET_SYNC_RETRY_MS, true, true, false));
    POS_EXPECT(pos_net_auto_sync_due(&s, 10000 + POS_NET_SYNC_PERIOD_MS, true, true, false));
    // Uptime wrap.
    pos_net_sched_connected(&s, 0xFFFFFFF0u);
    pos_net_sched_done(&s, 0xFFFFFFF0u, PosNetResultOk, true);
    POS_EXPECT(!pos_net_auto_sync_due(&s, 0x10u, true, true, false));
    POS_EXPECT(pos_net_auto_sync_due(&s, 0xFFFFFFF0u + POS_NET_SYNC_PERIOD_MS, true, true, false));
}

POS_TEST(auto_connect_gate) {
    POS_EXPECT(pos_net_auto_connect_ok(true, true, true, false, false));
    POS_EXPECT(!pos_net_auto_connect_ok(false, true, true, false, false));  // wifi_auto off
    POS_EXPECT(!pos_net_auto_connect_ok(true, false, true, false, false));  // NVS unavailable
    POS_EXPECT(!pos_net_auto_connect_ok(true, true, false, false, false));  // nothing saved
    POS_EXPECT(!pos_net_auto_connect_ok(true, true, true, true, false));    // already connected
    POS_EXPECT(!pos_net_auto_connect_ok(true, true, true, false, true));    // user disconnected
}

static bool order_is(const PosNetOrder* o, const char* want) {
    char text[POS_NET_SAVED_MAX + 2];
    pos_net_order_format(o, text, sizeof text);
    return strcmp(text, want) == 0;
}

POS_TEST(saved_order_text) {
    PosNetOrder o;
    pos_net_order_parse("-", &o);
    POS_EXPECT_EQ_INT(o.n, 0);
    POS_EXPECT(order_is(&o, "-"));
    pos_net_order_parse(NULL, &o);
    POS_EXPECT_EQ_INT(o.n, 0);
    pos_net_order_parse("203", &o);
    POS_EXPECT_EQ_INT(o.n, 3);
    POS_EXPECT_EQ_INT(o.slot[0], 2);
    POS_EXPECT(order_is(&o, "203"));
    pos_net_order_parse("2x279530144", &o);   // junk, repeat, out of range, more than 5
    POS_EXPECT(order_is(&o, "23014"));
}

POS_TEST(saved_order_touch_evict_remove) {
    PosNetOrder o;
    pos_net_order_parse("-", &o);
    POS_EXPECT_EQ_INT(pos_net_order_slot_for_new(&o), 0);
    pos_net_order_touch(&o, 0);
    POS_EXPECT_EQ_INT(pos_net_order_slot_for_new(&o), 1);
    pos_net_order_touch(&o, 1);
    pos_net_order_touch(&o, 2);
    POS_EXPECT(order_is(&o, "210"));
    pos_net_order_touch(&o, 0);               // reconnect to the oldest: now newest
    POS_EXPECT(order_is(&o, "021"));
    pos_net_order_touch(&o, 3);
    pos_net_order_touch(&o, 4);
    POS_EXPECT(order_is(&o, "43021"));
    POS_EXPECT_EQ_INT(pos_net_order_slot_for_new(&o), 1);   // full: least recently used
    pos_net_order_touch(&o, pos_net_order_slot_for_new(&o));
    POS_EXPECT(order_is(&o, "14302"));
    pos_net_order_remove(&o, 3);
    POS_EXPECT(order_is(&o, "1402"));
    POS_EXPECT_EQ_INT(pos_net_order_slot_for_new(&o), 3);   // the freed slot
    pos_net_order_remove(&o, 3);              // not there: no change
    POS_EXPECT(order_is(&o, "1402"));
    pos_net_order_touch(&o, 7);               // out of range: ignored
    POS_EXPECT(order_is(&o, "1402"));
}

POS_TEST(auto_pick_strongest_saved) {
    PosNetAp aps[5];
    memset(aps, 0, sizeof aps);
    const int8_t rssi[5] = { -40, -50, -60, -70, -80 };
    const bool saved[5] = { false, true, false, true, true };
    for (int i = 0; i < 5; i++) {
        aps[i].rssi = rssi[i];
        aps[i].saved = saved[i];
    }
    int pick[POS_NET_AUTO_NETS_PER_ROUND];
    POS_EXPECT_EQ_INT(pos_net_auto_pick(aps, 5, POS_NET_AUTO_NETS_PER_ROUND, pick), 2);
    POS_EXPECT_EQ_INT(pick[0], 1);
    POS_EXPECT_EQ_INT(pick[1], 3);
    POS_EXPECT_EQ_INT(pos_net_auto_saved_count(aps, 5), 3);
    POS_EXPECT_EQ_INT(pos_net_auto_pick(aps, 1, POS_NET_AUTO_NETS_PER_ROUND, pick), 0);
    POS_EXPECT_EQ_INT(pos_net_auto_saved_count(aps, 0), 0);
}

POS_TEST(auto_connect_cadence) {
    PosNetAuto a = { 0 };
    POS_EXPECT(!pos_net_auto_due(&a, 0));
    pos_net_auto_kick(&a, 1000, 2000);        // boot: after the boot delay
    POS_EXPECT(!pos_net_auto_due(&a, 2999));
    POS_EXPECT(pos_net_auto_due(&a, 3000));
    pos_net_auto_round_done(&a, 3000);
    POS_EXPECT(!pos_net_auto_due(&a, 3000 + POS_NET_AUTO_FAST_MS - 1u));
    POS_EXPECT(pos_net_auto_due(&a, 3000 + POS_NET_AUTO_FAST_MS));
    // Still in the first 10 min: 60 s.
    const uint32_t t9 = 1000 + 9u * 60u * 1000u;
    pos_net_auto_round_done(&a, t9);
    POS_EXPECT(pos_net_auto_due(&a, t9 + POS_NET_AUTO_FAST_MS));
    // After 10 min: 5 min.
    const uint32_t t10 = 1000 + POS_NET_AUTO_FAST_SPAN_MS;
    pos_net_auto_round_done(&a, t10);
    POS_EXPECT(!pos_net_auto_due(&a, t10 + POS_NET_AUTO_FAST_MS));
    POS_EXPECT(!pos_net_auto_due(&a, t10 + POS_NET_AUTO_SLOW_MS - 1u));
    POS_EXPECT(pos_net_auto_due(&a, t10 + POS_NET_AUTO_SLOW_MS));
    // Connected: stopped.
    pos_net_auto_stop(&a);
    POS_EXPECT(!pos_net_auto_due(&a, t10 + 10u * POS_NET_AUTO_SLOW_MS));
    // Link drop: a new series, at once, fast again.
    const uint32_t drop = t10 + 3600000u;
    pos_net_auto_kick(&a, drop, 0);
    POS_EXPECT(pos_net_auto_due(&a, drop));
    pos_net_auto_round_done(&a, drop);
    POS_EXPECT(pos_net_auto_due(&a, drop + POS_NET_AUTO_FAST_MS));
    // Uptime wrap.
    pos_net_auto_kick(&a, 0xFFFFFF00u, 0);
    pos_net_auto_round_done(&a, 0xFFFFFF00u);
    POS_EXPECT(!pos_net_auto_due(&a, 0x100u));
    POS_EXPECT(pos_net_auto_due(&a, 0xFFFFFF00u + POS_NET_AUTO_FAST_MS));
    pos_net_auto_round_done(&a, 0xFFFFFF00u + POS_NET_AUTO_FAST_SPAN_MS);   // across the wrap
    POS_EXPECT(!pos_net_auto_due(&a, 0xFFFFFF00u + POS_NET_AUTO_FAST_SPAN_MS + POS_NET_AUTO_FAST_MS));
}

POS_TEST(lock_timeout_options) {
    POS_EXPECT(pos_lock_timeout_valid(0u));
    POS_EXPECT(pos_lock_timeout_valid(30u));
    POS_EXPECT(pos_lock_timeout_valid(60u));
    POS_EXPECT(pos_lock_timeout_valid(180u));
    POS_EXPECT(pos_lock_timeout_valid(300u));
    POS_EXPECT(pos_lock_timeout_valid(600u));
    POS_EXPECT(!pos_lock_timeout_valid(1u));
    POS_EXPECT(!pos_lock_timeout_valid(15u));
    POS_EXPECT(!pos_lock_timeout_valid(120u));
    POS_EXPECT(!pos_lock_timeout_valid(999u));
}

static const PosTestCase k_cases[] = {
    POS_CASE(reset_reason_text),   POS_CASE(cpu_load_and_build_text), POS_CASE(healthy_needs_everything),
    POS_CASE(card_speed_math),     POS_CASE(app_image_len),          POS_CASE(scan_sort_and_merge),
    POS_CASE(signal_strength),     POS_CASE(connect_failure_mapping), POS_CASE(sync_schedule),
    POS_CASE(auto_sync_after_connect), POS_CASE(auto_connect_gate),
    POS_CASE(saved_order_text), POS_CASE(saved_order_touch_evict_remove), POS_CASE(auto_pick_strongest_saved),
    POS_CASE(auto_connect_cadence), POS_CASE(lock_timeout_options),
};

const PosTestSuite pos_svc_suite_m22 = POS_SUITE("m22", k_cases);
