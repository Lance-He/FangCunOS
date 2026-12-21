/*
 * Settings table (M3 spec §2). Pure: no NVS, no ESP-IDF.
 */
#include "fc_settings_logic.h"

#include <stddef.h>

static const uint32_t k_lock_sec[] = { 30u, 60u, 180u, 300u, 600u, 0u };
static const uint32_t k_tier[] = { FcSleepTierLight, FcSleepTierSoft, FcSleepTierOff };
static const uint32_t k_bool[] = { 1u, 0u };
static const uint32_t k_auto_off_min[] = { 0u, 30u, 60u, 120u, 240u };
static const uint32_t k_tune[] = { FcTuneOriginal, FcTuneOdeToJoy, FcTuneFurElise, FcTuneGrandeValse, FcTuneNone };
static const uint32_t k_off_on[] = { 0u, 1u };
static const uint32_t k_sleep_after_sec[] = { 0u, 60u, 300u, 600u, 1800u };
static const uint32_t k_page_style[] = { 0u, 1u, 2u };
static const uint32_t k_clear_every[] = { 7u, 14u, 30u, 0u };

#define DEF(key, def, list) { key, def, list, (int)(sizeof(list) / sizeof(list[0])) }

static const FcSettingDef k_defs[FcSettingCount] = {
    [FcSettingLockTimeoutSec] = DEF("lock_sec", 300u, k_lock_sec),
    [FcSettingSleepTier] = DEF("tier", FcSleepTierLight, k_tier),
    [FcSettingPickupWake] = DEF("pickup", 1u, k_bool),
    [FcSettingAutoOffMin] = DEF("auto_off", 120u, k_auto_off_min),
    [FcSettingWifiAuto] = DEF("wifi_auto", 1u, k_bool),
    [FcSettingTimeAutoSync] = DEF("ntp_auto", 1u, k_bool),
    [FcSettingSound] = DEF("sound", 1u, k_bool),
    [FcSettingKeyClick] = DEF("key_click", 0u, k_off_on),
    [FcSettingBootTune] = DEF("boot_tune", FcTuneOriginal, k_tune),
    [FcSettingShutdownTune] = DEF("off_tune", FcTuneOriginal, k_tune),
    [FcSettingLink] = DEF("link", 0u, k_off_on),  // M4: FCLink, off until the user turns it on
    // M4 (2026-12-20): a lock keeps Wi-Fi; this long after it the device sleeps.
    [FcSettingSleepAfterSec] = DEF("sleep_after", 300u, k_sleep_after_sec),
    // 0.6.5 display: official page tables / modes and the official GC16 interval (APP_GC16_EVERY).
    [FcSettingPageStyle] = DEF("page_style", 0u, k_page_style),
    [FcSettingClearEvery] = DEF("gc16_every", 14u, k_clear_every),
};

const FcSettingDef* fc_setting_def(FcSettingId id) {
    if ((int)id < 0 || (int)id >= (int)FcSettingCount) return NULL;
    return &k_defs[id];
}

bool fc_setting_value_ok(FcSettingId id, uint32_t value) {
    const FcSettingDef* d = fc_setting_def(id);
    if (d == NULL) return false;
    for (int i = 0; i < d->allowed_count; i++) {
        if (d->allowed[i] == value) return true;
    }
    return false;
}
