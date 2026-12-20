/*
 * PicoOS M1 test firmware (docs/03_design/M1_实施规格.md §8), kept behind
 * CONFIG_PICOOS_BOOT_M1_TESTS since M2 (M2 spec §9). Formerly main/app_main.c.
 *
 *   1  (pos_hal_board_init() done by app_main), 1.5 s for the USB serial port
 *   2  board info        3  crash record of the previous boot
 *   4  gate failed: power-key-only loop, no display
 *   5..13 automatic tests (m1/m1_auto.c)
 *   then the interactive phase (m1/m1_ui.c)
 *
 * Acceptance log lines use the tag "picoos" and start with "M1:".
 */
#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"
#include "esp_log.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "m1.h"
#include "pos_check.h"
#include "pos_hal.h"

static const char* TAG = M1_TAG;

// The USB Serial/JTAG port re-enumerates after a reset and drops what is printed in
// the first second or so. M1 is verified from the serial log, so give the host time
// to reopen the port before the acceptance lines start (test firmware only).
#define M1_LOG_SETTLE_MS 1500

static void log_board_info(void) {
    const PosHalBoardInfo* bi = pos_hal_board_info();
    ESP_LOGI(TAG, "M1: guard ok=%d sealed=%d", bi->guard_ok ? 1 : 0, bi->guard_sealed ? 1 : 0);
    if (bi->vcom_from_pmu) {
        ESP_LOGI(TAG, "M1: panel VCOM loaded from PMU (%d mV)", bi->vcom_mv);
    } else {
        ESP_LOGW(TAG, "M1: panel VCOM unavailable, RAM default %d mV, nothing written", bi->vcom_mv);
    }
    ESP_LOGI(TAG, "M1: pmu fw=%u.%u.%u proto=%u.%u i2c=%u/%u", bi->pmu_fw_major, bi->pmu_fw_minor,
             bi->pmu_fw_patch, bi->pmu_proto_major, bi->pmu_proto_minor, bi->i2c_online, bi->i2c_total);
    if (!bi->touch_ready) ESP_LOGW(TAG, "M1: touch not ready");
    if (!bi->pmu_ready) ESP_LOGW(TAG, "M1: PMU not ready");
    if (!bi->imu_ready) ESP_LOGW(TAG, "M1: accelerometer not ready");
}

void m1_boot_run(esp_err_t board_err) {
    // 1. Bring-up was done by app_main.
    vTaskDelay(pdMS_TO_TICKS(M1_LOG_SETTLE_MS));
    ESP_LOGI(TAG, "M1: boot reset_reason=%d", (int)esp_reset_reason());
    if (board_err != ESP_OK && board_err != ESP_ERR_INVALID_STATE) {
        // read_pico_init() itself failed: no panel, no PMU handle. Nothing to drive.
        ESP_LOGE(TAG, "M1: board init failed: %s", esp_err_to_name(board_err));
        return;
    }

    // 2. Board info.
    log_board_info();

    // 3. Previous boot ended in pos_crash()?
    PosCrashInfo crash;
    if (pos_check_take_crash(&crash)) {
        ESP_LOGW(TAG, "M1: last boot crashed at %s:%lu thread=%s", crash.file, (unsigned long)crash.line,
                 crash.thread[0] != '\0' ? crash.thread : "?");
    }

    // 4. Gate failed: the panel stays unpowered, only the power key works.
    if (!pos_hal_board_info()->guard_ok) {
        ESP_LOGE(TAG, "M1: guard FAILED, display disabled");
        m1_power_only_loop();
    }

    // 5..13.
    m1_auto_run();

    // Interactive phase; does not return.
    m1_ui_run();
}
