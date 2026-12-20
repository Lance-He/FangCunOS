/*
 * Host tests for logic/pos_settings_logic.c (M3 spec §2).
 */
#include <string.h>

#include "pos_settings_logic.h"
#include "pos_test.h"

POS_TEST(every_setting_has_a_valid_default_and_short_key) {
    for (int i = 0; i < (int)PosSettingCount; i++) {
        const PosSettingDef* d = pos_setting_def((PosSettingId)i);
        POS_EXPECT(d != NULL);
        POS_EXPECT(d->nvs_key != NULL && strlen(d->nvs_key) > 0 && strlen(d->nvs_key) <= 15);
        POS_EXPECT(d->allowed_count > 0);
        POS_EXPECT(pos_setting_value_ok((PosSettingId)i, d->def));
        for (int j = 0; j < i; j++) POS_EXPECT(strcmp(pos_setting_def((PosSettingId)j)->nvs_key, d->nvs_key) != 0);
    }
    POS_EXPECT(pos_setting_def(PosSettingCount) == NULL);
    POS_EXPECT(pos_setting_def((PosSettingId)-1) == NULL);
}

POS_TEST(defaults_match_the_spec) {
    POS_EXPECT(pos_setting_def(PosSettingLockTimeoutSec)->def == 300u);
    POS_EXPECT(strcmp(pos_setting_def(PosSettingLockTimeoutSec)->nvs_key, "lock_sec") == 0);  // kept from M2.4
    POS_EXPECT(pos_setting_def(PosSettingSleepTier)->def == PosSleepTierLight);
    POS_EXPECT(pos_setting_def(PosSettingPickupWake)->def == 1u);
    POS_EXPECT(pos_setting_def(PosSettingAutoOffMin)->def == 120u);
    POS_EXPECT(pos_setting_def(PosSettingWifiAuto)->def == 1u);
    POS_EXPECT(pos_setting_def(PosSettingTimeAutoSync)->def == 1u);
    POS_EXPECT(pos_setting_def(PosSettingSound)->def == 1u);
    POS_EXPECT(pos_setting_def(PosSettingKeyClick)->def == 0u);
    POS_EXPECT(pos_setting_def(PosSettingBootTune)->def == PosTuneOriginal);
    POS_EXPECT(pos_setting_def(PosSettingShutdownTune)->def == PosTuneOriginal);
    POS_EXPECT(pos_setting_def(PosSettingLink)->def == 0u);   // M4: PicoLink off by default
    POS_EXPECT(strcmp(pos_setting_def(PosSettingLink)->nvs_key, "link") == 0);
    POS_EXPECT(pos_setting_def(PosSettingSleepAfterSec)->def == 300u);  // M4: sleep 5 min after the lock
    POS_EXPECT(strcmp(pos_setting_def(PosSettingSleepAfterSec)->nvs_key, "sleep_after") == 0);
    for (uint32_t v = 0; v < PosTuneCount; v++) POS_EXPECT(pos_setting_value_ok(PosSettingBootTune, v));
    POS_EXPECT(!pos_setting_value_ok(PosSettingBootTune, PosTuneCount));
}

POS_TEST(values_outside_the_list_are_rejected) {
    POS_EXPECT(pos_setting_value_ok(PosSettingLockTimeoutSec, 0u));
    POS_EXPECT(pos_setting_value_ok(PosSettingLockTimeoutSec, 600u));
    POS_EXPECT(!pos_setting_value_ok(PosSettingLockTimeoutSec, 120u));
    POS_EXPECT(pos_setting_value_ok(PosSettingSleepTier, PosSleepTierOff));
    POS_EXPECT(!pos_setting_value_ok(PosSettingSleepTier, 3u));
    POS_EXPECT(!pos_setting_value_ok(PosSettingPickupWake, 2u));
    POS_EXPECT(!pos_setting_value_ok(PosSettingAutoOffMin, 15u));
    POS_EXPECT(!pos_setting_value_ok(PosSettingCount, 0u));
    POS_EXPECT(pos_setting_value_ok(PosSettingLink, 1u));
    POS_EXPECT(!pos_setting_value_ok(PosSettingLink, 2u));
    {
        static const uint32_t ok[] = { 0u, 60u, 300u, 600u, 1800u };
        for (size_t i = 0; i < sizeof ok / sizeof ok[0]; i++) POS_EXPECT(pos_setting_value_ok(PosSettingSleepAfterSec, ok[i]));
        POS_EXPECT(!pos_setting_value_ok(PosSettingSleepAfterSec, 30u));
        POS_EXPECT(!pos_setting_value_ok(PosSettingSleepAfterSec, 3600u));
        POS_EXPECT_EQ_INT(pos_setting_def(PosSettingSleepAfterSec)->allowed_count, 5);
    }
}

static const PosTestCase k_cases[] = {
    POS_CASE(every_setting_has_a_valid_default_and_short_key),
    POS_CASE(defaults_match_the_spec),
    POS_CASE(values_outside_the_list_are_rejected),
};

const PosTestSuite pos_svc_suite_settings = POS_SUITE("settings", k_cases);
