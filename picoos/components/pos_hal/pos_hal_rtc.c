/*
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 *
 * ported from read_pico_firmware @ 6a247cc, main/apps/app_pmu.c (pmu_handle_hit:
 * UI_PMU_HIT_TIME_GET, UI_PMU_HIT_TIME_SYNC; pmu_alarm_set)
 *
 * pos_hal_rtc: the PMU clock and alarm. Payloads are copied byte for byte from the
 * official firmware:
 *   TIME_GET   no payload; the driver parses unix_sec / synced into its snapshot
 *   TIME_SYNC  unix_seconds u32 LE (4 bytes), followed by TIME_GET
 *   ALARM_SET  { mode, seconds u32 LE } (5 bytes): mode 1 = once, mode 0 with 0 s = off,
 *              followed by ALARM_GET
 */
#include "pos_hal_rtc.h"

#include <stdbool.h>
#include <stdint.h>

#include "pos_hal_board.h"
#include "pos_hal_internal.h"
#include "read_pico_pmu.h"

// Protocol range for ALARM_SET seconds (read_pico_pmu_protocol.h): 10 s .. 31 days.
#define ALARM_SECONDS_MIN 10u
#define ALARM_SECONDS_MAX (31u * 24u * 3600u)
#define ALARM_MODE_OFF 0u
#define ALARM_MODE_ONCE 1u

// Official pmu_wr_u32le().
static void wr_u32le(uint8_t* p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFF);
    p[1] = (uint8_t)((v >> 8) & 0xFF);
    p[2] = (uint8_t)((v >> 16) & 0xFF);
    p[3] = (uint8_t)((v >> 24) & 0xFF);
}

static bool pmu_ready(void) { return pos_hal_board_info()->pmu_ready; }

esp_err_t pos_hal_rtc_get(uint32_t* unix_sec, bool* synced) {
    if (unix_sec != NULL) *unix_sec = 0;
    if (synced != NULL) *synced = false;
    if (!pmu_ready()) return ESP_ERR_INVALID_STATE;
    pos_hal_pmu_lock();
    const esp_err_t err = read_pico_pmu_cmd(PMU_CMD_TIME_GET, NULL, 0);
    if (err == ESP_OK) {
        const pmu_snapshot_t* s = read_pico_pmu_get();
        if (unix_sec != NULL) *unix_sec = s->unix_sec;
        if (synced != NULL) *synced = s->time_synced != 0;
    }
    pos_hal_pmu_unlock();
    return err;
}

esp_err_t pos_hal_rtc_set(uint32_t unix_sec) {
    if (!pmu_ready()) return ESP_ERR_INVALID_STATE;
    uint8_t buf[8] = { 0 };
    wr_u32le(buf, unix_sec);
    pos_hal_pmu_lock();
    const esp_err_t err = read_pico_pmu_cmd(PMU_CMD_TIME_SYNC, buf, 4);
    (void)read_pico_pmu_cmd(PMU_CMD_TIME_GET, NULL, 0);
    pos_hal_pmu_unlock();
    return err;
}

esp_err_t pos_hal_rtc_alarm_set(uint32_t seconds) {
    if (seconds != 0 && (seconds < ALARM_SECONDS_MIN || seconds > ALARM_SECONDS_MAX)) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!pmu_ready()) return ESP_ERR_INVALID_STATE;
    uint8_t buf[5] = { seconds == 0 ? ALARM_MODE_OFF : ALARM_MODE_ONCE };
    wr_u32le(&buf[1], seconds);
    pos_hal_pmu_lock();
    const esp_err_t err = read_pico_pmu_cmd(PMU_CMD_ALARM_SET, buf, 5);
    (void)read_pico_pmu_cmd(PMU_CMD_ALARM_GET, NULL, 0);
    pos_hal_pmu_unlock();
    return err;
}
