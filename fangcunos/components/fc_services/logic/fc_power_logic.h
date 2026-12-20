/*
 * Power and sleep rules (M3 spec §4): tier mapping, the light-sleep auto power-off
 * budget, the low-battery notice and the empty-battery fallback. Pure logic,
 * host-tested (test_host/fc_power_logic_test.c).
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- Sleep tier (FcSettingSleepTier) ---- */

/// Same values as FcHalSleepMode (checked in fc_power.c).
typedef enum {
    FcPowerModeLight = 0,
    FcPowerModeSoft = 1,
    FcPowerModeOff = 2,
} FcPowerMode;

/// FcSleepTier value -> sleep mode. Anything unknown is Light (the safe tier).
FcPowerMode fc_power_tier_mode(uint32_t tier);
/// Log word for `tier=`: "light", "soft", "off".
const char* fc_power_mode_tag(FcPowerMode mode);
/// Wake hint on the lock page: "按电源键唤醒" / "短按电源键开机" / "长按电源键开机".
const char* fc_power_lock_hint(FcPowerMode mode);
/// Desktop notice after Soft / Off failed and light sleep was used instead.
/// NULL for Light.
const char* fc_power_fallback_notice(FcPowerMode mode);

/* ---- Auto power-off while locked in light sleep ---- */

typedef struct {
    uint32_t budget_ms;   ///< 0: auto power-off is off
    uint32_t used_ms;     ///< locked time so far (sleep and pickup wakes)
} FcAutoOff;

/// Start the budget for one lock. `minutes` = FcSettingAutoOffMin (0 = never).
void fc_auto_off_start(FcAutoOff* a, uint32_t minutes);
/// Timeout for the next fc_hal_power_sleep_timed(): 0 when auto power-off is off,
/// else the time left, at least 1 ms.
uint32_t fc_auto_off_timeout_ms(const FcAutoOff* a);
/// Add locked time (one sleep call plus the pickup wake that followed it).
void fc_auto_off_add(FcAutoOff* a, uint32_t elapsed_ms);
/// True once the whole budget is used.
bool fc_auto_off_due(const FcAutoOff* a);

/* ---- Battery (§4.2) ---- */

typedef enum {
    FcBattActNone = 0,
    FcBattActNotice,      ///< log "battery low pct=<n>", show the low-battery notice
    FcBattActShutdown,    ///< shut down, reason FcShutdownBattery
} FcBattAction;

/// Fallback: this many polls in a row at or below FC_BATT_EMPTY_PCT, not charging.
#define FC_BATT_EMPTY_PCT 2u
#define FC_BATT_EMPTY_POLLS 3u

#define FC_BATT_TEXT_LOW "电量低，请尽快充电"

typedef struct {
    bool low_shown;       ///< the low notice was shown (until the charger comes)
    uint8_t empty_polls;  ///< consecutive fallback polls
} FcBattGuard;

void fc_batt_guard_init(FcBattGuard* g);
/// Periodic battery poll. `on_power`: charging or full. `on_battery`: the PMU says
/// not charging (an unknown charge state is neither). Re-arms the low notice on
/// power, counts the fallback.
FcBattAction fc_batt_poll(FcBattGuard* g, bool valid, uint8_t pct, bool on_power, bool on_battery);
/// PMU BatteryLow event: Notice the first time (none while on power).
FcBattAction fc_batt_low_event(FcBattGuard* g, bool on_power);
/// PMU BatteryCritical event: Shutdown unless on power (then only logged).
FcBattAction fc_batt_critical_event(const FcBattGuard* g, bool on_power);

#ifdef __cplusplus
}
#endif
