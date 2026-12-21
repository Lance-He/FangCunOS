/*
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 *
 * ported from read_pico_firmware @ 6a247cc, main/display.c (soft-refresh counting in
 * hl_update(), rails_keepalive() / rails_idle_check()) and main/app/app_config.h
 * (APP_GC16_EVERY, balanced profile)
 *
 * Pure refresh policy: when a soft update is promoted to a full-pixel GC16, and
 * when the idle high-voltage rails are due to power down. No hardware access and
 * no ESP-IDF headers, so it is unit-tested on the host.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/// After this many soft updates (DU / GL16) the next one is a full-pixel GC16.
#define FC_HAL_REFRESH_GC16_EVERY 14

/// How long the rails stay up without a present. Power-off waits about 500 ms to
/// discharge and power-on takes tens of ms, so the rails stay on during a burst of
/// work and drop (with VCOM) only when nothing is happening.
#define FC_HAL_RAILS_IDLE_TIMEOUT_MS 8000

typedef enum {
    FcHalUpdateSoft = 0,   ///< DU or GL16 with the default waveform: counts
    FcHalUpdateGc16,       ///< GC16: resets the count
    FcHalUpdateFollow,     ///< DU with the follow waveform: neither counts nor promotes
} FcHalUpdateKind;

typedef struct {
    int soft_count;         ///< soft updates since the last GC16
} FcHalRefreshCounter;

void fc_hal_refresh_reset(FcHalRefreshCounter* counter);

/// Account for one update about to be sent. Returns true when this update must be
/// promoted to a full-pixel GC16 (the count is then reset).
bool fc_hal_refresh_note(FcHalRefreshCounter* counter, FcHalUpdateKind kind);

/// Same with a run-time interval (0.6.5 display setting); `every` <= 0 never promotes.
bool fc_hal_refresh_note_every(FcHalRefreshCounter* counter, FcHalUpdateKind kind, int every);

typedef struct {
    bool armed;             ///< false: the rails are off (or not owned by the timer)
    int64_t deadline_ms;
} FcHalRailsTimer;

/// A present just finished: the rails stay up until now + the idle timeout.
void fc_hal_rails_keepalive(FcHalRailsTimer* timer, int64_t now_ms);

/// The rails went down: nothing to wait for.
void fc_hal_rails_disarm(FcHalRailsTimer* timer);

/// True when armed and the deadline has passed.
bool fc_hal_rails_expired(const FcHalRailsTimer* timer, int64_t now_ms);

/// Milliseconds until the deadline (0 when already due), or -1 when disarmed.
int64_t fc_hal_rails_wait_ms(const FcHalRailsTimer* timer, int64_t now_ms);

#ifdef __cplusplus
}
#endif
