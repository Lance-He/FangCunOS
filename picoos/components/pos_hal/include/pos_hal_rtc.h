/*
 * pos_hal_rtc: the PMU clock (about +-1..2 %, needs syncing) and its alarm.
 * Same rule as pos_hal_led: official payloads only, otherwise ESP_ERR_NOT_SUPPORTED.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/// *synced is false until the clock has been set since the PMU last lost power.
esp_err_t pos_hal_rtc_get(uint32_t* unix_sec, bool* synced);
esp_err_t pos_hal_rtc_set(uint32_t unix_sec);

/// Wake / notify after `seconds` from now; 0 cancels.
esp_err_t pos_hal_rtc_alarm_set(uint32_t seconds);

#ifdef __cplusplus
}
#endif
