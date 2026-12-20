/*
 * pos_hal_led: the PMU-driven indicator. The payload of the PMU command is taken
 * byte for byte from the official firmware; anything the official firmware never
 * sent is not implemented (ESP_ERR_NOT_SUPPORTED).
 */
#pragma once

#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    PosHalLedOff = 0,
    PosHalLedRed,
    PosHalLedWhite,
    PosHalLedBoth,     ///< red and white together
} PosHalLedColor;

/// Host override of the indicator. The charge indication takes priority in the PMU.
esp_err_t pos_hal_led_set(PosHalLedColor color);

/// Give the indicator back to the PMU.
esp_err_t pos_hal_led_release(void);

#ifdef __cplusplus
}
#endif
