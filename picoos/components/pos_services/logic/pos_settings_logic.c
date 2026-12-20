/*
 * Settings table (M3 spec §2). Pure: no NVS, no ESP-IDF.
 */
#include "pos_settings_logic.h"

#include <stddef.h>

static const uint32_t k_lock_sec[] = { 30u, 60u, 180u, 300u, 600u, 0u };
static const uint32_t k_tier[] = { PosSleepTierLight, PosSleepTierSoft, PosSleepTierOff };
static const uint32_t k_bool[] = { 1u, 0u };
static const uint32_t k_auto_off_min[] = { 0u, 30u, 60u, 120u, 240u };
static const uint32_t k_tune[] = { PosTuneOriginal, PosTuneOdeToJoy, PosTuneFurElise, PosTuneGrandeValse, PosTuneNone };
static const uint32_t k_off_on[] = { 0u, 1u };
static const uint32_t k_sleep_after_sec[] = { 0u, 60u, 300u, 600u, 1800u };

#define DEF(key, def, list) { key, def, list, (int)(sizeof(list) / sizeof(list[0])) }

static const PosSettingDef k_defs[PosSettingCount] = {
    [PosSettingLockTimeoutSec] = DEF("lock_sec", 300u, k_lock_sec),
    [PosSettingSleepTier] = DEF("tier", PosSleepTierLight, k_tier),
    [PosSettingPickupWake] = DEF("pickup", 1u, k_bool),
    [PosSettingAutoOffMin] = DEF("auto_off", 120u, k_auto_off_min),
    [PosSettingWifiAuto] = DEF("wifi_auto", 1u, k_bool),
    [PosSettingTimeAutoSync] = DEF("ntp_auto", 1u, k_bool),
    [PosSettingSound] = DEF("sound", 1u, k_bool),
    [PosSettingKeyClick] = DEF("key_click", 0u, k_off_on),
    [PosSettingBootTune] = DEF("boot_tune", PosTuneOriginal, k_tune),
    [PosSettingShutdownTune] = DEF("off_tune", PosTuneOriginal, k_tune),
    [PosSettingLink] = DEF("link", 0u, k_off_on),  // M4: PicoLink, off until the user turns it on
    // M4 (2026-12-20): a lock keeps Wi-Fi; this long after it the device sleeps.
    [PosSettingSleepAfterSec] = DEF("sleep_after", 300u, k_sleep_after_sec),
};

const PosSettingDef* pos_setting_def(PosSettingId id) {
    if ((int)id < 0 || (int)id >= (int)PosSettingCount) return NULL;
    return &k_defs[id];
}

bool pos_setting_value_ok(PosSettingId id, uint32_t value) {
    const PosSettingDef* d = pos_setting_def(id);
    if (d == NULL) return false;
    for (int i = 0; i < d->allowed_count; i++) {
        if (d->allowed[i] == value) return true;
    }
    return false;
}
