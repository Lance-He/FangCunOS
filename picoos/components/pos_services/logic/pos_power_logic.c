/*
 * Power and sleep rules (M3 spec §4). See pos_power_logic.h.
 */
#include "pos_power_logic.h"

#include <stddef.h>

PosPowerMode pos_power_tier_mode(uint32_t tier) {
    switch (tier) {
        case 1: return PosPowerModeSoft;
        case 2: return PosPowerModeOff;
        default: return PosPowerModeLight;
    }
}

const char* pos_power_mode_tag(PosPowerMode mode) {
    switch (mode) {
        case PosPowerModeSoft: return "soft";
        case PosPowerModeOff: return "off";
        default: return "light";
    }
}

const char* pos_power_lock_hint(PosPowerMode mode) {
    switch (mode) {
        case PosPowerModeSoft: return "短按电源键开机";
        case PosPowerModeOff: return "长按电源键开机";
        default: return "按电源键唤醒";
    }
}

const char* pos_power_fallback_notice(PosPowerMode mode) {
    switch (mode) {
        case PosPowerModeSoft: return "未能进入软睡，已改为浅睡";
        case PosPowerModeOff: return "未能关机，已改为浅睡";
        default: return NULL;
    }
}

void pos_auto_off_start(PosAutoOff* a, uint32_t minutes) {
    if (a == NULL) return;
    // 240 min is the largest choice; a 24 h cap keeps minutes * 60000 far below 2^32.
    if (minutes > 24u * 60u) minutes = 24u * 60u;
    a->budget_ms = minutes * 60u * 1000u;
    a->used_ms = 0;
}

uint32_t pos_auto_off_timeout_ms(const PosAutoOff* a) {
    if (a == NULL || a->budget_ms == 0) return 0;
    if (a->used_ms >= a->budget_ms) return 1;
    return a->budget_ms - a->used_ms;
}

void pos_auto_off_add(PosAutoOff* a, uint32_t elapsed_ms) {
    if (a == NULL || a->budget_ms == 0) return;
    const uint32_t left = a->budget_ms - (a->used_ms < a->budget_ms ? a->used_ms : a->budget_ms);
    a->used_ms += elapsed_ms < left ? elapsed_ms : left;
}

bool pos_auto_off_due(const PosAutoOff* a) { return a != NULL && a->budget_ms > 0 && a->used_ms >= a->budget_ms; }

void pos_batt_guard_init(PosBattGuard* g) {
    if (g == NULL) return;
    g->low_shown = false;
    g->empty_polls = 0;
}

PosBattAction pos_batt_poll(PosBattGuard* g, bool valid, uint8_t pct, bool on_power, bool on_battery) {
    if (g == NULL) return PosBattActNone;
    if (valid && on_power) {
        g->low_shown = false;  // charged: the next low event shows the notice again
        g->empty_polls = 0;
        return PosBattActNone;
    }
    if (valid && on_battery && pct <= POS_BATT_EMPTY_PCT) {
        if (g->empty_polls < POS_BATT_EMPTY_POLLS) g->empty_polls++;
        return g->empty_polls >= POS_BATT_EMPTY_POLLS ? PosBattActShutdown : PosBattActNone;
    }
    g->empty_polls = 0;
    return PosBattActNone;
}

PosBattAction pos_batt_low_event(PosBattGuard* g, bool on_power) {
    if (g == NULL || on_power || g->low_shown) return PosBattActNone;
    g->low_shown = true;
    return PosBattActNotice;
}

PosBattAction pos_batt_critical_event(const PosBattGuard* g, bool on_power) {
    (void)g;
    return on_power ? PosBattActNone : PosBattActShutdown;
}
