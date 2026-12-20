/*
 * Host tests for logic/pos_link_logic.c (M4 PicoLink system side).
 */
#include <stdio.h>
#include <string.h>

#include "pos_link_logic.h"
#include "pos_test.h"

static bool str_is(const char* a, const char* b) { return strcmp(a, b) == 0; }

static PosLogLine parse(const char* raw) {
    static char buf[1024];
    snprintf(buf, sizeof buf, "%s", raw);
    PosLogLine l;
    memset(&l, 0x55, sizeof l);
    pos_logline_parse(buf, &l);
    return l;
}

/* ---- log lines ---- */

POS_TEST(log_plain_line) {
    const PosLogLine l = parse("I (51234) pos_net: connected ok try=1\n");
    POS_EXPECT(l.level == 'I');
    POS_EXPECT(str_is(l.tag, "pos_net"));
    POS_EXPECT(str_is(l.text, "connected ok try=1"));
}

POS_TEST(log_colour_codes_are_removed) {
    const PosLogLine l = parse("\033[0;31mE (12) picoos: M2: gui update: ESP_FAIL\033[0m\r\n");
    POS_EXPECT(l.level == 'E');
    POS_EXPECT(str_is(l.tag, "picoos"));
    POS_EXPECT(str_is(l.text, "M2: gui update: ESP_FAIL"));
    const PosLogLine w = parse("\033[0;33mW (7) wifi:\033[0m\n");
    POS_EXPECT(w.level == 'W');
    POS_EXPECT(str_is(w.tag, "wifi"));
    POS_EXPECT(str_is(w.text, ""));
}

POS_TEST(log_time_of_day_stamp_and_colon_in_text) {
    const PosLogLine l = parse("D (12:34:56.789) http: GET /a: 200\n");
    POS_EXPECT(l.level == 'D');
    POS_EXPECT(str_is(l.tag, "http"));
    POS_EXPECT(str_is(l.text, "GET /a: 200"));
}

POS_TEST(log_without_prefix) {
    const PosLogLine l = parse("ets Jun  8 2016 00:22:57\n");
    POS_EXPECT(l.level == '?');
    POS_EXPECT(str_is(l.tag, ""));
    POS_EXPECT(str_is(l.text, "ets Jun  8 2016 00:22:57"));
    const PosLogLine x = parse("X (1) tag: text");
    POS_EXPECT(x.level == '?');
    POS_EXPECT(str_is(x.text, "X (1) tag: text"));
    const PosLogLine e = parse("");
    POS_EXPECT(e.level == '?' && e.text[0] == '\0' && e.tag[0] == '\0');
}

POS_TEST(log_controls_tabs_and_long_tags) {
    const PosLogLine l = parse("I (1) a_very_long_tag_name_that_is_cut: a\tb\x01" "c\n");
    POS_EXPECT(strlen(l.tag) == sizeof(l.tag) - 1);
    POS_EXPECT(strncmp(l.tag, "a_very_long_tag_name_th", sizeof(l.tag) - 1) == 0);
    POS_EXPECT(str_is(l.text, "a bc"));
}

POS_TEST(log_long_text_is_cut_on_utf8_boundary) {
    char raw[400];
    int n = snprintf(raw, sizeof raw, "I (1) t: ");
    while (n + 3 < (int)sizeof(raw) - 1) {
        memcpy(raw + n, "\xe4\xb8\xad", 3);  // 中
        n += 3;
    }
    raw[n] = '\0';
    const PosLogLine l = parse(raw);
    const size_t len = strlen(l.text);
    POS_EXPECT(len > 0 && len < POS_LOGRING_LINE_MAX);
    POS_EXPECT(len % 3 == 0);
}

/* ---- log ring ---- */

static PosLogLine line(const char* text) {
    PosLogLine l;
    memset(&l, 0, sizeof l);
    l.level = 'I';
    snprintf(l.text, sizeof l.text, "%s", text);
    return l;
}

POS_TEST(ring_sequence_and_read_after) {
    PosLogLine store[4];
    PosLogRing r;
    pos_logring_reset(&r, store, 4);
    POS_EXPECT_EQ_INT(pos_logring_newest(&r), 0);
    PosLogLine out[8];
    uint32_t dropped = 99;
    POS_EXPECT_EQ_INT(pos_logring_copy(&r, 0, out, 8, &dropped), 0);
    POS_EXPECT_EQ_INT(dropped, 0);
    POS_EXPECT_EQ_INT(pos_logring_push(&r, &(PosLogLine){ 0 }), 1);
    const PosLogLine a = line("a"), b = line("b");
    POS_EXPECT_EQ_INT(pos_logring_push(&r, &a), 2);
    POS_EXPECT_EQ_INT(pos_logring_push(&r, &b), 3);
    POS_EXPECT_EQ_INT(pos_logring_newest(&r), 3);
    POS_EXPECT_EQ_INT(pos_logring_copy(&r, 1, out, 8, &dropped), 2);
    POS_EXPECT_EQ_INT(out[0].seq, 2);
    POS_EXPECT(str_is(out[1].text, "b"));
    POS_EXPECT_EQ_INT(dropped, 0);
    POS_EXPECT_EQ_INT(pos_logring_copy(&r, 3, out, 8, NULL), 0);
    POS_EXPECT_EQ_INT(pos_logring_copy(&r, 0, out, 2, NULL), 2);   // max respected, oldest first
    POS_EXPECT_EQ_INT(out[0].seq, 1);
}

POS_TEST(ring_overwrites_and_counts_dropped) {
    PosLogLine store[4];
    PosLogRing r;
    pos_logring_reset(&r, store, 4);
    for (int i = 0; i < 10; i++) {
        char t[8];
        snprintf(t, sizeof t, "%d", i + 1);
        const PosLogLine l = line(t);
        pos_logring_push(&r, &l);
    }
    PosLogLine out[8];
    uint32_t dropped = 0;
    const int n = pos_logring_copy(&r, 2, out, 8, &dropped);
    POS_EXPECT_EQ_INT(n, 4);
    POS_EXPECT_EQ_INT(dropped, 4);   // 3..6 gone
    POS_EXPECT_EQ_INT(out[0].seq, 7);
    POS_EXPECT(str_is(out[0].text, "7"));
    POS_EXPECT_EQ_INT(out[3].seq, 10);
    POS_EXPECT_EQ_INT(pos_logring_copy(&r, 8, out, 8, &dropped), 2);
    POS_EXPECT_EQ_INT(dropped, 0);
    POS_EXPECT_EQ_INT(pos_logring_copy(&r, 50, out, 8, &dropped), 0);   // after newer than newest
}

POS_TEST(ring_without_storage_is_inert) {
    PosLogRing r;
    pos_logring_reset(&r, NULL, 4);
    const PosLogLine l = line("x");
    POS_EXPECT_EQ_INT(pos_logring_push(&r, &l), 0);
    PosLogLine out[1];
    POS_EXPECT_EQ_INT(pos_logring_copy(&r, 0, out, 1, NULL), 0);
}

/* ---- prompts ---- */

static PosLinkPrompt pair_prompt(uint32_t id) {
    PosLinkPrompt p;
    memset(&p, 0, sizeof p);
    p.kind = PosLinkPromptPair;
    p.id = id;
    snprintf(p.host, sizeof p.host, "DESKTOP-1");
    snprintf(p.code, sizeof p.code, "123456");
    return p;
}

POS_TEST(prompt_show_rules) {
    PosPromptState s;
    pos_prompt_init(&s);
    PosLinkPrompt p = pair_prompt(7);
    POS_EXPECT_EQ_INT(pos_prompt_show(&s, NULL, true, 0), ESP_ERR_INVALID_ARG);
    p.id = 0;
    POS_EXPECT_EQ_INT(pos_prompt_show(&s, &p, true, 0), ESP_ERR_INVALID_ARG);
    p.id = 7;
    p.kind = PosLinkPromptNone;
    POS_EXPECT_EQ_INT(pos_prompt_show(&s, &p, true, 0), ESP_ERR_INVALID_ARG);
    p.kind = PosLinkPromptPair;
    POS_EXPECT_EQ_INT(pos_prompt_show(&s, &p, false, 0), ESP_ERR_INVALID_STATE);   // app / lock
    POS_EXPECT(!pos_prompt_current(&s, NULL));
    POS_EXPECT_EQ_INT(pos_prompt_show(&s, &p, true, 0), ESP_OK);
    const PosLinkPrompt q = pair_prompt(8);
    POS_EXPECT_EQ_INT(pos_prompt_show(&s, &q, true, 0), ESP_ERR_INVALID_STATE);    // one at a time
    PosLinkPrompt cur;
    POS_EXPECT(pos_prompt_current(&s, &cur));
    POS_EXPECT_EQ_INT(cur.id, 7);
    POS_EXPECT(str_is(cur.code, "123456"));
    POS_EXPECT_EQ_INT(pos_prompt_answer(&s, 7), PosLinkAnswerPending);
    POS_EXPECT_EQ_INT(pos_prompt_answer(&s, 8), PosLinkAnswerGone);
}

POS_TEST(prompt_strings_are_sanitised) {
    PosPromptState s;
    pos_prompt_init(&s);
    PosLinkPrompt p = pair_prompt(1);
    memset(p.host, 'A', sizeof p.host);   // not terminated
    p.host[3] = '\n';
    POS_EXPECT_EQ_INT(pos_prompt_show(&s, &p, true, 0), ESP_OK);
    PosLinkPrompt cur;
    pos_prompt_current(&s, &cur);
    POS_EXPECT(strlen(cur.host) == sizeof(cur.host) - 1);
    POS_EXPECT(cur.host[3] == ' ');
}

POS_TEST(prompt_answers_and_history) {
    PosPromptState s;
    pos_prompt_init(&s);
    PosLinkPrompt ota;
    memset(&ota, 0, sizeof ota);
    ota.kind = PosLinkPromptOta;
    ota.id = 21;
    snprintf(ota.version, sizeof ota.version, "0.4.0");
    POS_EXPECT_EQ_INT(pos_prompt_show(&s, &ota, true, 0), ESP_OK);
    POS_EXPECT(!pos_prompt_close(&s, 22, PosLinkAnswerAccept));     // not the one shown
    POS_EXPECT(pos_prompt_close(&s, 21, PosLinkAnswerAccept));
    POS_EXPECT_EQ_INT(pos_prompt_answer(&s, 21), PosLinkAnswerAccept);
    POS_EXPECT(!pos_prompt_close(&s, 21, PosLinkAnswerCancel));     // closed already: kept
    POS_EXPECT_EQ_INT(pos_prompt_answer(&s, 21), PosLinkAnswerAccept);

    const PosLinkPrompt p = pair_prompt(22);
    POS_EXPECT_EQ_INT(pos_prompt_show(&s, &p, true, 0), ESP_OK);
    POS_EXPECT(pos_prompt_close(&s, 22, PosLinkAnswerAccept));      // never Accept for pairing
    POS_EXPECT_EQ_INT(pos_prompt_answer(&s, 22), PosLinkAnswerCancel);

    const PosLinkPrompt p2 = pair_prompt(23);
    POS_EXPECT_EQ_INT(pos_prompt_show(&s, &p2, true, 0), ESP_OK);
    POS_EXPECT(pos_prompt_close(&s, 23, PosLinkAnswerPending));
    POS_EXPECT_EQ_INT(pos_prompt_answer(&s, 23), PosLinkAnswerGone);

    // Only the last POS_PROMPT_HISTORY answers are kept.
    for (uint32_t id = 100; id < 100 + POS_PROMPT_HISTORY; id++) {
        const PosLinkPrompt x = pair_prompt(id);
        pos_prompt_show(&s, &x, true, 0);
        pos_prompt_close(&s, id, PosLinkAnswerCancel);
    }
    POS_EXPECT_EQ_INT(pos_prompt_answer(&s, 21), PosLinkAnswerGone);
    POS_EXPECT_EQ_INT(pos_prompt_answer(&s, 100), PosLinkAnswerCancel);
    POS_EXPECT_EQ_INT(pos_prompt_answer(&s, 0), PosLinkAnswerGone);
}

POS_TEST(prompt_system_close_and_expiry) {
    PosPromptState s;
    pos_prompt_init(&s);
    POS_EXPECT(!pos_prompt_close_any(&s));
    const PosLinkPrompt p = pair_prompt(5);
    pos_prompt_show(&s, &p, true, 1000);
    POS_EXPECT(pos_prompt_close_any(&s));
    POS_EXPECT_EQ_INT(pos_prompt_answer(&s, 5), PosLinkAnswerGone);
    const PosLinkPrompt q = pair_prompt(6);
    pos_prompt_show(&s, &q, true, 0xFFFFFF00u);   // across the millisecond wrap
    POS_EXPECT(!pos_prompt_expire(&s, 0xFFFFFF00u + 999u, 1000));
    POS_EXPECT(pos_prompt_expire(&s, 0xFFFFFF00u + 1000u, 1000));
    POS_EXPECT_EQ_INT(pos_prompt_answer(&s, 6), PosLinkAnswerGone);
    POS_EXPECT(!pos_prompt_expire(&s, 0, 1000));
}

/* ---- remote input ---- */

POS_TEST(inject_keys_and_taps) {
    PosInjectQueue q;
    pos_inject_init(&q);
    PosInputOut o;
    POS_EXPECT(!pos_inject_pop(&q, &o));
    POS_EXPECT_EQ_INT(pos_inject_key(&q, 0, false), ESP_ERR_INVALID_ARG);
    POS_EXPECT_EQ_INT(pos_inject_key(&q, 4, false), ESP_ERR_INVALID_ARG);
    POS_EXPECT_EQ_INT(pos_inject_key(&q, PosLinkKeyLeft, false), ESP_OK);
    POS_EXPECT_EQ_INT(pos_inject_key(&q, PosLinkKeyRight, true), ESP_OK);
    POS_EXPECT_EQ_INT(pos_inject_tap(&q, -1, 0), ESP_ERR_INVALID_ARG);
    POS_EXPECT_EQ_INT(pos_inject_tap(&q, POS_LINK_SCREEN_W, 0), ESP_ERR_INVALID_ARG);
    POS_EXPECT_EQ_INT(pos_inject_tap(&q, 0, POS_LINK_SCREEN_H), ESP_ERR_INVALID_ARG);
    POS_EXPECT_EQ_INT(pos_inject_tap(&q, 683, 1215), ESP_OK);
    POS_REQUIRE(pos_inject_pop(&q, &o));
    POS_EXPECT(o.kind == PosInputOutKeyShort && o.key == POS_INPUT_KEY_LEFT);
    POS_REQUIRE(pos_inject_pop(&q, &o));
    POS_EXPECT(o.kind == PosInputOutKeyLong && o.key == POS_INPUT_KEY_RIGHT);
    POS_REQUIRE(pos_inject_pop(&q, &o));
    POS_EXPECT(o.kind == PosInputOutTouchDown && o.x == 683 && o.y == 1215);
    POS_REQUIRE(pos_inject_pop(&q, &o));
    POS_EXPECT(o.kind == PosInputOutTouchUp && o.x == 683 && o.y == 1215);
    POS_EXPECT(!pos_inject_pop(&q, &o));
    // The middle key routes like the physical one (home / app exit).
    POS_EXPECT_EQ_INT(pos_inject_key(&q, PosLinkKeyMiddle, false), ESP_OK);
    POS_REQUIRE(pos_inject_pop(&q, &o));
    POS_EXPECT_EQ_INT(pos_input_route_key(&o, false).kind, PosKeyRouteDesktopHome);
    POS_EXPECT_EQ_INT(pos_input_route_key(&o, true).kind, PosKeyRouteAppExit);
}

POS_TEST(inject_queue_full) {
    PosInjectQueue q;
    pos_inject_init(&q);
    for (int i = 0; i < POS_INJECT_QUEUE - 1; i++) POS_EXPECT_EQ_INT(pos_inject_key(&q, PosLinkKeyLeft, false), ESP_OK);
    POS_EXPECT_EQ_INT(pos_inject_tap(&q, 1, 1), ESP_ERR_NO_MEM);   // needs two slots
    POS_EXPECT_EQ_INT(pos_inject_key(&q, PosLinkKeyLeft, false), ESP_OK);
    POS_EXPECT_EQ_INT(pos_inject_key(&q, PosLinkKeyLeft, false), ESP_ERR_NO_MEM);
    PosInputOut o;
    int n = 0;
    while (pos_inject_pop(&q, &o)) n++;
    POS_EXPECT_EQ_INT(n, POS_INJECT_QUEUE);
}

POS_TEST(inject_need_keeps_taps_whole) {
    PosInjectQueue q;
    pos_inject_init(&q);
    POS_EXPECT_EQ_INT(pos_inject_next_need(&q), 0);
    POS_EXPECT_EQ_INT(pos_inject_room(&q), POS_INJECT_QUEUE);
    POS_EXPECT(POS_INJECT_QUEUE >= 32);  // a burst of 16 taps waits, it is not refused
    POS_EXPECT_EQ_INT(pos_inject_tap(&q, 10, 20), ESP_OK);
    POS_EXPECT_EQ_INT(pos_inject_key(&q, PosLinkKeyMiddle, false), ESP_OK);
    POS_EXPECT_EQ_INT(pos_inject_room(&q), POS_INJECT_QUEUE - 3);
    POS_EXPECT_EQ_INT(pos_inject_next_need(&q), 2);
    PosInputOut o;
    POS_REQUIRE(pos_inject_pop(&q, &o));
    POS_EXPECT_EQ_INT(o.kind, PosInputOutTouchDown);
    POS_EXPECT_EQ_INT(pos_inject_next_need(&q), 1);  // the up that belongs to it
    POS_REQUIRE(pos_inject_pop(&q, &o));
    POS_EXPECT_EQ_INT(o.kind, PosInputOutTouchUp);
    POS_EXPECT_EQ_INT(pos_inject_next_need(&q), 1);  // the key
    POS_REQUIRE(pos_inject_pop(&q, &o));
    POS_EXPECT_EQ_INT(pos_inject_next_need(&q), 0);
}

/* ---- OTA ---- */

static PosOtaCheckIn ota_ok(void) {
    return (PosOtaCheckIn){
        .has_slot = true, .slot_bytes = 0x300000, .size = 2262768, .battery_valid = true, .battery_pct = 82,
    };
}

POS_TEST(ota_precheck_order) {
    PosOtaCheckIn in = ota_ok();
    POS_EXPECT_EQ_INT(pos_ota_precheck(&in), PosOtaOk);
    in.locked = true;
    in.busy = true;
    in.has_slot = false;
    POS_EXPECT_EQ_INT(pos_ota_precheck(&in), PosOtaLocked);
    in.locked = false;
    POS_EXPECT_EQ_INT(pos_ota_precheck(&in), PosOtaBusy);
    in.busy = false;
    POS_EXPECT_EQ_INT(pos_ota_precheck(&in), PosOtaNoPartition);
    in = ota_ok();
    in.size = POS_OTA_MAX_BYTES + 1;
    in.battery_pct = 5;
    POS_EXPECT_EQ_INT(pos_ota_precheck(&in), PosOtaTooLarge);
    in.size = POS_OTA_MAX_BYTES;
    POS_EXPECT_EQ_INT(pos_ota_precheck(&in), PosOtaLowBattery);
    in = ota_ok();
    in.size = 0;
    POS_EXPECT_EQ_INT(pos_ota_precheck(&in), PosOtaTooLarge);
    in = ota_ok();
    in.slot_bytes = 0x100000;
    POS_EXPECT_EQ_INT(pos_ota_precheck(&in), PosOtaTooLarge);
}

POS_TEST(ota_battery_rule) {
    PosOtaCheckIn in = ota_ok();
    in.battery_pct = 30;
    POS_EXPECT_EQ_INT(pos_ota_precheck(&in), PosOtaOk);
    in.battery_pct = 29;
    POS_EXPECT_EQ_INT(pos_ota_precheck(&in), PosOtaLowBattery);
    in.on_power = true;
    POS_EXPECT_EQ_INT(pos_ota_precheck(&in), PosOtaOk);
    in.on_power = false;
    in.battery_valid = false;
    in.battery_pct = 90;
    POS_EXPECT_EQ_INT(pos_ota_precheck(&in), PosOtaLowBattery);   // unknown counts as low
    in.on_power = true;
    POS_EXPECT_EQ_INT(pos_ota_precheck(&in), PosOtaOk);
}

POS_TEST(ota_tenths_and_name) {
    POS_EXPECT_EQ_INT(pos_ota_tenths(0, 100), 0);
    POS_EXPECT_EQ_INT(pos_ota_tenths(9, 100), 0);
    POS_EXPECT_EQ_INT(pos_ota_tenths(10, 100), 1);
    POS_EXPECT_EQ_INT(pos_ota_tenths(99, 100), 9);
    POS_EXPECT_EQ_INT(pos_ota_tenths(100, 100), 10);
    POS_EXPECT_EQ_INT(pos_ota_tenths(5, 0), 0);
    POS_EXPECT_EQ_INT(pos_ota_tenths(POS_OTA_MAX_BYTES - 1, POS_OTA_MAX_BYTES), 9);
    char name[32] = "picoos";
    POS_EXPECT(pos_ota_project_ok(name, sizeof name));
    char other[32] = "picoos2";
    POS_EXPECT(!pos_ota_project_ok(other, sizeof other));
    char hello[32] = "hello_app";
    POS_EXPECT(!pos_ota_project_ok(hello, sizeof hello));
    POS_EXPECT(!pos_ota_project_ok(NULL, 32));
    POS_EXPECT(!pos_ota_project_ok("picoos", 3));
}

POS_TEST(ota_crash_counter) {
    POS_EXPECT_EQ_INT(pos_ota_guard_count(true, 2, PosResetPowerOn), 0);
    POS_EXPECT_EQ_INT(pos_ota_guard_count(false, 2, PosResetCrash), 1);
    POS_EXPECT_EQ_INT(pos_ota_guard_count(true, 2, PosResetCrash), 3);
    POS_EXPECT_EQ_INT(pos_ota_guard_count(true, 2, PosResetOther), 2);
    POS_EXPECT_EQ_INT(pos_ota_guard_count(true, 5000, PosResetOther), 0);
    POS_EXPECT(!pos_ota_guard_rollback(2, true));
    POS_EXPECT(pos_ota_guard_rollback(3, true));
    POS_EXPECT(!pos_ota_guard_rollback(3, false));   // factory never rolls back
    // Three crashes in a row from an OTA slot.
    uint32_t c = pos_ota_guard_count(true, 0, PosResetPowerOn);
    for (int i = 0; i < 3; i++) c = pos_ota_guard_count(true, c, PosResetCrash);
    POS_EXPECT(pos_ota_guard_rollback(c, true));
}

/* ---- Lock and sleep ---- */

static PosPowerIn pin(uint32_t now, bool locked) {
    return (PosPowerIn){ .now_ms = now, .lock_timeout_ms = 60000u, .sleep_after_ms = 300000u, .locked = locked };
}

POS_TEST(power_idle_lock_then_no_sleep_before_n) {
    PosPowerClock c;
    pos_power_clock_reset(&c, 0);
    PosPowerIn in = pin(59999, false);
    POS_EXPECT_EQ_INT(pos_power_decide(&in, &c), PosPowerActNone);
    in.now_ms = 60000;
    POS_EXPECT_EQ_INT(pos_power_decide(&in, &c), PosPowerActLockIdle);
    pos_power_clock_reset(&c, 60000);   // the caller locks
    in = pin(60050, true);              // locked: no sleep yet, Wi-Fi stays
    POS_EXPECT_EQ_INT(pos_power_decide(&in, &c), PosPowerActNone);
    in.now_ms = 359999;
    POS_EXPECT_EQ_INT(pos_power_decide(&in, &c), PosPowerActNone);
    in.now_ms = 360000;                 // locked for N seconds
    POS_EXPECT_EQ_INT(pos_power_decide(&in, &c), PosPowerActSleep);
    in.lock_timeout_ms = 0;             // "never" only stops the idle lock
    in.locked = false;
    in.now_ms = 99999999;
    POS_EXPECT_EQ_INT(pos_power_decide(&in, &c), PosPowerActNone);
}

POS_TEST(power_sleep_after_zero_is_at_once) {
    PosPowerClock c;
    pos_power_clock_reset(&c, 5000);
    PosPowerIn in = pin(5000, true);
    in.sleep_after_ms = 0;
    POS_EXPECT_EQ_INT(pos_power_decide(&in, &c), PosPowerActSleep);
}

POS_TEST(power_key_locks_and_unlocks) {
    PosPowerClock c;
    pos_power_clock_reset(&c, 0);
    PosPowerIn in = pin(10, false);
    in.key_pressed = true;
    POS_EXPECT_EQ_INT(pos_power_decide(&in, &c), PosPowerActLockKey);
    in.finger_down = true;              // not in the middle of a gesture
    POS_EXPECT_EQ_INT(pos_power_decide(&in, &c), PosPowerActNone);
    in = pin(20, true);
    in.key_pressed = true;
    POS_EXPECT_EQ_INT(pos_power_decide(&in, &c), PosPowerActUnlock);
}

POS_TEST(power_pc_mode_no_lock_no_sleep) {
    PosPowerClock c;
    pos_power_clock_reset(&c, 0);
    for (uint32_t t = 0; t <= 3600000u; t += 1000u) {
        PosPowerIn in = pin(t, false);
        in.pc_mode = true;
        POS_REQUIRE(pos_power_decide(&in, &c) == PosPowerActNone);
        in.locked = true;               // locked by key earlier: still no sleep
        POS_REQUIRE(pos_power_decide(&in, &c) == PosPowerActNone);
    }
}

POS_TEST(power_pc_mode_key_lock_only_locks) {
    PosPowerClock c;
    pos_power_clock_reset(&c, 0);
    PosPowerIn in = pin(1000, false);
    in.pc_mode = true;
    in.key_pressed = true;
    POS_EXPECT_EQ_INT(pos_power_decide(&in, &c), PosPowerActLockKey);
    pos_power_clock_reset(&c, 1000);
    in = pin(1000 + 600000, true);      // far past the sleep time
    in.pc_mode = true;
    in.sleep_after_ms = 0;
    POS_EXPECT_EQ_INT(pos_power_decide(&in, &c), PosPowerActNone);
}

POS_TEST(power_clocks_restart_after_pc_mode) {
    PosPowerClock c;
    pos_power_clock_reset(&c, 0);
    PosPowerIn in = pin(500000, true);
    in.pc_mode = true;
    POS_EXPECT_EQ_INT(pos_power_decide(&in, &c), PosPowerActNone);
    in = pin(500050, true);             // PC mode ended: not at once
    POS_EXPECT_EQ_INT(pos_power_decide(&in, &c), PosPowerActNone);
    in.now_ms = 799999;
    POS_EXPECT_EQ_INT(pos_power_decide(&in, &c), PosPowerActNone);
    in.now_ms = 800000;                 // a full sleep time after the end
    POS_EXPECT_EQ_INT(pos_power_decide(&in, &c), PosPowerActSleep);
    // Unlocked: the idle clock restarts the same way.
    pos_power_clock_reset(&c, 0);
    in = pin(900000, false);
    in.pc_mode = true;
    POS_EXPECT_EQ_INT(pos_power_decide(&in, &c), PosPowerActNone);
    in = pin(959999, false);
    POS_EXPECT_EQ_INT(pos_power_decide(&in, &c), PosPowerActNone);
    in.now_ms = 960000;
    POS_EXPECT_EQ_INT(pos_power_decide(&in, &c), PosPowerActLockIdle);
}

POS_TEST(power_prompt_and_ota) {
    PosPowerClock c;
    pos_power_clock_reset(&c, 0);
    PosPowerIn in = pin(200000, false);
    in.prompt_shown = true;             // the pairing code stays up
    POS_EXPECT_EQ_INT(pos_power_decide(&in, &c), PosPowerActNone);
    in = pin(259999, false);
    POS_EXPECT_EQ_INT(pos_power_decide(&in, &c), PosPowerActNone);
    in.now_ms = 260000;
    POS_EXPECT_EQ_INT(pos_power_decide(&in, &c), PosPowerActLockIdle);
    // An update: no lock, no sleep, the key does nothing.
    pos_power_clock_reset(&c, 0);
    in = pin(9000000, false);
    in.ota_held = true;
    in.key_pressed = true;
    POS_EXPECT_EQ_INT(pos_power_decide(&in, &c), PosPowerActNone);
    in.locked = true;
    POS_EXPECT_EQ_INT(pos_power_decide(&in, &c), PosPowerActNone);
}

static const PosTestCase k_cases[] = {
    POS_CASE(log_plain_line),
    POS_CASE(log_colour_codes_are_removed),
    POS_CASE(log_time_of_day_stamp_and_colon_in_text),
    POS_CASE(log_without_prefix),
    POS_CASE(log_controls_tabs_and_long_tags),
    POS_CASE(log_long_text_is_cut_on_utf8_boundary),
    POS_CASE(ring_sequence_and_read_after),
    POS_CASE(ring_overwrites_and_counts_dropped),
    POS_CASE(ring_without_storage_is_inert),
    POS_CASE(prompt_show_rules),
    POS_CASE(prompt_strings_are_sanitised),
    POS_CASE(prompt_answers_and_history),
    POS_CASE(prompt_system_close_and_expiry),
    POS_CASE(inject_keys_and_taps),
    POS_CASE(inject_queue_full),
    POS_CASE(inject_need_keeps_taps_whole),
    POS_CASE(ota_precheck_order),
    POS_CASE(ota_battery_rule),
    POS_CASE(ota_tenths_and_name),
    POS_CASE(ota_crash_counter),
    POS_CASE(power_idle_lock_then_no_sleep_before_n),
    POS_CASE(power_sleep_after_zero_is_at_once),
    POS_CASE(power_key_locks_and_unlocks),
    POS_CASE(power_pc_mode_no_lock_no_sleep),
    POS_CASE(power_pc_mode_key_lock_only_locks),
    POS_CASE(power_clocks_restart_after_pc_mode),
    POS_CASE(power_prompt_and_ota),
};

const PosTestSuite pos_svc_suite_link = POS_SUITE("link", k_cases);
