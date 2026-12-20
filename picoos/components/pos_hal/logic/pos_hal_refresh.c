/*
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 *
 * ported from read_pico_firmware @ 6a247cc, main/display.c (hl_update() counting,
 * rails_keepalive(), rails_idle_check())
 */
#include "pos_hal_refresh.h"

#include <stddef.h>

void pos_hal_refresh_reset(PosHalRefreshCounter* counter) {
    if (counter != NULL) counter->soft_count = 0;
}

// Official rule: the follow waveform has only a DU table and neither counts nor
// promotes; a GC16 resets the count; after GC16_EVERY soft updates the current one
// is promoted (same area and framebuffer, only the mode changes, so content is not
// lost; full-pixel so unchanged pixels also run the LUT and the gray floor clears).
bool pos_hal_refresh_note(PosHalRefreshCounter* counter, PosHalUpdateKind kind) {
    if (counter == NULL) return false;
    switch (kind) {
        case PosHalUpdateFollow:
            return false;
        case PosHalUpdateGc16:
            counter->soft_count = 0;
            return false;
        case PosHalUpdateSoft:
        default:
            if (POS_HAL_REFRESH_GC16_EVERY > 0 && ++counter->soft_count >= POS_HAL_REFRESH_GC16_EVERY) {
                counter->soft_count = 0;
                return true;
            }
            return false;
    }
}

void pos_hal_rails_keepalive(PosHalRailsTimer* timer, int64_t now_ms) {
    if (timer == NULL) return;
    timer->armed = true;
    timer->deadline_ms = now_ms + POS_HAL_RAILS_IDLE_TIMEOUT_MS;
}

void pos_hal_rails_disarm(PosHalRailsTimer* timer) {
    if (timer == NULL) return;
    timer->armed = false;
    timer->deadline_ms = 0;
}

bool pos_hal_rails_expired(const PosHalRailsTimer* timer, int64_t now_ms) {
    return timer != NULL && timer->armed && now_ms >= timer->deadline_ms;
}

int64_t pos_hal_rails_wait_ms(const PosHalRailsTimer* timer, int64_t now_ms) {
    if (timer == NULL || !timer->armed) return -1;
    const int64_t left = timer->deadline_ms - now_ms;
    return left > 0 ? left : 0;
}
