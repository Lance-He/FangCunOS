/*
 * Host tests for logic/fc_link_logic.c (M4 FCLink system side).
 */
#include <stdio.h>
#include <string.h>

#include "fc_link_logic.h"
#include "fc_test.h"

static bool str_is(const char* a, const char* b) { return strcmp(a, b) == 0; }

static FcLogLine parse(const char* raw) {
    static char buf[1024];
    snprintf(buf, sizeof buf, "%s", raw);
    FcLogLine l;
    memset(&l, 0x55, sizeof l);
    fc_logline_parse(buf, &l);
    return l;
}

/* ---- log lines ---- */

FC_TEST(log_plain_line) {
    const FcLogLine l = parse("I (51234) fc_net: connected ok try=1\n");
    FC_EXPECT(l.level == 'I');
    FC_EXPECT(str_is(l.tag, "fc_net"));
    FC_EXPECT(str_is(l.text, "connected ok try=1"));
}

FC_TEST(log_colour_codes_are_removed) {
    const FcLogLine l = parse("\033[0;31mE (12) fangcunos: M2: gui update: ESP_FAIL\033[0m\r\n");
    FC_EXPECT(l.level == 'E');
    FC_EXPECT(str_is(l.tag, "fangcunos"));
    FC_EXPECT(str_is(l.text, "M2: gui update: ESP_FAIL"));
    const FcLogLine w = parse("\033[0;33mW (7) wifi:\033[0m\n");
    FC_EXPECT(w.level == 'W');
    FC_EXPECT(str_is(w.tag, "wifi"));
    FC_EXPECT(str_is(w.text, ""));
}

FC_TEST(log_time_of_day_stamp_and_colon_in_text) {
    const FcLogLine l = parse("D (12:34:56.789) http: GET /a: 200\n");
    FC_EXPECT(l.level == 'D');
    FC_EXPECT(str_is(l.tag, "http"));
    FC_EXPECT(str_is(l.text, "GET /a: 200"));
}

FC_TEST(log_without_prefix) {
    const FcLogLine l = parse("ets Jun  8 2016 00:22:57\n");
    FC_EXPECT(l.level == '?');
    FC_EXPECT(str_is(l.tag, ""));
    FC_EXPECT(str_is(l.text, "ets Jun  8 2016 00:22:57"));
    const FcLogLine x = parse("X (1) tag: text");
    FC_EXPECT(x.level == '?');
    FC_EXPECT(str_is(x.text, "X (1) tag: text"));
    const FcLogLine e = parse("");
    FC_EXPECT(e.level == '?' && e.text[0] == '\0' && e.tag[0] == '\0');
}

FC_TEST(log_controls_tabs_and_long_tags) {
    const FcLogLine l = parse("I (1) a_very_long_tag_name_that_is_cut: a\tb\x01" "c\n");
    FC_EXPECT(strlen(l.tag) == sizeof(l.tag) - 1);
    FC_EXPECT(strncmp(l.tag, "a_very_long_tag_name_th", sizeof(l.tag) - 1) == 0);
    FC_EXPECT(str_is(l.text, "a bc"));
}

FC_TEST(log_long_text_is_cut_on_utf8_boundary) {
    char raw[400];
    int n = snprintf(raw, sizeof raw, "I (1) t: ");
    while (n + 3 < (int)sizeof(raw) - 1) {
        memcpy(raw + n, "\xe4\xb8\xad", 3);  // 中
        n += 3;
    }
    raw[n] = '\0';
    const FcLogLine l = parse(raw);
    const size_t len = strlen(l.text);
    FC_EXPECT(len > 0 && len < FC_LOGRING_LINE_MAX);
    FC_EXPECT(len % 3 == 0);
}

/* ---- log ring ---- */

static FcLogLine line(const char* text) {
    FcLogLine l;
    memset(&l, 0, sizeof l);
    l.level = 'I';
    snprintf(l.text, sizeof l.text, "%s", text);
    return l;
}

FC_TEST(ring_sequence_and_read_after) {
    FcLogLine store[4];
    FcLogRing r;
    fc_logring_reset(&r, store, 4);
    FC_EXPECT_EQ_INT(fc_logring_newest(&r), 0);
    FcLogLine out[8];
    uint32_t dropped = 99;
    FC_EXPECT_EQ_INT(fc_logring_copy(&r, 0, out, 8, &dropped), 0);
    FC_EXPECT_EQ_INT(dropped, 0);
    FC_EXPECT_EQ_INT(fc_logring_push(&r, &(FcLogLine){ 0 }), 1);
    const FcLogLine a = line("a"), b = line("b");
    FC_EXPECT_EQ_INT(fc_logring_push(&r, &a), 2);
    FC_EXPECT_EQ_INT(fc_logring_push(&r, &b), 3);
    FC_EXPECT_EQ_INT(fc_logring_newest(&r), 3);
    FC_EXPECT_EQ_INT(fc_logring_copy(&r, 1, out, 8, &dropped), 2);
    FC_EXPECT_EQ_INT(out[0].seq, 2);
    FC_EXPECT(str_is(out[1].text, "b"));
    FC_EXPECT_EQ_INT(dropped, 0);
    FC_EXPECT_EQ_INT(fc_logring_copy(&r, 3, out, 8, NULL), 0);
    FC_EXPECT_EQ_INT(fc_logring_copy(&r, 0, out, 2, NULL), 2);   // max respected, oldest first
    FC_EXPECT_EQ_INT(out[0].seq, 1);
}

FC_TEST(ring_overwrites_and_counts_dropped) {
    FcLogLine store[4];
    FcLogRing r;
    fc_logring_reset(&r, store, 4);
    for (int i = 0; i < 10; i++) {
        char t[8];
        snprintf(t, sizeof t, "%d", i + 1);
        const FcLogLine l = line(t);
        fc_logring_push(&r, &l);
    }
    FcLogLine out[8];
    uint32_t dropped = 0;
    const int n = fc_logring_copy(&r, 2, out, 8, &dropped);
    FC_EXPECT_EQ_INT(n, 4);
    FC_EXPECT_EQ_INT(dropped, 4);   // 3..6 gone
    FC_EXPECT_EQ_INT(out[0].seq, 7);
    FC_EXPECT(str_is(out[0].text, "7"));
    FC_EXPECT_EQ_INT(out[3].seq, 10);
    FC_EXPECT_EQ_INT(fc_logring_copy(&r, 8, out, 8, &dropped), 2);
    FC_EXPECT_EQ_INT(dropped, 0);
    FC_EXPECT_EQ_INT(fc_logring_copy(&r, 50, out, 8, &dropped), 0);   // after newer than newest
}

FC_TEST(ring_without_storage_is_inert) {
    FcLogRing r;
    fc_logring_reset(&r, NULL, 4);
    const FcLogLine l = line("x");
    FC_EXPECT_EQ_INT(fc_logring_push(&r, &l), 0);
    FcLogLine out[1];
    FC_EXPECT_EQ_INT(fc_logring_copy(&r, 0, out, 1, NULL), 0);
}

/* ---- prompts ---- */

static FcLinkPrompt pair_prompt(uint32_t id) {
    FcLinkPrompt p;
    memset(&p, 0, sizeof p);
    p.kind = FcLinkPromptPair;
    p.id = id;
    snprintf(p.host, sizeof p.host, "DESKTOP-1");
    snprintf(p.code, sizeof p.code, "123456");
    return p;
}

FC_TEST(prompt_show_rules) {
    FcPromptState s;
    fc_prompt_init(&s);
    FcLinkPrompt p = pair_prompt(7);
    FC_EXPECT_EQ_INT(fc_prompt_show(&s, NULL, true, 0), ESP_ERR_INVALID_ARG);
    p.id = 0;
    FC_EXPECT_EQ_INT(fc_prompt_show(&s, &p, true, 0), ESP_ERR_INVALID_ARG);
    p.id = 7;
    p.kind = FcLinkPromptNone;
    FC_EXPECT_EQ_INT(fc_prompt_show(&s, &p, true, 0), ESP_ERR_INVALID_ARG);
    p.kind = FcLinkPromptPair;
    FC_EXPECT_EQ_INT(fc_prompt_show(&s, &p, false, 0), ESP_ERR_INVALID_STATE);   // app / lock
    FC_EXPECT(!fc_prompt_current(&s, NULL));
    FC_EXPECT_EQ_INT(fc_prompt_show(&s, &p, true, 0), ESP_OK);
    const FcLinkPrompt q = pair_prompt(8);
    FC_EXPECT_EQ_INT(fc_prompt_show(&s, &q, true, 0), ESP_ERR_INVALID_STATE);    // one at a time
    FcLinkPrompt cur;
    FC_EXPECT(fc_prompt_current(&s, &cur));
    FC_EXPECT_EQ_INT(cur.id, 7);
    FC_EXPECT(str_is(cur.code, "123456"));
    FC_EXPECT_EQ_INT(fc_prompt_answer(&s, 7), FcLinkAnswerPending);
    FC_EXPECT_EQ_INT(fc_prompt_answer(&s, 8), FcLinkAnswerGone);
}

FC_TEST(prompt_strings_are_sanitised) {
    FcPromptState s;
    fc_prompt_init(&s);
    FcLinkPrompt p = pair_prompt(1);
    memset(p.host, 'A', sizeof p.host);   // not terminated
    p.host[3] = '\n';
    FC_EXPECT_EQ_INT(fc_prompt_show(&s, &p, true, 0), ESP_OK);
    FcLinkPrompt cur;
    fc_prompt_current(&s, &cur);
    FC_EXPECT(strlen(cur.host) == sizeof(cur.host) - 1);
    FC_EXPECT(cur.host[3] == ' ');
}

FC_TEST(prompt_answers_and_history) {
    FcPromptState s;
    fc_prompt_init(&s);
    FcLinkPrompt ota;
    memset(&ota, 0, sizeof ota);
    ota.kind = FcLinkPromptOta;
    ota.id = 21;
    snprintf(ota.version, sizeof ota.version, "0.4.0");
    FC_EXPECT_EQ_INT(fc_prompt_show(&s, &ota, true, 0), ESP_OK);
    FC_EXPECT(!fc_prompt_close(&s, 22, FcLinkAnswerAccept));     // not the one shown
    FC_EXPECT(fc_prompt_close(&s, 21, FcLinkAnswerAccept));
    FC_EXPECT_EQ_INT(fc_prompt_answer(&s, 21), FcLinkAnswerAccept);
    FC_EXPECT(!fc_prompt_close(&s, 21, FcLinkAnswerCancel));     // closed already: kept
    FC_EXPECT_EQ_INT(fc_prompt_answer(&s, 21), FcLinkAnswerAccept);

    const FcLinkPrompt p = pair_prompt(22);
    FC_EXPECT_EQ_INT(fc_prompt_show(&s, &p, true, 0), ESP_OK);
    FC_EXPECT(fc_prompt_close(&s, 22, FcLinkAnswerAccept));      // never Accept for pairing
    FC_EXPECT_EQ_INT(fc_prompt_answer(&s, 22), FcLinkAnswerCancel);

    const FcLinkPrompt p2 = pair_prompt(23);
    FC_EXPECT_EQ_INT(fc_prompt_show(&s, &p2, true, 0), ESP_OK);
    FC_EXPECT(fc_prompt_close(&s, 23, FcLinkAnswerPending));
    FC_EXPECT_EQ_INT(fc_prompt_answer(&s, 23), FcLinkAnswerGone);

    // Only the last FC_PROMPT_HISTORY answers are kept.
    for (uint32_t id = 100; id < 100 + FC_PROMPT_HISTORY; id++) {
        const FcLinkPrompt x = pair_prompt(id);
        fc_prompt_show(&s, &x, true, 0);
        fc_prompt_close(&s, id, FcLinkAnswerCancel);
    }
    FC_EXPECT_EQ_INT(fc_prompt_answer(&s, 21), FcLinkAnswerGone);
    FC_EXPECT_EQ_INT(fc_prompt_answer(&s, 100), FcLinkAnswerCancel);
    FC_EXPECT_EQ_INT(fc_prompt_answer(&s, 0), FcLinkAnswerGone);
}

FC_TEST(prompt_system_close_and_expiry) {
    FcPromptState s;
    fc_prompt_init(&s);
    FC_EXPECT(!fc_prompt_close_any(&s));
    const FcLinkPrompt p = pair_prompt(5);
    fc_prompt_show(&s, &p, true, 1000);
    FC_EXPECT(fc_prompt_close_any(&s));
    FC_EXPECT_EQ_INT(fc_prompt_answer(&s, 5), FcLinkAnswerGone);
    const FcLinkPrompt q = pair_prompt(6);
    fc_prompt_show(&s, &q, true, 0xFFFFFF00u);   // across the millisecond wrap
    FC_EXPECT(!fc_prompt_expire(&s, 0xFFFFFF00u + 999u, 1000));
    FC_EXPECT(fc_prompt_expire(&s, 0xFFFFFF00u + 1000u, 1000));
    FC_EXPECT_EQ_INT(fc_prompt_answer(&s, 6), FcLinkAnswerGone);
    FC_EXPECT(!fc_prompt_expire(&s, 0, 1000));
}

/* ---- remote input ---- */

FC_TEST(inject_keys_and_taps) {
    FcInjectQueue q;
    fc_inject_init(&q);
    FcInputOut o;
    FC_EXPECT(!fc_inject_pop(&q, &o));
    FC_EXPECT_EQ_INT(fc_inject_key(&q, 0, false), ESP_ERR_INVALID_ARG);
    FC_EXPECT_EQ_INT(fc_inject_key(&q, 4, false), ESP_ERR_INVALID_ARG);
    FC_EXPECT_EQ_INT(fc_inject_key(&q, FcLinkKeyLeft, false), ESP_OK);
    FC_EXPECT_EQ_INT(fc_inject_key(&q, FcLinkKeyRight, true), ESP_OK);
    FC_EXPECT_EQ_INT(fc_inject_tap(&q, -1, 0), ESP_ERR_INVALID_ARG);
    FC_EXPECT_EQ_INT(fc_inject_tap(&q, FC_LINK_SCREEN_W, 0), ESP_ERR_INVALID_ARG);
    FC_EXPECT_EQ_INT(fc_inject_tap(&q, 0, FC_LINK_SCREEN_H), ESP_ERR_INVALID_ARG);
    FC_EXPECT_EQ_INT(fc_inject_tap(&q, 683, 1215), ESP_OK);
    FC_REQUIRE(fc_inject_pop(&q, &o));
    FC_EXPECT(o.kind == FcInputOutKeyShort && o.key == FC_INPUT_KEY_LEFT);
    FC_REQUIRE(fc_inject_pop(&q, &o));
    FC_EXPECT(o.kind == FcInputOutKeyLong && o.key == FC_INPUT_KEY_RIGHT);
    FC_REQUIRE(fc_inject_pop(&q, &o));
    FC_EXPECT(o.kind == FcInputOutTouchDown && o.x == 683 && o.y == 1215);
    FC_REQUIRE(fc_inject_pop(&q, &o));
    FC_EXPECT(o.kind == FcInputOutTouchUp && o.x == 683 && o.y == 1215);
    FC_EXPECT(!fc_inject_pop(&q, &o));
    // The middle key routes like the physical one (home / app exit).
    FC_EXPECT_EQ_INT(fc_inject_key(&q, FcLinkKeyMiddle, false), ESP_OK);
    FC_REQUIRE(fc_inject_pop(&q, &o));
    FC_EXPECT_EQ_INT(fc_input_route_key(&o, false).kind, FcKeyRouteDesktopHome);
    FC_EXPECT_EQ_INT(fc_input_route_key(&o, true).kind, FcKeyRouteAppExit);
}

FC_TEST(inject_queue_full) {
    FcInjectQueue q;
    fc_inject_init(&q);
    for (int i = 0; i < FC_INJECT_QUEUE - 1; i++) FC_EXPECT_EQ_INT(fc_inject_key(&q, FcLinkKeyLeft, false), ESP_OK);
    FC_EXPECT_EQ_INT(fc_inject_tap(&q, 1, 1), ESP_ERR_NO_MEM);   // needs two slots
    FC_EXPECT_EQ_INT(fc_inject_key(&q, FcLinkKeyLeft, false), ESP_OK);
    FC_EXPECT_EQ_INT(fc_inject_key(&q, FcLinkKeyLeft, false), ESP_ERR_NO_MEM);
    FcInputOut o;
    int n = 0;
    while (fc_inject_pop(&q, &o)) n++;
    FC_EXPECT_EQ_INT(n, FC_INJECT_QUEUE);
}

FC_TEST(inject_need_keeps_taps_whole) {
    FcInjectQueue q;
    fc_inject_init(&q);
    FC_EXPECT_EQ_INT(fc_inject_next_need(&q), 0);
    FC_EXPECT_EQ_INT(fc_inject_room(&q), FC_INJECT_QUEUE);
    FC_EXPECT(FC_INJECT_QUEUE >= 32);  // a burst of 16 taps waits, it is not refused
    FC_EXPECT_EQ_INT(fc_inject_tap(&q, 10, 20), ESP_OK);
    FC_EXPECT_EQ_INT(fc_inject_key(&q, FcLinkKeyMiddle, false), ESP_OK);
    FC_EXPECT_EQ_INT(fc_inject_room(&q), FC_INJECT_QUEUE - 3);
    FC_EXPECT_EQ_INT(fc_inject_next_need(&q), 2);
    FcInputOut o;
    FC_REQUIRE(fc_inject_pop(&q, &o));
    FC_EXPECT_EQ_INT(o.kind, FcInputOutTouchDown);
    FC_EXPECT_EQ_INT(fc_inject_next_need(&q), 1);  // the up that belongs to it
    FC_REQUIRE(fc_inject_pop(&q, &o));
    FC_EXPECT_EQ_INT(o.kind, FcInputOutTouchUp);
    FC_EXPECT_EQ_INT(fc_inject_next_need(&q), 1);  // the key
    FC_REQUIRE(fc_inject_pop(&q, &o));
    FC_EXPECT_EQ_INT(fc_inject_next_need(&q), 0);
}

/* ---- OTA ---- */

static FcOtaCheckIn ota_ok(void) {
    return (FcOtaCheckIn){
        .has_slot = true, .slot_bytes = 0x300000, .size = 2262768, .battery_valid = true, .battery_pct = 82,
    };
}

FC_TEST(ota_precheck_order) {
    FcOtaCheckIn in = ota_ok();
    FC_EXPECT_EQ_INT(fc_ota_precheck(&in), FcOtaOk);
    in.locked = true;
    in.busy = true;
    in.has_slot = false;
    FC_EXPECT_EQ_INT(fc_ota_precheck(&in), FcOtaLocked);
    in.locked = false;
    FC_EXPECT_EQ_INT(fc_ota_precheck(&in), FcOtaBusy);
    in.busy = false;
    FC_EXPECT_EQ_INT(fc_ota_precheck(&in), FcOtaNoPartition);
    in = ota_ok();
    in.size = FC_OTA_MAX_BYTES + 1;
    in.battery_pct = 5;
    FC_EXPECT_EQ_INT(fc_ota_precheck(&in), FcOtaTooLarge);
    in.size = FC_OTA_MAX_BYTES;
    FC_EXPECT_EQ_INT(fc_ota_precheck(&in), FcOtaLowBattery);
    in = ota_ok();
    in.size = 0;
    FC_EXPECT_EQ_INT(fc_ota_precheck(&in), FcOtaTooLarge);
    in = ota_ok();
    in.slot_bytes = 0x100000;
    FC_EXPECT_EQ_INT(fc_ota_precheck(&in), FcOtaTooLarge);
}

FC_TEST(ota_battery_rule) {
    FcOtaCheckIn in = ota_ok();
    in.battery_pct = 30;
    FC_EXPECT_EQ_INT(fc_ota_precheck(&in), FcOtaOk);
    in.battery_pct = 29;
    FC_EXPECT_EQ_INT(fc_ota_precheck(&in), FcOtaLowBattery);
    in.on_power = true;
    FC_EXPECT_EQ_INT(fc_ota_precheck(&in), FcOtaOk);
    in.on_power = false;
    in.battery_valid = false;
    in.battery_pct = 90;
    FC_EXPECT_EQ_INT(fc_ota_precheck(&in), FcOtaLowBattery);   // unknown counts as low
    in.on_power = true;
    FC_EXPECT_EQ_INT(fc_ota_precheck(&in), FcOtaOk);
}

FC_TEST(ota_tenths_and_name) {
    FC_EXPECT_EQ_INT(fc_ota_tenths(0, 100), 0);
    FC_EXPECT_EQ_INT(fc_ota_tenths(9, 100), 0);
    FC_EXPECT_EQ_INT(fc_ota_tenths(10, 100), 1);
    FC_EXPECT_EQ_INT(fc_ota_tenths(99, 100), 9);
    FC_EXPECT_EQ_INT(fc_ota_tenths(100, 100), 10);
    FC_EXPECT_EQ_INT(fc_ota_tenths(5, 0), 0);
    FC_EXPECT_EQ_INT(fc_ota_tenths(FC_OTA_MAX_BYTES - 1, FC_OTA_MAX_BYTES), 9);
    char name[32] = "fangcunos";
    FC_EXPECT(fc_ota_project_ok(name, sizeof name));
    char other[32] = "fangcunos2";
    FC_EXPECT(!fc_ota_project_ok(other, sizeof other));
    char old_name[32] = "picoos";   // PicoOS <= 0.5.0: refused, the first FangCunOS goes over USB
    FC_EXPECT(!fc_ota_project_ok(old_name, sizeof old_name));
    char hello[32] = "hello_app";
    FC_EXPECT(!fc_ota_project_ok(hello, sizeof hello));
    FC_EXPECT(!fc_ota_project_ok(NULL, 32));
    FC_EXPECT(!fc_ota_project_ok("fangcunos", 3));
}

FC_TEST(ota_crash_counter) {
    FC_EXPECT_EQ_INT(fc_ota_guard_count(true, 2, FcResetPowerOn), 0);
    FC_EXPECT_EQ_INT(fc_ota_guard_count(false, 2, FcResetCrash), 1);
    FC_EXPECT_EQ_INT(fc_ota_guard_count(true, 2, FcResetCrash), 3);
    FC_EXPECT_EQ_INT(fc_ota_guard_count(true, 2, FcResetOther), 2);
    FC_EXPECT_EQ_INT(fc_ota_guard_count(true, 5000, FcResetOther), 0);
    FC_EXPECT(!fc_ota_guard_rollback(2, true));
    FC_EXPECT(fc_ota_guard_rollback(3, true));
    FC_EXPECT(!fc_ota_guard_rollback(3, false));   // factory never rolls back
    // Three crashes in a row from an OTA slot.
    uint32_t c = fc_ota_guard_count(true, 0, FcResetPowerOn);
    for (int i = 0; i < 3; i++) c = fc_ota_guard_count(true, c, FcResetCrash);
    FC_EXPECT(fc_ota_guard_rollback(c, true));
}

/* ---- Lock and sleep ---- */

static FcPowerIn pin(uint32_t now, bool locked) {
    return (FcPowerIn){ .now_ms = now, .lock_timeout_ms = 60000u, .sleep_after_ms = 300000u, .locked = locked };
}

FC_TEST(power_idle_lock_then_no_sleep_before_n) {
    FcPowerClock c;
    fc_power_clock_reset(&c, 0);
    FcPowerIn in = pin(59999, false);
    FC_EXPECT_EQ_INT(fc_power_decide(&in, &c), FcPowerActNone);
    in.now_ms = 60000;
    FC_EXPECT_EQ_INT(fc_power_decide(&in, &c), FcPowerActLockIdle);
    fc_power_clock_reset(&c, 60000);   // the caller locks
    in = pin(60050, true);              // locked: no sleep yet, Wi-Fi stays
    FC_EXPECT_EQ_INT(fc_power_decide(&in, &c), FcPowerActNone);
    in.now_ms = 359999;
    FC_EXPECT_EQ_INT(fc_power_decide(&in, &c), FcPowerActNone);
    in.now_ms = 360000;                 // locked for N seconds
    FC_EXPECT_EQ_INT(fc_power_decide(&in, &c), FcPowerActSleep);
    in.lock_timeout_ms = 0;             // "never" only stops the idle lock
    in.locked = false;
    in.now_ms = 99999999;
    FC_EXPECT_EQ_INT(fc_power_decide(&in, &c), FcPowerActNone);
}

FC_TEST(power_sleep_after_zero_is_at_once) {
    FcPowerClock c;
    fc_power_clock_reset(&c, 5000);
    FcPowerIn in = pin(5000, true);
    in.sleep_after_ms = 0;
    FC_EXPECT_EQ_INT(fc_power_decide(&in, &c), FcPowerActSleep);
}

FC_TEST(power_key_locks_and_unlocks) {
    FcPowerClock c;
    fc_power_clock_reset(&c, 0);
    FcPowerIn in = pin(10, false);
    in.key_pressed = true;
    FC_EXPECT_EQ_INT(fc_power_decide(&in, &c), FcPowerActLockKey);
    in.finger_down = true;              // not in the middle of a gesture
    FC_EXPECT_EQ_INT(fc_power_decide(&in, &c), FcPowerActNone);
    in = pin(20, true);
    in.key_pressed = true;
    FC_EXPECT_EQ_INT(fc_power_decide(&in, &c), FcPowerActUnlock);
}

FC_TEST(power_pc_mode_no_lock_no_sleep) {
    FcPowerClock c;
    fc_power_clock_reset(&c, 0);
    for (uint32_t t = 0; t <= 3600000u; t += 1000u) {
        FcPowerIn in = pin(t, false);
        in.pc_mode = true;
        FC_REQUIRE(fc_power_decide(&in, &c) == FcPowerActNone);
        in.locked = true;               // locked by key earlier: still no sleep
        FC_REQUIRE(fc_power_decide(&in, &c) == FcPowerActNone);
    }
}

FC_TEST(power_pc_mode_key_lock_only_locks) {
    FcPowerClock c;
    fc_power_clock_reset(&c, 0);
    FcPowerIn in = pin(1000, false);
    in.pc_mode = true;
    in.key_pressed = true;
    FC_EXPECT_EQ_INT(fc_power_decide(&in, &c), FcPowerActLockKey);
    fc_power_clock_reset(&c, 1000);
    in = pin(1000 + 600000, true);      // far past the sleep time
    in.pc_mode = true;
    in.sleep_after_ms = 0;
    FC_EXPECT_EQ_INT(fc_power_decide(&in, &c), FcPowerActNone);
}

FC_TEST(power_clocks_restart_after_pc_mode) {
    FcPowerClock c;
    fc_power_clock_reset(&c, 0);
    FcPowerIn in = pin(500000, true);
    in.pc_mode = true;
    FC_EXPECT_EQ_INT(fc_power_decide(&in, &c), FcPowerActNone);
    in = pin(500050, true);             // PC mode ended: not at once
    FC_EXPECT_EQ_INT(fc_power_decide(&in, &c), FcPowerActNone);
    in.now_ms = 799999;
    FC_EXPECT_EQ_INT(fc_power_decide(&in, &c), FcPowerActNone);
    in.now_ms = 800000;                 // a full sleep time after the end
    FC_EXPECT_EQ_INT(fc_power_decide(&in, &c), FcPowerActSleep);
    // Unlocked: the idle clock restarts the same way.
    fc_power_clock_reset(&c, 0);
    in = pin(900000, false);
    in.pc_mode = true;
    FC_EXPECT_EQ_INT(fc_power_decide(&in, &c), FcPowerActNone);
    in = pin(959999, false);
    FC_EXPECT_EQ_INT(fc_power_decide(&in, &c), FcPowerActNone);
    in.now_ms = 960000;
    FC_EXPECT_EQ_INT(fc_power_decide(&in, &c), FcPowerActLockIdle);
}

FC_TEST(power_prompt_and_ota) {
    FcPowerClock c;
    fc_power_clock_reset(&c, 0);
    FcPowerIn in = pin(200000, false);
    in.prompt_shown = true;             // the pairing code stays up
    FC_EXPECT_EQ_INT(fc_power_decide(&in, &c), FcPowerActNone);
    in = pin(259999, false);
    FC_EXPECT_EQ_INT(fc_power_decide(&in, &c), FcPowerActNone);
    in.now_ms = 260000;
    FC_EXPECT_EQ_INT(fc_power_decide(&in, &c), FcPowerActLockIdle);
    // An update: no lock, no sleep, the key does nothing.
    fc_power_clock_reset(&c, 0);
    in = pin(9000000, false);
    in.ota_held = true;
    in.key_pressed = true;
    FC_EXPECT_EQ_INT(fc_power_decide(&in, &c), FcPowerActNone);
    in.locked = true;
    FC_EXPECT_EQ_INT(fc_power_decide(&in, &c), FcPowerActNone);
}

static const FcTestCase k_cases[] = {
    FC_CASE(log_plain_line),
    FC_CASE(log_colour_codes_are_removed),
    FC_CASE(log_time_of_day_stamp_and_colon_in_text),
    FC_CASE(log_without_prefix),
    FC_CASE(log_controls_tabs_and_long_tags),
    FC_CASE(log_long_text_is_cut_on_utf8_boundary),
    FC_CASE(ring_sequence_and_read_after),
    FC_CASE(ring_overwrites_and_counts_dropped),
    FC_CASE(ring_without_storage_is_inert),
    FC_CASE(prompt_show_rules),
    FC_CASE(prompt_strings_are_sanitised),
    FC_CASE(prompt_answers_and_history),
    FC_CASE(prompt_system_close_and_expiry),
    FC_CASE(inject_keys_and_taps),
    FC_CASE(inject_queue_full),
    FC_CASE(inject_need_keeps_taps_whole),
    FC_CASE(ota_precheck_order),
    FC_CASE(ota_battery_rule),
    FC_CASE(ota_tenths_and_name),
    FC_CASE(ota_crash_counter),
    FC_CASE(power_idle_lock_then_no_sleep_before_n),
    FC_CASE(power_sleep_after_zero_is_at_once),
    FC_CASE(power_key_locks_and_unlocks),
    FC_CASE(power_pc_mode_no_lock_no_sleep),
    FC_CASE(power_pc_mode_key_lock_only_locks),
    FC_CASE(power_clocks_restart_after_pc_mode),
    FC_CASE(power_prompt_and_ota),
};

const FcTestSuite fc_svc_suite_link = FC_SUITE("link", k_cases);
