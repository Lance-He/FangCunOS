/*
 * pos_hal_board: bring-up, the read-only VCOM load, the board lock, sleep parking.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool display_ready;     ///< panel driver up AND both gate self-tests passed
    bool touch_ready;
    bool pmu_ready;
    bool imu_ready;
    bool guard_ok;          ///< gate self-test passed before the VCOM load and again after the seal
    bool guard_sealed;
    bool vcom_from_pmu;     ///< false: PMU gave no value, the board default stays in RAM, nothing written
    int vcom_mv;            ///< the value in effect (factory value, or the board default)
    uint8_t pmu_proto_major;
    uint8_t pmu_proto_minor;
    uint8_t pmu_fw_major;
    uint8_t pmu_fw_minor;
    uint8_t pmu_fw_patch;
    uint8_t i2c_online;     ///< devices that answered the bus census
    uint8_t i2c_total;
} PosHalBoardInfo;

/// IO-expander state, read from the chip. For diagnostics and the concurrency test.
typedef struct {
    uint16_t raw_input;
    uint16_t raw_output;
    uint16_t raw_config;
    bool rails_en;          ///< panel PMIC enable (SY_EN) driven active
    bool vcom_en;           ///< VCOM_EN driven active. Must be false whenever no scan is running.
    bool tp_rst_released;   ///< touch reset line released (inactive). Must be true outside a reset pulse.
} PosHalIoeState;

/// Whole bring-up, in this order (spec §5.1):
///   official board init -> gate self-test #1 -> read-only VCOM load (3 tries)
///   -> gate seal -> gate self-test #2 -> locks and the rail housekeeping task.
/// Call once, from app_main, before any other pos_hal function.
/// Returns ESP_OK when the panel can be used. On a gate failure it returns
/// ESP_ERR_INVALID_STATE: the display stays unusable (every pos_hal_display call
/// then returns ESP_ERR_INVALID_STATE and the rails are never powered), while
/// pos_hal_power keeps working so the device can still be switched off.
esp_err_t pos_hal_board_init(void);

const PosHalBoardInfo* pos_hal_board_info(void);

/// Calls refused by the safety gate since boot.
uint32_t pos_hal_board_guard_denied(void);

/// Board lock: one recursive mutex. Held by the HAL around everything that changes
/// the IO-expander outputs (rails on/off, a whole refresh, touch reset, sleep
/// parking). Exposed so a caller can make several such operations atomic.
/// Lock order: display lock -> board lock. Never take the board lock and then call
/// pos_hal_display_present() from another thread's point of view; from the same
/// thread it is fine (recursive).
void pos_hal_board_lock(void);
void pos_hal_board_unlock(void);

/// Reads the IO expander. Takes the board lock, so the result is never a snapshot
/// from the middle of a refresh or a reset pulse.
esp_err_t pos_hal_board_ioe_state(PosHalIoeState* out);

/// Park / restore the always-on peripherals around a sleep, in the official order:
/// buzzer stop -> IO expander park -> accelerometer power-down -> touch deep sleep.
/// host_off=true only when the host is about to lose power (soft sleep, power-off).
esp_err_t pos_hal_board_sleep_prepare(bool host_off);
esp_err_t pos_hal_board_sleep_resume(void);

#ifdef __cplusplus
}
#endif
