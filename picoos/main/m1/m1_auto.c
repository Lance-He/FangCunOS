/*
 * PicoOS M1 test firmware: automatic boot phase, steps 5..13 of M1 spec §8.1.
 * Every step prints "M1: T <name> PASS ..." or "M1: T <name> FAIL <reason>" and the
 * phase goes on with the next step either way.
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "esp_err.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "m1.h"
#include "m1_text.h"
#include "pos_core_selftest.h"

static const char* TAG = M1_TAG;

#define REFRESH_REPEAT 3
#define PROMOTE_RUN 15
#define PROMOTE_EXPECTED_AT 14
#define STRESS_DURATION_MS 20000
#define RAILS_IDLE_WAIT_MS 12000
#define IMU_SETTLE_MS 100

// Area used by the local (Fast) refresh tests.
#define FAST_X 24
#define FAST_Y 360
#define FAST_W 636
#define FAST_H 360

static int center_x(const char* s, int scale) {
    const int x = (m1_text_width() - m1_text_measure(s, scale)) / 2;
    return x > 0 ? x : 0;
}

static void draw_boot_page(void) {
    const PosHalBoardInfo* bi = pos_hal_board_info();
    const int w = m1_text_width();
    m1_text_clear(M1_WHITE);
    int y = 80;
    m1_text_draw(center_x("PICOOS M1", 9), y, 9, M1_BLACK, "PICOOS M1");
    y += M1_TEXT_LINE(9) + 40;
    m1_text_gray_bar(24, y, w - 48, 120);
    y += 120 + 60;
    if (bi->vcom_from_pmu) {
        m1_text_drawf(24, y, 4, M1_BLACK, "VCOM: PMU %d MV", bi->vcom_mv);
    } else {
        m1_text_drawf(24, y, 4, M1_BLACK, "VCOM: DEFAULT %d MV", bi->vcom_mv);
    }
    y += M1_TEXT_LINE(4) + 16;
    m1_text_drawf(24, y, 4, M1_BLACK, "GUARD: %s", bi->guard_ok ? "PASS, SEALED" : "FAIL");
    y += M1_TEXT_LINE(4) + 16;
    m1_text_drawf(24, y, 4, M1_BLACK, "PMU FW %u.%u.%u", bi->pmu_fw_major, bi->pmu_fw_minor, bi->pmu_fw_patch);
    y += M1_TEXT_LINE(4) + 16;
    m1_text_drawf(24, y, 4, M1_BLACK, "I2C %u/%u ONLINE", bi->i2c_online, bi->i2c_total);
    y += M1_TEXT_LINE(4) + 40;
    m1_text_draw(24, y, 4, M1_DARK, "RUNNING SELF TESTS...");
}

/* ---- Step 5 ---- */

static void step_display(void) {
    esp_err_t err = pos_hal_display_clear();
    draw_boot_page();
    const int64_t t0 = m1_now_ms();
    if (err == ESP_OK) err = pos_hal_display_present_from_white();
    const int ms = (int)(m1_now_ms() - t0);
    if (err == ESP_OK) {
        ESP_LOGI(TAG, "M1: T display from_white PASS ms=%d", ms);
    } else {
        ESP_LOGE(TAG, "M1: T display from_white FAIL %s", esp_err_to_name(err));
    }
    m1_count_result(err == ESP_OK);
}

/* ---- Step 6 ---- */

static void step_core(void) {
    const PosTestResult r = pos_core_selftest();
    const bool pass = r.run > 0 && r.failed == 0;
    if (pass) {
        ESP_LOGI(TAG, "M1: T core PASS run=%d failed=0", r.run);
    } else {
        ESP_LOGE(TAG, "M1: T core FAIL run=%d failed=%d", r.run, r.failed);
    }
    m1_count_result(pass);
}

/* ---- Step 7 ---- */

static const char* mode_name(PosHalRefreshMode mode) {
    switch (mode) {
        case PosHalRefreshFast: return "fast";
        case PosHalRefreshPage: return "page";
        case PosHalRefreshFull: return "full";
        default: return "?";
    }
}

// Whole-screen content, different for every (mode, round).
static void draw_full_content(const char* label, int round) {
    const int w = m1_text_width();
    const int h = m1_text_height();
    m1_text_clear(M1_WHITE);
    m1_text_drawf(24, 40, 6, M1_BLACK, "%s %d/%d", label, round, REFRESH_REPEAT);
    m1_text_gray_bar(24, 140, w - 48, 100);
    const int cell = 24 + round * 16;
    m1_text_checker(24, 280, w - 48, h - 400, cell, M1_BLACK, (uint8_t)(M1_GRAY + round));
    m1_text_frame(8, 8, w - 16, h - 16, M1_BLACK);
}

// Black / white content inside the Fast area only.
static void draw_fast_content(const char* label, int round) {
    m1_text_fill(FAST_X, FAST_Y, FAST_W, FAST_H, M1_WHITE);
    m1_text_frame(FAST_X, FAST_Y, FAST_W, FAST_H, M1_BLACK);
    m1_text_drawf(FAST_X + 24, FAST_Y + 24, 6, M1_BLACK, "%s %d", label, round);
    const int bar_w = (FAST_W - 48) * (round % 8 + 1) / 8;
    m1_text_fill(FAST_X + 24, FAST_Y + 140, bar_w, 60, M1_BLACK);
    m1_text_checker(FAST_X + 24, FAST_Y + 230, FAST_W - 48, 100, 20 + (round % 4) * 10, M1_BLACK, M1_WHITE);
}

static void step_refresh(PosHalRefreshMode mode) {
    const PosHalRect fast_area = { FAST_X, FAST_Y, FAST_W, FAST_H };
    int total_ms = 0;
    esp_err_t first_err = ESP_OK;
    for (int round = 1; round <= REFRESH_REPEAT; round++) {
        if (mode == PosHalRefreshFast) {
            draw_fast_content("FAST", round);
        } else {
            draw_full_content(mode == PosHalRefreshPage ? "PAGE" : "FULL", round);
        }
        const int64_t t0 = m1_now_ms();
        const esp_err_t err = pos_hal_display_present(mode == PosHalRefreshFast ? &fast_area : NULL, mode);
        total_ms += (int)(m1_now_ms() - t0);
        if (err != ESP_OK && first_err == ESP_OK) first_err = err;
    }
    if (first_err == ESP_OK) {
        ESP_LOGI(TAG, "M1: T refresh mode=%s PASS n=%d avg_ms=%d", mode_name(mode), REFRESH_REPEAT,
                 total_ms / REFRESH_REPEAT);
    } else {
        ESP_LOGE(TAG, "M1: T refresh mode=%s FAIL %s", mode_name(mode), esp_err_to_name(first_err));
    }
    m1_count_result(first_err == ESP_OK);
}

/* ---- Step 8 ---- */

// Starts right after the Full rounds of step 7, so the soft count is 0 and the 14th
// Fast update of this run is the one promoted.
static void step_promote(void) {
    const PosHalRect area = { FAST_X, FAST_Y, FAST_W, FAST_H };
    PosHalDisplayStats st;
    pos_hal_display_get_stats(&st);
    const uint32_t before = st.promoted;
    uint32_t prev = before;
    int promoted_at = -1;
    esp_err_t first_err = ESP_OK;
    for (int i = 1; i <= PROMOTE_RUN; i++) {
        draw_fast_content("SOFT", i);
        const esp_err_t err = pos_hal_display_present(&area, PosHalRefreshFast);
        if (err != ESP_OK && first_err == ESP_OK) first_err = err;
        pos_hal_display_get_stats(&st);
        if (st.promoted != prev && promoted_at < 0) promoted_at = i;
        prev = st.promoted;
    }
    const uint32_t delta = st.promoted - before;
    const bool pass = first_err == ESP_OK && delta == 1 && promoted_at == PROMOTE_EXPECTED_AT;
    if (pass) {
        ESP_LOGI(TAG, "M1: T promote PASS promoted=%lu at=%d", (unsigned long)delta, promoted_at);
    } else {
        ESP_LOGE(TAG, "M1: T promote FAIL promoted=%lu at=%d err=%s", (unsigned long)delta, promoted_at,
                 esp_err_to_name(first_err));
    }
    m1_count_result(pass);
}

/* ---- Step 9 ---- */

static void step_power(void) {
    PosHalPowerStatus ps;
    const esp_err_t err = pos_hal_power_status(&ps);
    if (err == ESP_OK && ps.valid) {
        ESP_LOGI(TAG, "M1: T power PASS mv=%u soc=%u charge=%s", ps.battery_mv, ps.soc_permille / 10u,
                 m1_charge_name(ps.charge));
        m1_count_result(true);
    } else {
        ESP_LOGE(TAG, "M1: T power FAIL %s", esp_err_to_name(err));
        m1_count_result(false);
    }
}

static void step_card(void) {
    PosHalCardInfo info;
    const esp_err_t err = m1_card_info(&info);
    if (err == ESP_OK) {
        m1_log_card(&info);
    } else {
        ESP_LOGE(TAG, "M1: T card FAIL %s", esp_err_to_name(err));
    }
    m1_count_result(err == ESP_OK);
}

static void step_imu(void) {
    if (!pos_hal_imu_ready()) {
        ESP_LOGE(TAG, "M1: T imu FAIL not ready");
        m1_count_result(false);
        return;
    }
    PosHalAccel a = { 0 };
    esp_err_t err = pos_hal_imu_power(true);
    if (err == ESP_OK) {
        vTaskDelay(pdMS_TO_TICKS(IMU_SETTLE_MS));
        (void)pos_hal_imu_read(&a);  // first sample after power-up may be stale
        vTaskDelay(pdMS_TO_TICKS(IMU_SETTLE_MS));
        err = pos_hal_imu_read(&a);
    }
    (void)pos_hal_imu_power(false);
    // At rest the vector is about 1 g in any orientation.
    const int32_t m2 = (int32_t)a.x_mg * a.x_mg + (int32_t)a.y_mg * a.y_mg + (int32_t)a.z_mg * a.z_mg;
    const bool plausible = m2 >= 600 * 600 && m2 <= 1400 * 1400;
    if (err == ESP_OK && plausible) {
        ESP_LOGI(TAG, "M1: T imu PASS x=%d y=%d z=%d", a.x_mg, a.y_mg, a.z_mg);
        m1_count_result(true);
    } else if (err == ESP_OK) {
        ESP_LOGE(TAG, "M1: T imu FAIL implausible x=%d y=%d z=%d", a.x_mg, a.y_mg, a.z_mg);
        m1_count_result(false);
    } else {
        ESP_LOGE(TAG, "M1: T imu FAIL %s", esp_err_to_name(err));
        m1_count_result(false);
    }
}

/* ---- Step 10 ---- */

// Retired in M2: the M0 spike loader is gone; apps are loaded by pos_services
// (M2 spec §9). The line stays so M1 logs keep their step numbering.
static void step_elf_sd(void) { ESP_LOGI(TAG, "M1: T elf_sd SKIP (retired, see M2 loader)"); }

/* ---- Step 11 / 12 ---- */

static int64_t step_stress(void) {
    M1StressResult r;
    m1_stress_run(STRESS_DURATION_MS, &r);
    if (r.pass) {
        ESP_LOGI(TAG, "M1: T stress PASS presents=%lu resets=%lu checks=%lu violations=0 touch_ok=1",
                 (unsigned long)r.presents, (unsigned long)r.resets, (unsigned long)r.checks);
    } else {
        ESP_LOGE(TAG,
                 "M1: T stress FAIL presents=%lu present_errors=%lu resets=%lu reset_errors=%lu "
                 "checks=%lu check_errors=%lu violations=%lu touch_ok=%d denied_delta=%lu",
                 (unsigned long)r.presents, (unsigned long)r.present_errors, (unsigned long)r.resets,
                 (unsigned long)r.reset_errors, (unsigned long)r.checks, (unsigned long)r.check_errors,
                 (unsigned long)r.violations, r.touch_ok ? 1 : 0, (unsigned long)r.denied_delta);
    }
    m1_count_result(r.pass);
    return r.last_present_end_ms;
}

static void step_rails_idle(int64_t last_present_end_ms) {
    PosHalDisplayStats st;
    pos_hal_display_get_stats(&st);
    const uint32_t off_before = st.rails_off;
    const int64_t start = m1_now_ms();
    const int64_t base = last_present_end_ms > 0 ? last_present_end_ms : start;
    bool pass = false;
    while (m1_now_ms() - start < RAILS_IDLE_WAIT_MS) {
        pos_hal_display_get_stats(&st);
        if (st.rails_off > off_before && !st.rails_are_on) {
            pass = true;
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(100));
    }
    if (pass) {
        ESP_LOGI(TAG, "M1: T rails_idle PASS off_after_ms=%d", (int)(m1_now_ms() - base));
    } else {
        ESP_LOGE(TAG, "M1: T rails_idle FAIL rails_on=%d rails_off=%lu after %d ms", st.rails_are_on ? 1 : 0,
                 (unsigned long)st.rails_off, RAILS_IDLE_WAIT_MS);
    }
    m1_count_result(pass);
}

void m1_auto_run(void) {
    step_display();                       // 5
    step_core();                          // 6
    step_refresh(PosHalRefreshPage);      // 7 (Full last: the soft count ends at 0)
    step_refresh(PosHalRefreshFast);
    step_refresh(PosHalRefreshFull);
    step_promote();                       // 8
    step_power();                         // 9
    step_card();
    step_imu();
    step_elf_sd();                        // 10
    const int64_t last = step_stress();   // 11
    step_rails_idle(last);                // 12

    // 13. Summary.
    ESP_LOGI(TAG, "M1: guard denied=%lu", (unsigned long)pos_hal_board_guard_denied());
    ESP_LOGI(TAG, "M1: auto tests passed=%d failed=%d", m1_passed(), m1_failed());
    ESP_LOGI(TAG, "M1: done");
}
