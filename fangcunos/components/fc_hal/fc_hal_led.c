/*
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 *
 * ported from read_pico_firmware @ 6a247cc, main/apps/app_pmu.c (pmu_handle_hit:
 * UI_PMU_HIT_LED_* and UI_PMU_HIT_LED_CLR)
 *
 * fc_hal_led: the PMU indicator. Payloads are copied byte for byte from the
 * official firmware: LED_SET with { colour, 255, 0, 0 } (4 bytes) and
 * LED_OVERRIDE_CLEAR without payload. The PMU LED is red / white / red+white; a
 * colour the hardware does not have is not supported.
 */
#include "fc_hal_led.h"

#include <stdint.h>

#include "fc_hal_board.h"
#include "fc_hal_internal.h"
#include "read_pico_pmu.h"

esp_err_t fc_hal_led_set(FcHalLedColor color) {
    uint8_t pmu_color;
    switch (color) {
        case FcHalLedOff: pmu_color = PMU_LED_OFF; break;
        case FcHalLedRed: pmu_color = PMU_LED_RED; break;
        case FcHalLedWhite: pmu_color = PMU_LED_WHITE; break;
        case FcHalLedBoth: pmu_color = PMU_LED_RED_WHITE; break;
        default: return ESP_ERR_INVALID_ARG;
    }
    if (!fc_hal_board_info()->pmu_ready) return ESP_ERR_INVALID_STATE;
    uint8_t buf[4] = { pmu_color, 255, 0, 0 };
    fc_hal_pmu_lock();
    const esp_err_t err = read_pico_pmu_cmd(PMU_CMD_LED_SET, buf, 4);
    fc_hal_pmu_unlock();
    return err;
}

esp_err_t fc_hal_led_release(void) {
    if (!fc_hal_board_info()->pmu_ready) return ESP_ERR_INVALID_STATE;
    fc_hal_pmu_lock();
    const esp_err_t err = read_pico_pmu_cmd(PMU_CMD_LED_OVERRIDE_CLEAR, NULL, 0);
    fc_hal_pmu_unlock();
    return err;
}
