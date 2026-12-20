/*
 * Power and sleep rules (M3 spec §4): tier mapping, the light-sleep auto power-off
 * budget, the low-battery notice and the empty-battery fallback. Pure logic,
 * host-tested (test_host/pos_power_logic_test.c).
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- Sleep tier (PosSettingSleepTier) ---- */

/// Same values as PosHalSleepMode (checked in pos_power.c).
typedef enum {
    PosPowerModeLight = 0,
    PosPowerModeSoft = 1,
    PosPowerModeOff = 2,
} PosPowerMode;

/// PosSleepTier value -> sleep mode. Anything unknown is Light (the safe tier).
PosPowerMode pos_power_tier_mode(uint32_t tier);
/// Log word for `tier=`: "light", "soft", "off".
const char* pos_power_mode_tag(PosPowerMode mode);
/// Wake hint on the lock page: "按电源键唤醒" / "短按电源键开机" / "长按电源键开机".
const char* pos_power_lock_hint(PosPowerMode mode);
/// Desktop notice after Soft / Off failed and light sleep was used instead.
/// NULL for Light.
const char* pos_power_fallback_notice(PosPowerMode mode);

/* ---- Auto power-off while locked in light sleep ---- */

typedef struct {
    uint32_t budget_ms;   ///< 0: auto power-off is off
    uint32_t used_ms;     ///< locked time so far (sleep and pickup wakes)
} PosAutoOff;

/// Start the budget for one lock. `minutes` = PosSettingAutoOffMin (0 = never).
void pos_auto_off_start(PosAutoOff* a, uint32_t minutes);
/// Timeout for the next pos_hal_power_sleep_timed(): 0 when auto power-off is off,
/// else the time left, at least 1 ms.
uint32_t pos_auto_off_timeout_ms(const PosAutoOff* a);
/// Add locked time (one sleep call plus the pickup wake that followed it).
void pos_auto_off_add(PosAutoOff* a, uint32_t elapsed_ms);
/// True once the whole budget is used.
bool pos_auto_off_due(const PosAutoOff* a);

/* ---- Battery (§4.2) ---- */

typedef enum {
    PosBattActNone = 0,
    PosBattActNotice,      ///< log "battery low pct=<n>", show the low-battery notice
    PosBattActShutdown,    ///< shut down, reason PosShutdownBattery
} PosBattAction;

/// Fallback: this many polls in a row at or below POS_BATT_EMPTY_PCT, not charging.
#define POS_BATT_EMPTY_PCT 2u
#define POS_BATT_EMPTY_POLLS 3u

#define POS_BATT_TEXT_LOW "电量低，请尽快充电"

typedef struct {
    bool low_shown;       ///< the low notice was shown (until the charger comes)
    uint8_t empty_polls;  ///< consecutive fallback polls
} PosBattGuard;

void pos_batt_guard_init(PosBattGuard* g);
/// Periodic battery poll. `on_power`: charging or full. `on_battery`: the PMU says
/// not charging (an unknown charge state is neither). Re-arms the low notice on
/// power, counts the fallback.
PosBattAction pos_batt_poll(PosBattGuard* g, bool valid, uint8_t pct, bool on_power, bool on_battery);
/// PMU BatteryLow event: Notice the first time (none while on power).
PosBattAction pos_batt_low_event(PosBattGuard* g, bool on_power);
/// PMU BatteryCritical event: Shutdown unless on power (then only logged).
PosBattAction pos_batt_critical_event(const PosBattGuard* g, bool on_power);

#ifdef __cplusplus
}
#endif
