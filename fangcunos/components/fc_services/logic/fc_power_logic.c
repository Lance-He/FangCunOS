/*
 * Power and sleep rules (M3 spec §4). See fc_power_logic.h.
 */
#include "fc_power_logic.h"

#include <stddef.h>

FcPowerMode fc_power_tier_mode(uint32_t tier) {
    switch (tier) {
        case 1: return FcPowerModeSoft;
        case 2: return FcPowerModeOff;
        default: return FcPowerModeLight;
    }
}

const char* fc_power_mode_tag(FcPowerMode mode) {
    switch (mode) {
        case FcPowerModeSoft: return "soft";
        case FcPowerModeOff: return "off";
        default: return "light";
    }
}

const char* fc_power_lock_hint(FcPowerMode mode) {
    switch (mode) {
        case FcPowerModeSoft: return "短按电源键开机";
        case FcPowerModeOff: return "长按电源键开机";
        default: return "按电源键唤醒";
    }
}

const char* fc_power_fallback_notice(FcPowerMode mode) {
    switch (mode) {
        case FcPowerModeSoft: return "未能进入软睡，已改为浅睡";
        case FcPowerModeOff: return "未能关机，已改为浅睡";
        default: return NULL;
    }
}

void fc_auto_off_start(FcAutoOff* a, uint32_t minutes) {
    if (a == NULL) return;
    // 240 min is the largest choice; a 24 h cap keeps minutes * 60000 far below 2^32.
    if (minutes > 24u * 60u) minutes = 24u * 60u;
    a->budget_ms = minutes * 60u * 1000u;
    a->used_ms = 0;
}

uint32_t fc_auto_off_timeout_ms(const FcAutoOff* a) {
    if (a == NULL || a->budget_ms == 0) return 0;
    if (a->used_ms >= a->budget_ms) return 1;
    return a->budget_ms - a->used_ms;
}

void fc_auto_off_add(FcAutoOff* a, uint32_t elapsed_ms) {
    if (a == NULL || a->budget_ms == 0) return;
    const uint32_t left = a->budget_ms - (a->used_ms < a->budget_ms ? a->used_ms : a->budget_ms);
    a->used_ms += elapsed_ms < left ? elapsed_ms : left;
}

bool fc_auto_off_due(const FcAutoOff* a) { return a != NULL && a->budget_ms > 0 && a->used_ms >= a->budget_ms; }

void fc_batt_guard_init(FcBattGuard* g) {
    if (g == NULL) return;
    g->low_shown = false;
    g->empty_polls = 0;
}

FcBattAction fc_batt_poll(FcBattGuard* g, bool valid, uint8_t pct, bool on_power, bool on_battery) {
    if (g == NULL) return FcBattActNone;
    if (valid && on_power) {
        g->low_shown = false;  // charged: the next low event shows the notice again
        g->empty_polls = 0;
        return FcBattActNone;
    }
    if (valid && on_battery && pct <= FC_BATT_EMPTY_PCT) {
        if (g->empty_polls < FC_BATT_EMPTY_POLLS) g->empty_polls++;
        return g->empty_polls >= FC_BATT_EMPTY_POLLS ? FcBattActShutdown : FcBattActNone;
    }
    g->empty_polls = 0;
    return FcBattActNone;
}

FcBattAction fc_batt_low_event(FcBattGuard* g, bool on_power) {
    if (g == NULL || on_power || g->low_shown) return FcBattActNone;
    g->low_shown = true;
    return FcBattActNotice;
}

FcBattAction fc_batt_critical_event(const FcBattGuard* g, bool on_power) {
    (void)g;
    return on_power ? FcBattActNone : FcBattActShutdown;
}
