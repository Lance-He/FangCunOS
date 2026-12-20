/*
 * pos_hal_power: PMU status, PMU events, the three lock tiers.
 *
 * The PMU host driver keeps unlocked static state, so every function here takes
 * one internal mutex. Callable from any thread; calls are serialised.
 * Nothing here can write the panel VCOM or any PMU configuration: the gate
 * refuses those commands, and this module never builds them.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    PosHalChargeUnknown = 0,
    PosHalChargeNone,        ///< on battery
    PosHalChargeCharging,
    PosHalChargeFull,
} PosHalCharge;

typedef struct {
    bool valid;              ///< false: PMU not ready or the poll failed
    uint16_t battery_mv;
    uint16_t soc_permille;   ///< 0..1000
    PosHalCharge charge;
    bool key_down;           ///< power key currently held
    int16_t temp_centi;      ///< PMU MCU temperature, 0.01 degC
    uint32_t fault_flags;    ///< raw PMU fault flags
} PosHalPowerStatus;

typedef enum {
    PosHalPowerEventNone = 0,
    PosHalPowerEventKeyDown,
    PosHalPowerEventKeyUp,
    PosHalPowerEventKeyShort,
    PosHalPowerEventKeyLong,
    PosHalPowerEventKeyForceOff,   ///< the PMU will cut power shortly; save and stop
    PosHalPowerEventChargeChanged,
    PosHalPowerEventBatteryLow,
    PosHalPowerEventBatteryCritical,
    PosHalPowerEventAlarm,
    PosHalPowerEventShutdownRequested,
    PosHalPowerEventOther,         ///< anything else; see raw_type
} PosHalPowerEventType;

typedef struct {
    PosHalPowerEventType type;
    uint8_t raw_type;        ///< PMU event code as received
    uint16_t id;
} PosHalPowerEvent;

typedef enum {
    PosHalSleepLight = 0,    ///< ESP light sleep; returns after a wake
    PosHalSleepSoft,         ///< PMU soft sleep, host power cut; short press boots
    PosHalSleepOff,          ///< power-off, host power cut; long press boots
} PosHalSleepMode;

typedef enum {
    PosHalWakeNone = 0,
    PosHalWakeKey,
    PosHalWakePickup,
    PosHalWakeTimer,         ///< the pos_hal_power_sleep_timed() timeout ran out (M3)
} PosHalWake;

bool pos_hal_power_ready(void);

/// Refresh and return battery / charge / key state.
esp_err_t pos_hal_power_status(PosHalPowerStatus* out);

/// Take the oldest pending PMU event and acknowledge it. Returns false when the
/// queue is empty. Poll at about 200 ms, like the official loop.
bool pos_hal_power_next_event(PosHalPowerEvent* out);

/// Drop everything pending (boot and flashing leftovers, key bounce after a wake).
void pos_hal_power_drain_events(void);

/// Wait until the power key has been released and quiet for 150 ms, so the press
/// that requested a sleep does not wake the device again. False on timeout.
bool pos_hal_power_wait_key_release(uint32_t timeout_ms);

/// Enter a lock tier. The caller draws its lock screen first. This function then
/// powers the rails down, parks the peripherals and:
///   Light: sleeps until the power key (or a pickup, when pickup_wake is true and
///          the accelerometer is ready) wakes it, restores the peripherals, stores
///          the source in *wake and returns ESP_OK. The caller must repaint
///          the screen afterwards; clearing first is optional (the framebuffer
///          and reference frame survive light sleep; M2.1 spec §1.3).
///   Soft / Off: unmounts the TF card (so pending writes land), then asks the PMU
///          to cut host power. Does not return on success.
///          A return means failure: the peripherals are restored and the error is
///          returned (ESP_ERR_TIMEOUT when the PMU accepted but power stayed on).
///          The card stays unmounted; call pos_hal_storage_mount() to use it again.
esp_err_t pos_hal_power_sleep(PosHalSleepMode mode, bool pickup_wake, PosHalWake* wake);

/// pos_hal_power_sleep() with a timer (M3 spec §4.1). Light only: when `timeout_ms`
/// is > 0 and neither the key nor a pickup woke the device first, it wakes about
/// `timeout_ms` after this call, stores PosHalWakeTimer and returns ESP_OK. A key
/// press seen at the same time wins (PosHalWakeKey). 0 = no timer. Ignored for
/// Soft / Off. pos_hal_power_sleep(m, p, w) == pos_hal_power_sleep_timed(m, p, 0, w).
esp_err_t pos_hal_power_sleep_timed(PosHalSleepMode mode, bool pickup_wake, uint32_t timeout_ms,
                                    PosHalWake* wake);

/// Unmount the TF card, tell the PMU and reset the host. Does not return.
esp_err_t pos_hal_power_restart(void);

#ifdef __cplusplus
}
#endif
