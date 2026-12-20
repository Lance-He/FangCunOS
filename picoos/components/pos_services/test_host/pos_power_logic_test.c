/*
 * Host tests for logic/pos_power_logic.c (M3 spec §4.3): tier mapping, auto
 * power-off budget with pickup wakes, low-battery notice state machine, the
 * empty-battery fallback count, and the new shutdown reasons' texts and tags.
 */
#include <string.h>

#include "pos_power_logic.h"
#include "pos_shutdown_page.h"
#include "pos_test.h"

POS_TEST(tier_to_mode_and_texts) {
    POS_EXPECT(pos_power_tier_mode(0) == PosPowerModeLight);
    POS_EXPECT(pos_power_tier_mode(1) == PosPowerModeSoft);
    POS_EXPECT(pos_power_tier_mode(2) == PosPowerModeOff);
    POS_EXPECT(pos_power_tier_mode(3) == PosPowerModeLight);          // unknown -> safe tier
    POS_EXPECT(pos_power_tier_mode(0xFFFFFFFFu) == PosPowerModeLight);
    POS_EXPECT(strcmp(pos_power_mode_tag(PosPowerModeLight), "light") == 0);
    POS_EXPECT(strcmp(pos_power_mode_tag(PosPowerModeSoft), "soft") == 0);
    POS_EXPECT(strcmp(pos_power_mode_tag(PosPowerModeOff), "off") == 0);
    POS_EXPECT(strcmp(pos_power_lock_hint(PosPowerModeLight), "按电源键唤醒") == 0);
    POS_EXPECT(strcmp(pos_power_lock_hint(PosPowerModeSoft), "短按电源键开机") == 0);
    POS_EXPECT(strcmp(pos_power_lock_hint(PosPowerModeOff), "长按电源键开机") == 0);
    POS_EXPECT(pos_power_fallback_notice(PosPowerModeLight) == NULL);
    POS_EXPECT(strcmp(pos_power_fallback_notice(PosPowerModeSoft), "未能进入软睡，已改为浅睡") == 0);
    POS_EXPECT(pos_power_fallback_notice(PosPowerModeOff) != NULL);
}

POS_TEST(auto_off_never) {
    PosAutoOff a;
    pos_auto_off_start(&a, 0);
    POS_EXPECT(pos_auto_off_timeout_ms(&a) == 0);  // no timer
    pos_auto_off_add(&a, 1000u * 60u * 60u * 10u);
    POS_EXPECT(!pos_auto_off_due(&a));
    POS_EXPECT(pos_auto_off_timeout_ms(&a) == 0);
}

POS_TEST(auto_off_budget_minus_pickups) {
    PosAutoOff a;
    pos_auto_off_start(&a, 30);
    POS_EXPECT(pos_auto_off_timeout_ms(&a) == 30u * 60u * 1000u);
    POS_EXPECT(!pos_auto_off_due(&a));
    // Slept 10 min, then a pickup woke it for 5 s: both count.
    pos_auto_off_add(&a, 10u * 60u * 1000u + 5000u);
    POS_EXPECT(pos_auto_off_timeout_ms(&a) == 20u * 60u * 1000u - 5000u);
    POS_EXPECT(!pos_auto_off_due(&a));
    // Second pickup after 19 min 55 s more: exactly used up.
    pos_auto_off_add(&a, 20u * 60u * 1000u - 5000u);
    POS_EXPECT(pos_auto_off_due(&a));
    POS_EXPECT(pos_auto_off_timeout_ms(&a) == 1);  // never 0 while enabled
    // Overshoot does not wrap.
    pos_auto_off_add(&a, 0xFFFFFFFFu);
    POS_EXPECT(pos_auto_off_due(&a));
    POS_EXPECT(pos_auto_off_timeout_ms(&a) == 1);
}

POS_TEST(auto_off_largest_choice) {
    PosAutoOff a;
    pos_auto_off_start(&a, 240);
    POS_EXPECT(pos_auto_off_timeout_ms(&a) == 240u * 60u * 1000u);
    pos_auto_off_start(&a, 100000u);  // capped, no wrap
    POS_EXPECT(pos_auto_off_timeout_ms(&a) == 24u * 60u * 60u * 1000u);
}

POS_TEST(battery_low_once_rearmed_by_charging) {
    PosBattGuard g;
    pos_batt_guard_init(&g);
    POS_EXPECT(pos_batt_low_event(&g, false) == PosBattActNotice);
    POS_EXPECT(pos_batt_low_event(&g, false) == PosBattActNone);   // once per boot
    POS_EXPECT(pos_batt_poll(&g, true, 9, false, true) == PosBattActNone);
    POS_EXPECT(pos_batt_low_event(&g, false) == PosBattActNone);
    // Charger plugged in: re-armed.
    POS_EXPECT(pos_batt_poll(&g, true, 9, true, false) == PosBattActNone);
    POS_EXPECT(pos_batt_low_event(&g, true) == PosBattActNone);    // not while on power
    POS_EXPECT(pos_batt_low_event(&g, false) == PosBattActNotice);
    // An invalid reading does not re-arm.
    POS_EXPECT(pos_batt_poll(&g, false, 0, true, false) == PosBattActNone);
    POS_EXPECT(pos_batt_low_event(&g, false) == PosBattActNone);
}

POS_TEST(battery_critical_only_off_power) {
    PosBattGuard g;
    pos_batt_guard_init(&g);
    POS_EXPECT(pos_batt_critical_event(&g, false) == PosBattActShutdown);
    POS_EXPECT(pos_batt_critical_event(&g, true) == PosBattActNone);
}

POS_TEST(battery_empty_fallback_three_polls) {
    PosBattGuard g;
    pos_batt_guard_init(&g);
    POS_EXPECT(pos_batt_poll(&g, true, 2, false, true) == PosBattActNone);
    POS_EXPECT(pos_batt_poll(&g, true, 1, false, true) == PosBattActNone);
    POS_EXPECT(pos_batt_poll(&g, true, 0, false, true) == PosBattActShutdown);
    // Broken run: 3% resets the count.
    pos_batt_guard_init(&g);
    POS_EXPECT(pos_batt_poll(&g, true, 2, false, true) == PosBattActNone);
    POS_EXPECT(pos_batt_poll(&g, true, 2, false, true) == PosBattActNone);
    POS_EXPECT(pos_batt_poll(&g, true, 3, false, true) == PosBattActNone);
    POS_EXPECT(pos_batt_poll(&g, true, 2, false, true) == PosBattActNone);
    POS_EXPECT(pos_batt_poll(&g, true, 2, false, true) == PosBattActNone);
    POS_EXPECT(pos_batt_poll(&g, true, 2, false, true) == PosBattActShutdown);
    // Invalid reading, charging, or unknown charge state: never, and the run resets.
    pos_batt_guard_init(&g);
    POS_EXPECT(pos_batt_poll(&g, true, 1, false, true) == PosBattActNone);
    POS_EXPECT(pos_batt_poll(&g, true, 1, false, true) == PosBattActNone);
    POS_EXPECT(pos_batt_poll(&g, false, 0, false, false) == PosBattActNone);
    POS_EXPECT(pos_batt_poll(&g, true, 1, false, true) == PosBattActNone);
    for (int i = 0; i < 5; i++) {
        POS_EXPECT(pos_batt_poll(&g, true, 0, true, false) == PosBattActNone);
        POS_EXPECT(pos_batt_poll(&g, true, 0, false, false) == PosBattActNone);
    }
}

POS_TEST(new_shutdown_reasons) {
    POS_EXPECT(strcmp(pos_shutdown_reason_tag(PosShutdownIdle), "idle") == 0);
    POS_EXPECT(strcmp(pos_shutdown_reason_tag(PosShutdownBattery), "battery") == 0);
    POS_EXPECT(strcmp(pos_shutdown_reason_tag(PosShutdownKey), "key") == 0);
    POS_EXPECT(strcmp(pos_shutdown_reason_tag(PosShutdownPmu), "pmu") == 0);
    POS_EXPECT(strcmp(pos_shutdown_hint(PosShutdownIdle), "长按电源键开机") == 0);
    POS_EXPECT(strcmp(pos_shutdown_hint(PosShutdownBattery), "电量耗尽，请充电后开机") == 0);
    POS_EXPECT(pos_shutdown_hint_strong(PosShutdownBattery));
    POS_EXPECT(pos_shutdown_hint_strong(PosShutdownPmu));
    POS_EXPECT(!pos_shutdown_hint_strong(PosShutdownIdle));
    POS_EXPECT(!pos_shutdown_hint_strong(PosShutdownKey));
    POS_EXPECT(strcmp(POS_BATT_TEXT_LOW, "电量低，请尽快充电") == 0);
}

static const PosTestCase k_cases[] = {
    POS_CASE(tier_to_mode_and_texts),
    POS_CASE(auto_off_never),
    POS_CASE(auto_off_budget_minus_pickups),
    POS_CASE(auto_off_largest_choice),
    POS_CASE(battery_low_once_rearmed_by_charging),
    POS_CASE(battery_critical_only_off_power),
    POS_CASE(battery_empty_fallback_three_polls),
    POS_CASE(new_shutdown_reasons),
};

const PosTestSuite pos_svc_suite_power = POS_SUITE("power", k_cases);
