/*
 * pos_hal_imu: the SC7A20H accelerometer through the official board helpers.
 * read_pico_init() powers it down after its check; it stays down unless switched on.
 */
#include "pos_hal_imu.h"

#include <stdbool.h>
#include <string.h>

#include "pos_hal_internal.h"
#include "read_pico_init.h"

static sc7a20h_handle_t accel(void) {
    read_pico_handle_t* hw = pos_hal_hw();
    return (hw != NULL && hw->sensor_ready) ? hw->sensor : NULL;
}

bool pos_hal_imu_ready(void) { return accel() != NULL; }

esp_err_t pos_hal_imu_power(bool on) {
    sc7a20h_handle_t acc = accel();
    if (acc == NULL) return ESP_ERR_INVALID_STATE;
    if (on) {
        read_pico_sensor_wake(acc);
    } else {
        read_pico_sensor_sleep(acc);
    }
    return ESP_OK;
}

// read_pico_accel_read() already converts the sample to the device frame
// (read_pico_accel_to_device() inside it); converting a second time would undo it.
esp_err_t pos_hal_imu_read(PosHalAccel* out) {
    if (out == NULL) return ESP_ERR_INVALID_ARG;
    memset(out, 0, sizeof(*out));
    sc7a20h_handle_t acc = accel();
    if (acc == NULL) return ESP_ERR_INVALID_STATE;
    if (!sc7a20h_powered(acc)) return ESP_ERR_INVALID_STATE;
    sc7a20h_sample_t sample;
    memset(&sample, 0, sizeof(sample));
    const esp_err_t err = read_pico_accel_read(acc, &sample);
    if (err != ESP_OK) return err;
    out->x_mg = sample.x_mg;
    out->y_mg = sample.y_mg;
    out->z_mg = sample.z_mg;
    return ESP_OK;
}
