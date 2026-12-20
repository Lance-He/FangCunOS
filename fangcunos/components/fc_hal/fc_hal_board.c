/*
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 *
 * ported from read_pico_firmware @ 6a247cc, main/app_main.c (boot order:
 * read_pico_init, factory VCOM read with 3 tries, rails up before the I2C census)
 * and main/sleep.c (periph_suspend, periph_resume)
 *
 * fc_hal_board: bring-up, the read-only VCOM load, the safety-gate seal, the
 * board lock and the sleep parking of the always-on peripherals.
 *
 * VCOM is only ever read here: the value the PMU returns during this boot goes to
 * the panel driver's RAM setting. Nothing is written to the PMU or the PMIC.
 */
#include "fc_hal_board.h"
#include "fc_hal_diag.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "epdiy.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "fc_guard.h"
#include "fc_hal_internal.h"
#include "read_pico_board.h"
#include "read_pico_buzzer.h"
#include "read_pico_init.h"
#include "read_pico_pmu.h"

static const char* TAG = FC_HAL_TAG;

#define VCOM_READ_TRIES 3

// IO-expander port 0 bits, from components/vendor/read_pico/read_pico_board.c
// (IOE_SY_EN, IOE_SY_VCOM_EN, IOE_TP_RST). All three are active-high outputs there:
// board_sy_en(on) and board_sy_vcom_en(on) call ioe_set(mask, on), and the touch
// reset is asserted with read_pico_tp_rst(false) and released with (true).
#define IOE_BIT_SY_EN (1U << 3)        // SY7636A EN: high = panel PMIC enabled
#define IOE_BIT_SY_VCOM_EN (1U << 4)   // SY7636A VCOM_EN: high = VCOM driven
#define IOE_BIT_TP_RST (1U << 7)       // CST836U RST: low = in reset, high = released

static read_pico_handle_t s_hw;
static bool s_hw_up;
static FcHalBoardInfo s_info;
static SemaphoreHandle_t s_board_lock;
static SemaphoreHandle_t s_display_lock;
static SemaphoreHandle_t s_pmu_lock;
static StaticSemaphore_t s_board_lock_buf;
static StaticSemaphore_t s_display_lock_buf;
static StaticSemaphore_t s_pmu_lock_buf;

// Accelerometer state across a sleep (official periph_suspend / periph_resume).
static bool s_acc_was_on;

read_pico_handle_t* fc_hal_hw(void) { return s_hw_up ? &s_hw : NULL; }

SemaphoreHandle_t fc_hal_board_lock_handle(void) { return s_board_lock; }
SemaphoreHandle_t fc_hal_display_lock_handle(void) { return s_display_lock; }

void fc_hal_board_lock(void) {
    if (s_board_lock != NULL) xSemaphoreTakeRecursive(s_board_lock, portMAX_DELAY);
}

void fc_hal_board_unlock(void) {
    if (s_board_lock != NULL) xSemaphoreGiveRecursive(s_board_lock);
}

void fc_hal_pmu_lock(void) {
    if (s_pmu_lock != NULL) xSemaphoreTakeRecursive(s_pmu_lock, portMAX_DELAY);
}

void fc_hal_pmu_unlock(void) {
    if (s_pmu_lock != NULL) xSemaphoreGiveRecursive(s_pmu_lock);
}

bool fc_hal_display_allowed(void) { return s_info.display_ready; }

const FcHalBoardInfo* fc_hal_board_info(void) { return &s_info; }

uint32_t fc_hal_board_guard_denied(void) { return fc_guard_denied_count(); }

// Read-only VCOM load: up to 3 reads from the PMU. On success the value goes to the
// panel driver (RAM only). On failure nothing is written and the board default that
// read_pico_init() installed stays in effect.
static bool load_vcom_read_only(int* out_mv) {
    *out_mv = 0;
    if (!s_hw.pmu_ready) return false;
    for (int i = 0; i < VCOM_READ_TRIES; i++) {
        int factory_mv = 0;
        fc_hal_pmu_lock();
        const esp_err_t err = read_pico_pmu_vcom_get(&factory_mv);
        fc_hal_pmu_unlock();
        if (err == ESP_OK) {
            epd_set_vcom((uint16_t)factory_mv);
            *out_mv = factory_mv;
            return true;
        }
    }
    return false;
}

static void fill_pmu_version(void) {
    if (!s_hw.pmu_ready) return;
    fc_hal_pmu_lock();
    const pmu_snapshot_t* snap = read_pico_pmu_get();
    s_info.pmu_proto_major = snap->proto_major;
    s_info.pmu_proto_minor = snap->proto_minor;
    s_info.pmu_fw_major = snap->fw_major;
    s_info.pmu_fw_minor = snap->fw_minor;
    s_info.pmu_fw_patch = snap->fw_patch;
    fc_hal_pmu_unlock();
}

static void take_census(void) {
    // The SY7636A only answers with its EN high, so the census runs with the rails up
    // (official app_main order: epd_poweron, then the census).
    xSemaphoreTakeRecursive(s_display_lock, portMAX_DELAY);
    fc_hal_board_lock();
    epd_poweron();
    fc_hal_display_note_boot_rails_on();
    read_pico_i2c_census_take();
    fc_hal_board_unlock();
    xSemaphoreGiveRecursive(s_display_lock);

    const read_pico_i2c_census_t* census = read_pico_i2c_census();
    int online = 0;
    for (int i = 0; i < READ_PICO_I2C_DEV_N; i++) {
        if (census->dev[i].online) online++;
    }
    s_info.i2c_online = (uint8_t)online;
    s_info.i2c_total = READ_PICO_I2C_DEV_N;
}

esp_err_t fc_hal_board_init(void) {
    if (s_hw_up) return ESP_ERR_INVALID_STATE;
    memset(&s_info, 0, sizeof(s_info));
    fc_hal_crumb("boot");  // 0.6.3: takes the previous boot's record first (fc_hal_diag.h)

    // 1. Official bring-up: panel, TF probe, accelerometer, PMU, touch.
    ESP_LOGI(TAG, "board: read_pico_init");
    esp_err_t err = read_pico_init(&s_hw);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "board: read_pico_init failed: %s", esp_err_to_name(err));
        return err;
    }
    s_hw_up = true;
    s_info.touch_ready = s_hw.touch_ready;
    s_info.pmu_ready = s_hw.pmu_ready;
    s_info.imu_ready = s_hw.sensor_ready;
    s_info.vcom_mv = FC_GUARD_BOARD_DEFAULT_VCOM_MV;

    // 2. Locks.
    s_board_lock = xSemaphoreCreateRecursiveMutexStatic(&s_board_lock_buf);
    s_display_lock = xSemaphoreCreateRecursiveMutexStatic(&s_display_lock_buf);
    s_pmu_lock = xSemaphoreCreateRecursiveMutexStatic(&s_pmu_lock_buf);
    ESP_LOGI(TAG, "board: locks created");
    fc_hal_display_bind();
    fc_hal_power_bind();

    // 3. Gate self-test #1, before the factory value is known.
    bool guard_ok = fc_guard_selftest();
    ESP_LOGI(TAG, "board: guard selftest #1 %s", guard_ok ? "PASS" : "FAIL");

    if (guard_ok) {
        // 4. Read-only VCOM load.
        int mv = 0;
        s_info.vcom_from_pmu = load_vcom_read_only(&mv);
        if (s_info.vcom_from_pmu) {
            s_info.vcom_mv = mv;
            ESP_LOGI(TAG, "board: panel VCOM %d mV from PMU (RAM only)", mv);
        } else {
            ESP_LOGW(TAG, "board: panel VCOM unavailable, board default %d mV stays, nothing written",
                     FC_GUARD_BOARD_DEFAULT_VCOM_MV);
        }

        // 5. Seal: no new I2C users or chip handles from here on.
        fc_guard_seal();
        ESP_LOGI(TAG, "board: guard sealed");

        // 6. Gate self-test #2: factory-value and sealed branches.
        guard_ok = fc_guard_selftest();
        ESP_LOGI(TAG, "board: guard selftest #2 %s", guard_ok ? "PASS" : "FAIL");
    }

    // 7. Board info.
    s_info.guard_ok = guard_ok;
    s_info.guard_sealed = fc_guard_sealed();
    s_info.display_ready = guard_ok;
    fill_pmu_version();
    ESP_LOGI(TAG, "board: info guard_ok=%d sealed=%d touch=%d pmu=%d imu=%d pmu_fw=%u.%u.%u",
             s_info.guard_ok, s_info.guard_sealed, s_info.touch_ready, s_info.pmu_ready,
             s_info.imu_ready, s_info.pmu_fw_major, s_info.pmu_fw_minor, s_info.pmu_fw_patch);

    if (guard_ok) {
        // 8. Rails up, I2C census, idle timer, rail housekeeping task.
        take_census();
        ESP_LOGI(TAG, "board: i2c census %u/%u online", s_info.i2c_online, s_info.i2c_total);
        err = fc_hal_display_start_rails_task();
        if (err != ESP_OK) ESP_LOGE(TAG, "board: rails task: %s", esp_err_to_name(err));
    } else {
        ESP_LOGE(TAG, "board: guard FAILED, panel stays unpowered");
    }

    // 9. TP_INT interrupt.
    err = fc_hal_touch_install_irq();
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "board: TP_INT interrupt unavailable (%s), touch falls back to polling",
                 esp_err_to_name(err));
    }

    return guard_ok ? ESP_OK : ESP_ERR_INVALID_STATE;
}

esp_err_t fc_hal_board_ioe_state(FcHalIoeState* out) {
    if (out == NULL) return ESP_ERR_INVALID_ARG;
    memset(out, 0, sizeof(*out));
    if (!s_hw_up) return ESP_ERR_INVALID_STATE;
    read_pico_status_t st;
    memset(&st, 0, sizeof(st));
    fc_hal_board_lock();
    const esp_err_t err = read_pico_get_ioe_status(&st);
    fc_hal_board_unlock();
    out->raw_input = st.ioe_input;
    out->raw_output = st.ioe_output;
    out->raw_config = st.ioe_config;
    // Port 0 is the low byte (registers are read IN0, IN1, OUT0, OUT1, ...).
    const uint16_t out0 = st.ioe_output & 0xFFu;
    out->rails_en = (out0 & IOE_BIT_SY_EN) != 0;
    out->vcom_en = (out0 & IOE_BIT_SY_VCOM_EN) != 0;
    out->tp_rst_released = (out0 & IOE_BIT_TP_RST) != 0;
    return err;
}

// Touch and accelerometer sit on the always-on 3V3; neither light sleep nor EN low
// cuts them, so they are parked explicitly. Official order (periph_suspend).
esp_err_t fc_hal_board_sleep_prepare(bool host_off) {
    if (!s_hw_up) return ESP_ERR_INVALID_STATE;
    if (read_pico_buzzer_score_busy()) (void)read_pico_buzzer_score_stop();
    fc_hal_board_lock();
    const esp_err_t ioe = read_pico_ioe_sleep(host_off);
    fc_hal_board_unlock();
    if (ioe != ESP_OK) ESP_LOGW(TAG, "ioe sleep %s", esp_err_to_name(ioe));
    s_acc_was_on = s_hw.sensor_ready && sc7a20h_powered(s_hw.sensor);
    if (s_acc_was_on) (void)sc7a20h_power_down(s_hw.sensor);
    if (s_hw.touch_ready && cst836u_get_mode(s_hw.touch) != CST836U_MODE_DEEPSLEEP) {
        const esp_err_t err = cst836u_set_mode(s_hw.touch, CST836U_MODE_DEEPSLEEP);
        if (err != ESP_OK) ESP_LOGW(TAG, "touch deepsleep %s", esp_err_to_name(err));
    }
    return ioe;
}

// Deep-sleeping touch only wakes through TP_RST; the accelerometer comes back with
// its pre-sleep configuration. Official order (periph_resume).
esp_err_t fc_hal_board_sleep_resume(void) {
    if (!s_hw_up) return ESP_ERR_INVALID_STATE;
    fc_hal_board_lock();
    const esp_err_t ioe = read_pico_ioe_wake();
    if (s_hw.touch_ready && cst836u_get_mode(s_hw.touch) == CST836U_MODE_DEEPSLEEP) {
        const esp_err_t err = cst836u_wake(s_hw.touch);
        if (err != ESP_OK) ESP_LOGW(TAG, "touch wake %s", esp_err_to_name(err));
    }
    fc_hal_board_unlock();
    if (s_acc_was_on) (void)sc7a20h_power_up(s_hw.sensor);
    s_acc_was_on = false;
    return ioe;
}
