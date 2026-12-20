/*
 * pos_hal_storage: TF card detect and mount through the official read_pico_sd driver.
 * There is no format path: PicoOS never formats a card.
 *
 * read_pico_sd_remount() only starts the asynchronous probe task; mount() waits for
 * the probe to finish so the caller gets a definite answer.
 */
#include "pos_hal_storage.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "pos_hal_internal.h"
#include "read_pico_sd.h"

static const char* TAG = POS_HAL_TAG;

// The probe mounts with one retry after a 200 ms pause on a clock-negotiation
// timeout; 5 s covers that with margin.
#define MOUNT_WAIT_MS 5000
#define MOUNT_POLL_MS 50

_Static_assert(sizeof(((PosHalCardInfo*)0)->name) == sizeof(((read_pico_sd_info_t*)0)->name),
               "card name size");

static void copy_info(PosHalCardInfo* out, const read_pico_sd_info_t* in) {
    out->present = in->present;
    out->mounted = in->mounted;
    out->needs_format = in->needs_format;
    memcpy(out->name, in->name, sizeof(out->name));
    out->name[sizeof(out->name) - 1] = '\0';
    out->capacity_bytes = in->capacity_bytes;
    out->free_bytes = in->free_bytes;
}

// The driver returns the cached mount error as its status (ESP_ERR_NOT_FOUND without
// a card, the mount error for a bad card). The HAL reports the state in *out and
// keeps ESP_ERR_NOT_FINISHED (probe still running) as the only non-OK result.
esp_err_t pos_hal_storage_info(PosHalCardInfo* out) {
    if (out == NULL) return ESP_ERR_INVALID_ARG;
    memset(out, 0, sizeof(*out));
    read_pico_sd_info_t info;
    memset(&info, 0, sizeof(info));
    const esp_err_t err = read_pico_sd_get_info(&info);
    copy_info(out, &info);
    return err == ESP_ERR_NOT_FINISHED ? ESP_ERR_NOT_FINISHED : ESP_OK;
}

esp_err_t pos_hal_storage_mount(void) {
    read_pico_sd_info_t info;
    memset(&info, 0, sizeof(info));
    esp_err_t err = read_pico_sd_get_info(&info);
    if (err != ESP_ERR_NOT_FINISHED && !info.present) return ESP_ERR_NOT_FOUND;

    err = read_pico_sd_remount();
    if (err != ESP_OK && err != ESP_ERR_NOT_FINISHED) {
        ESP_LOGW(TAG, "storage: remount: %s", esp_err_to_name(err));
        return err;
    }
    const int64_t start = esp_timer_get_time() / 1000;
    for (;;) {
        err = read_pico_sd_get_info(&info);
        if (err != ESP_ERR_NOT_FINISHED) break;
        if (esp_timer_get_time() / 1000 - start >= MOUNT_WAIT_MS) {
            ESP_LOGW(TAG, "storage: mount still probing after %d ms", MOUNT_WAIT_MS);
            return ESP_ERR_TIMEOUT;
        }
        vTaskDelay(pdMS_TO_TICKS(MOUNT_POLL_MS));
    }
    if (info.mounted) return ESP_OK;
    if (!info.present) return ESP_ERR_NOT_FOUND;
    if (info.needs_format) return ESP_ERR_NOT_SUPPORTED;
    return err != ESP_OK ? err : ESP_FAIL;
}

esp_err_t pos_hal_storage_unmount(void) {
    return read_pico_sd_sync();
}
