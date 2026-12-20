/*
 * Host tests for logic/fc_power_logic.c (M3 spec §4.3): tier mapping, auto
 * power-off budget with pickup wakes, low-battery notice state machine, the
 * empty-battery fallback count, and the new shutdown reasons' texts and tags.
 */
#include <string.h>

#include "fc_power_logic.h"
#include "fc_shutdown_page.h"
#include "fc_test.h"

FC_TEST(tier_to_mode_and_texts) {
    FC_EXPECT(fc_power_tier_mode(0) == FcPowerModeLight);
    FC_EXPECT(fc_power_tier_mode(1) == FcPowerModeSoft);
    FC_EXPECT(fc_power_tier_mode(2) == FcPowerModeOff);
    FC_EXPECT(fc_power_tier_mode(3) == FcPowerModeLight);          // unknown -> safe tier
    FC_EXPECT(fc_power_tier_mode(0xFFFFFFFFu) == FcPowerModeLight);
    FC_EXPECT(strcmp(fc_power_mode_tag(FcPowerModeLight), "light") == 0);
    FC_EXPECT(strcmp(fc_power_mode_tag(FcPowerModeSoft), "soft") == 0);
    FC_EXPECT(strcmp(fc_power_mode_tag(FcPowerModeOff), "off") == 0);
    FC_EXPECT(strcmp(fc_power_lock_hint(FcPowerModeLight), "按电源键唤醒") == 0);
    FC_EXPECT(strcmp(fc_power_lock_hint(FcPowerModeSoft), "短按电源键开机") == 0);
    FC_EXPECT(strcmp(fc_power_lock_hint(FcPowerModeOff), "长按电源键开机") == 0);
    FC_EXPECT(fc_power_fallback_notice(FcPowerModeLight) == NULL);
    FC_EXPECT(strcmp(fc_power_fallback_notice(FcPowerModeSoft), "未能进入软睡，已改为浅睡") == 0);
    FC_EXPECT(fc_power_fallback_notice(FcPowerModeOff) != NULL);
}

FC_TEST(auto_off_never) {
    FcAutoOff a;
    fc_auto_off_start(&a, 0);
    FC_EXPECT(fc_auto_off_timeout_ms(&a) == 0);  // no timer
    fc_auto_off_add(&a, 1000u * 60u * 60u * 10u);
    FC_EXPECT(!fc_auto_off_due(&a));
    FC_EXPECT(fc_auto_off_timeout_ms(&a) == 0);
}

FC_TEST(auto_off_budget_minus_pickups) {
    FcAutoOff a;
    fc_auto_off_start(&a, 30);
    FC_EXPECT(fc_auto_off_timeout_ms(&a) == 30u * 60u * 1000u);
    FC_EXPECT(!fc_auto_off_due(&a));
    // Slept 10 min, then a pickup woke it for 5 s: both count.
    fc_auto_off_add(&a, 10u * 60u * 1000u + 5000u);
    FC_EXPECT(fc_auto_off_timeout_ms(&a) == 20u * 60u * 1000u - 5000u);
    FC_EXPECT(!fc_auto_off_due(&a));
    // Second pickup after 19 min 55 s more: exactly used up.
    fc_auto_off_add(&a, 20u * 60u * 1000u - 5000u);
    FC_EXPECT(fc_auto_off_due(&a));
    FC_EXPECT(fc_auto_off_timeout_ms(&a) == 1);  // never 0 while enabled
    // Overshoot does not wrap.
    fc_auto_off_add(&a, 0xFFFFFFFFu);
    FC_EXPECT(fc_auto_off_due(&a));
    FC_EXPECT(fc_auto_off_timeout_ms(&a) == 1);
}

FC_TEST(auto_off_largest_choice) {
    FcAutoOff a;
    fc_auto_off_start(&a, 240);
    FC_EXPECT(fc_auto_off_timeout_ms(&a) == 240u * 60u * 1000u);
    fc_auto_off_start(&a, 100000u);  // capped, no wrap
    FC_EXPECT(fc_auto_off_timeout_ms(&a) == 24u * 60u * 60u * 1000u);
}

FC_TEST(battery_low_once_rearmed_by_charging) {
    FcBattGuard g;
    fc_batt_guard_init(&g);
    FC_EXPECT(fc_batt_low_event(&g, false) == FcBattActNotice);
    FC_EXPECT(fc_batt_low_event(&g, false) == FcBattActNone);   // once per boot
    FC_EXPECT(fc_batt_poll(&g, true, 9, false, true) == FcBattActNone);
    FC_EXPECT(fc_batt_low_event(&g, false) == FcBattActNone);
    // Charger plugged in: re-armed.
    FC_EXPECT(fc_batt_poll(&g, true, 9, true, false) == FcBattActNone);
    FC_EXPECT(fc_batt_low_event(&g, true) == FcBattActNone);    // not while on power
    FC_EXPECT(fc_batt_low_event(&g, false) == FcBattActNotice);
    // An invalid reading does not re-arm.
    FC_EXPECT(fc_batt_poll(&g, false, 0, true, false) == FcBattActNone);
    FC_EXPECT(fc_batt_low_event(&g, false) == FcBattActNone);
}

FC_TEST(battery_critical_only_off_power) {
    FcBattGuard g;
    fc_batt_guard_init(&g);
    FC_EXPECT(fc_batt_critical_event(&g, false) == FcBattActShutdown);
    FC_EXPECT(fc_batt_critical_event(&g, true) == FcBattActNone);
}

FC_TEST(battery_empty_fallback_three_polls) {
    FcBattGuard g;
    fc_batt_guard_init(&g);
    FC_EXPECT(fc_batt_poll(&g, true, 2, false, true) == FcBattActNone);
    FC_EXPECT(fc_batt_poll(&g, true, 1, false, true) == FcBattActNone);
    FC_EXPECT(fc_batt_poll(&g, true, 0, false, true) == FcBattActShutdown);
    // Broken run: 3% resets the count.
    fc_batt_guard_init(&g);
    FC_EXPECT(fc_batt_poll(&g, true, 2, false, true) == FcBattActNone);
    FC_EXPECT(fc_batt_poll(&g, true, 2, false, true) == FcBattActNone);
    FC_EXPECT(fc_batt_poll(&g, true, 3, false, true) == FcBattActNone);
    FC_EXPECT(fc_batt_poll(&g, true, 2, false, true) == FcBattActNone);
    FC_EXPECT(fc_batt_poll(&g, true, 2, false, true) == FcBattActNone);
    FC_EXPECT(fc_batt_poll(&g, true, 2, false, true) == FcBattActShutdown);
    // Invalid reading, charging, or unknown charge state: never, and the run resets.
    fc_batt_guard_init(&g);
    FC_EXPECT(fc_batt_poll(&g, true, 1, false, true) == FcBattActNone);
    FC_EXPECT(fc_batt_poll(&g, true, 1, false, true) == FcBattActNone);
    FC_EXPECT(fc_batt_poll(&g, false, 0, false, false) == FcBattActNone);
    FC_EXPECT(fc_batt_poll(&g, true, 1, false, true) == FcBattActNone);
    for (int i = 0; i < 5; i++) {
        FC_EXPECT(fc_batt_poll(&g, true, 0, true, false) == FcBattActNone);
        FC_EXPECT(fc_batt_poll(&g, true, 0, false, false) == FcBattActNone);
    }
}

FC_TEST(new_shutdown_reasons) {
    FC_EXPECT(strcmp(fc_shutdown_reason_tag(FcShutdownIdle), "idle") == 0);
    FC_EXPECT(strcmp(fc_shutdown_reason_tag(FcShutdownBattery), "battery") == 0);
    FC_EXPECT(strcmp(fc_shutdown_reason_tag(FcShutdownKey), "key") == 0);
    FC_EXPECT(strcmp(fc_shutdown_reason_tag(FcShutdownPmu), "pmu") == 0);
    FC_EXPECT(strcmp(fc_shutdown_hint(FcShutdownIdle), "长按电源键开机") == 0);
    FC_EXPECT(strcmp(fc_shutdown_hint(FcShutdownBattery), "电量耗尽，请充电后开机") == 0);
    FC_EXPECT(fc_shutdown_hint_strong(FcShutdownBattery));
    FC_EXPECT(fc_shutdown_hint_strong(FcShutdownPmu));
    FC_EXPECT(!fc_shutdown_hint_strong(FcShutdownIdle));
    FC_EXPECT(!fc_shutdown_hint_strong(FcShutdownKey));
    FC_EXPECT(strcmp(FC_BATT_TEXT_LOW, "电量低，请尽快充电") == 0);
}

static const FcTestCase k_cases[] = {
    FC_CASE(tier_to_mode_and_texts),
    FC_CASE(auto_off_never),
    FC_CASE(auto_off_budget_minus_pickups),
    FC_CASE(auto_off_largest_choice),
    FC_CASE(battery_low_once_rearmed_by_charging),
    FC_CASE(battery_critical_only_off_power),
    FC_CASE(battery_empty_fallback_three_polls),
    FC_CASE(new_shutdown_reasons),
};

const FcTestSuite fc_svc_suite_power = FC_SUITE("power", k_cases);
