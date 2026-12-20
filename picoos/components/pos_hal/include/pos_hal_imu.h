/* pos_hal_imu: accelerometer. Powered down unless explicitly switched on. */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/// Device frame: lying flat, screen up is +Z.
typedef struct {
    int16_t x_mg;
    int16_t y_mg;
    int16_t z_mg;
} PosHalAccel;

bool pos_hal_imu_ready(void);
esp_err_t pos_hal_imu_power(bool on);
esp_err_t pos_hal_imu_read(PosHalAccel* out);

#ifdef __cplusplus
}
#endif
