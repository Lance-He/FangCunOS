/*
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 *
 * ported from read_pico_firmware @ 6a247cc, main/display.c (hl_update() counting,
 * rails_keepalive(), rails_idle_check())
 */
#include "fc_hal_refresh.h"

#include <stddef.h>

void fc_hal_refresh_reset(FcHalRefreshCounter* counter) {
    if (counter != NULL) counter->soft_count = 0;
}

// Official rule: the follow waveform has only a DU table and neither counts nor
// promotes; a GC16 resets the count; after GC16_EVERY soft updates the current one
// is promoted (same area and framebuffer, only the mode changes, so content is not
// lost; full-pixel so unchanged pixels also run the LUT and the gray floor clears).
bool fc_hal_refresh_note(FcHalRefreshCounter* counter, FcHalUpdateKind kind) {
    return fc_hal_refresh_note_every(counter, kind, FC_HAL_REFRESH_GC16_EVERY);
}

bool fc_hal_refresh_note_every(FcHalRefreshCounter* counter, FcHalUpdateKind kind, int every) {
    if (counter == NULL) return false;
    switch (kind) {
        case FcHalUpdateFollow:
            return false;
        case FcHalUpdateGc16:
            counter->soft_count = 0;
            return false;
        case FcHalUpdateSoft:
        default:
            if (every > 0 && ++counter->soft_count >= every) {
                counter->soft_count = 0;
                return true;
            }
            return false;
    }
}

void fc_hal_rails_keepalive(FcHalRailsTimer* timer, int64_t now_ms) {
    if (timer == NULL) return;
    timer->armed = true;
    timer->deadline_ms = now_ms + FC_HAL_RAILS_IDLE_TIMEOUT_MS;
}

void fc_hal_rails_disarm(FcHalRailsTimer* timer) {
    if (timer == NULL) return;
    timer->armed = false;
    timer->deadline_ms = 0;
}

bool fc_hal_rails_expired(const FcHalRailsTimer* timer, int64_t now_ms) {
    return timer != NULL && timer->armed && now_ms >= timer->deadline_ms;
}

int64_t fc_hal_rails_wait_ms(const FcHalRailsTimer* timer, int64_t now_ms) {
    if (timer == NULL || !timer->armed) return -1;
    const int64_t left = timer->deadline_ms - now_ms;
    return left > 0 ? left : 0;
}
