/*
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 *
 * ported from read_pico_firmware @ 6a247cc, main/apps/app_pmu.c (pmu_handle_hit:
 * UI_PMU_HIT_LED_* and UI_PMU_HIT_LED_CLR)
 *
 * pos_hal_led: the PMU indicator. Payloads are copied byte for byte from the
 * official firmware: LED_SET with { colour, 255, 0, 0 } (4 bytes) and
 * LED_OVERRIDE_CLEAR without payload. The PMU LED is red / white / red+white; a
 * colour the hardware does not have is not supported.
 */
#include "pos_hal_led.h"

#include <stdint.h>

#include "pos_hal_board.h"
#include "pos_hal_internal.h"
#include "read_pico_pmu.h"

esp_err_t pos_hal_led_set(PosHalLedColor color) {
    uint8_t pmu_color;
    switch (color) {
        case PosHalLedOff: pmu_color = PMU_LED_OFF; break;
        case PosHalLedRed: pmu_color = PMU_LED_RED; break;
        case PosHalLedWhite: pmu_color = PMU_LED_WHITE; break;
        case PosHalLedBoth: pmu_color = PMU_LED_RED_WHITE; break;
        default: return ESP_ERR_INVALID_ARG;
    }
    if (!pos_hal_board_info()->pmu_ready) return ESP_ERR_INVALID_STATE;
    uint8_t buf[4] = { pmu_color, 255, 0, 0 };
    pos_hal_pmu_lock();
    const esp_err_t err = read_pico_pmu_cmd(PMU_CMD_LED_SET, buf, 4);
    pos_hal_pmu_unlock();
    return err;
}

esp_err_t pos_hal_led_release(void) {
    if (!pos_hal_board_info()->pmu_ready) return ESP_ERR_INVALID_STATE;
    pos_hal_pmu_lock();
    const esp_err_t err = read_pico_pmu_cmd(PMU_CMD_LED_OVERRIDE_CLEAR, NULL, 0);
    pos_hal_pmu_unlock();
    return err;
}
