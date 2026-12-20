/*
 * pos_hal_buzzer: tones through the official buzzer driver only. The driver
 * disables the PWM and drives GPIO2 low when a tone ends; this module adds no
 * other path to the pin.
 */
#pragma once

#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/// Play one tone. Blocks for the duration. frequency_hz 100..8000, duration_ms 1..2000.
esp_err_t pos_hal_buzzer_tone(uint32_t frequency_hz, uint32_t duration_ms);

/// Stop anything playing and leave the pin low.
esp_err_t pos_hal_buzzer_stop(void);

#ifdef __cplusplus
}
#endif
