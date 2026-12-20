/*
 * pos_hal internal declarations shared by the HAL modules. Not a public header:
 * it names vendored driver types, which never leave components/pos_hal/.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "read_pico_init.h"

#ifdef __cplusplus
extern "C" {
#endif

/// Log tag of every HAL module (spec §5.1).
#define POS_HAL_TAG "pos_hal"

/// Handles filled by read_pico_init() during pos_hal_board_init(). Valid for the
/// whole boot; NULL before the bring-up.
read_pico_handle_t* pos_hal_hw(void);

/// Board lock (recursive). Held around everything that read-modify-writes the IO
/// expander output shadow in the official board driver (spec §5.1).
SemaphoreHandle_t pos_hal_board_lock_handle(void);

/// Display lock (recursive). Serialises the panel; taken before the board lock.
SemaphoreHandle_t pos_hal_display_lock_handle(void);

/// PMU lock (recursive). The PMU host driver keeps its snapshot, sequence number
/// and event access in unlocked statics.
void pos_hal_pmu_lock(void);
void pos_hal_pmu_unlock(void);

/// True after a successful pos_hal_board_init() with both gate self-tests passed:
/// the only condition under which the panel may be powered.
bool pos_hal_display_allowed(void);

/* ---- Called by the board module during bring-up ---- */

/// Bind the framebuffer and highlevel state, after read_pico_init().
void pos_hal_display_bind(void);

/// Rails are up after the census at bring-up: count it and arm the idle timer.
void pos_hal_display_note_boot_rails_on(void);

/// Start the rail housekeeping task (hal_rails). Only when the display is allowed.
esp_err_t pos_hal_display_start_rails_task(void);

/// Install the TP_INT falling-edge interrupt. Failure leaves touch in polling mode.
esp_err_t pos_hal_touch_install_irq(void);

/// Bind the power module (sleep CPU retention, as the official app_sleep_bind()).
void pos_hal_power_bind(void);

#ifdef __cplusplus
}
#endif
