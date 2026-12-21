/*
 * Host tests for logic/fc_settings_logic.c (M3 spec §2).
 */
#include <string.h>

#include "fc_settings_logic.h"
#include "fc_test.h"

FC_TEST(every_setting_has_a_valid_default_and_short_key) {
    for (int i = 0; i < (int)FcSettingCount; i++) {
        const FcSettingDef* d = fc_setting_def((FcSettingId)i);
        FC_EXPECT(d != NULL);
        FC_EXPECT(d->nvs_key != NULL && strlen(d->nvs_key) > 0 && strlen(d->nvs_key) <= 15);
        FC_EXPECT(d->allowed_count > 0);
        FC_EXPECT(fc_setting_value_ok((FcSettingId)i, d->def));
        for (int j = 0; j < i; j++) FC_EXPECT(strcmp(fc_setting_def((FcSettingId)j)->nvs_key, d->nvs_key) != 0);
    }
    FC_EXPECT(fc_setting_def(FcSettingCount) == NULL);
    FC_EXPECT(fc_setting_def((FcSettingId)-1) == NULL);
}

FC_TEST(defaults_match_the_spec) {
    FC_EXPECT(fc_setting_def(FcSettingLockTimeoutSec)->def == 300u);
    FC_EXPECT(strcmp(fc_setting_def(FcSettingLockTimeoutSec)->nvs_key, "lock_sec") == 0);  // kept from M2.4
    FC_EXPECT(fc_setting_def(FcSettingSleepTier)->def == FcSleepTierLight);
    FC_EXPECT(fc_setting_def(FcSettingPickupWake)->def == 1u);
    FC_EXPECT(fc_setting_def(FcSettingAutoOffMin)->def == 120u);
    FC_EXPECT(fc_setting_def(FcSettingWifiAuto)->def == 1u);
    FC_EXPECT(fc_setting_def(FcSettingTimeAutoSync)->def == 1u);
    FC_EXPECT(fc_setting_def(FcSettingSound)->def == 1u);
    FC_EXPECT(fc_setting_def(FcSettingKeyClick)->def == 0u);
    FC_EXPECT(fc_setting_def(FcSettingBootTune)->def == FcTuneOriginal);
    FC_EXPECT(fc_setting_def(FcSettingShutdownTune)->def == FcTuneOriginal);
    FC_EXPECT(fc_setting_def(FcSettingLink)->def == 0u);   // M4: FCLink off by default
    FC_EXPECT(strcmp(fc_setting_def(FcSettingLink)->nvs_key, "link") == 0);
    FC_EXPECT(fc_setting_def(FcSettingSleepAfterSec)->def == 300u);  // M4: sleep 5 min after the lock
    FC_EXPECT(strcmp(fc_setting_def(FcSettingSleepAfterSec)->nvs_key, "sleep_after") == 0);
    // 0.6.5 display: defaults keep the old behaviour (16 grays, GC16 every 14).
    FC_EXPECT(fc_setting_def(FcSettingPageStyle)->def == 0u);
    FC_EXPECT(fc_setting_def(FcSettingClearEvery)->def == 14u);
    FC_EXPECT(fc_setting_value_ok(FcSettingPageStyle, 2u) && !fc_setting_value_ok(FcSettingPageStyle, 3u));
    FC_EXPECT(fc_setting_value_ok(FcSettingClearEvery, 0u) && !fc_setting_value_ok(FcSettingClearEvery, 1u));
    for (uint32_t v = 0; v < FcTuneCount; v++) FC_EXPECT(fc_setting_value_ok(FcSettingBootTune, v));
    FC_EXPECT(!fc_setting_value_ok(FcSettingBootTune, FcTuneCount));
}

FC_TEST(values_outside_the_list_are_rejected) {
    FC_EXPECT(fc_setting_value_ok(FcSettingLockTimeoutSec, 0u));
    FC_EXPECT(fc_setting_value_ok(FcSettingLockTimeoutSec, 600u));
    FC_EXPECT(!fc_setting_value_ok(FcSettingLockTimeoutSec, 120u));
    FC_EXPECT(fc_setting_value_ok(FcSettingSleepTier, FcSleepTierOff));
    FC_EXPECT(!fc_setting_value_ok(FcSettingSleepTier, 3u));
    FC_EXPECT(!fc_setting_value_ok(FcSettingPickupWake, 2u));
    FC_EXPECT(!fc_setting_value_ok(FcSettingAutoOffMin, 15u));
    FC_EXPECT(!fc_setting_value_ok(FcSettingCount, 0u));
    FC_EXPECT(fc_setting_value_ok(FcSettingLink, 1u));
    FC_EXPECT(!fc_setting_value_ok(FcSettingLink, 2u));
    {
        static const uint32_t ok[] = { 0u, 60u, 300u, 600u, 1800u };
        for (size_t i = 0; i < sizeof ok / sizeof ok[0]; i++) FC_EXPECT(fc_setting_value_ok(FcSettingSleepAfterSec, ok[i]));
        FC_EXPECT(!fc_setting_value_ok(FcSettingSleepAfterSec, 30u));
        FC_EXPECT(!fc_setting_value_ok(FcSettingSleepAfterSec, 3600u));
        FC_EXPECT_EQ_INT(fc_setting_def(FcSettingSleepAfterSec)->allowed_count, 5);
    }
}

static const FcTestCase k_cases[] = {
    FC_CASE(every_setting_has_a_valid_default_and_short_key),
    FC_CASE(defaults_match_the_spec),
    FC_CASE(values_outside_the_list_are_rejected),
};

const FcTestSuite fc_svc_suite_settings = FC_SUITE("settings", k_cases);
