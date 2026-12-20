/*
 * FangCunOS M1 test firmware (docs/03_design/M1_实施规格.md §8).
 * Acceptance log lines use the tag "fangcunos" and start with "M1:".
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "fc_hal.h"

#ifdef __cplusplus
extern "C" {
#endif

#define M1_TAG "fangcunos"

/// Power-key short presses this soon after boot or a wake are ignored
/// (official APP_LOCK_IGNORE_BOOT_MS).
#define M1_KEY_IGNORE_MS 2000
/// Interval of the PMU event poll (official APP_LOCK_POLL_MS).
#define M1_PMU_POLL_MS 200
/// Inactivity before the automatic power-off.
#define M1_IDLE_OFF_MS (10 * 60 * 1000)

/// The whole M1 test firmware after fc_hal_board_init() (CONFIG_FANGCUN_BOOT_M1_TESTS).
void m1_boot_run(esp_err_t board_err);

/* ---- Results of the automatic phase ---- */

void m1_count_result(bool pass);
int m1_passed(void);
int m1_failed(void);

/* ---- Automatic boot phase (m1_auto.c), steps 5..13 ---- */

/// Runs steps 5..13 of §8.1. The display must be usable (guard ok).
void m1_auto_run(void);

/* ---- Concurrency stress test (m1_stress.c), §8.2 ---- */

typedef struct {
    bool pass;
    uint32_t presents;
    uint32_t present_errors;
    uint32_t resets;
    uint32_t reset_errors;
    uint32_t checks;
    uint32_t check_errors;
    uint32_t violations;
    bool touch_ok;
    uint32_t denied_delta;
    int64_t last_present_end_ms;   ///< when thread A's last present returned
} M1StressResult;

void m1_stress_run(uint32_t duration_ms, M1StressResult* out);

/* ---- Interactive phase (m1_ui.c), §8.3. Never return. ---- */

void m1_ui_run(void);

/// Guard failure: no display, the power key (and the idle timer) switch off.
void m1_power_only_loop(void);

/* ---- Shared helpers ---- */

int64_t m1_now_ms(void);
const char* m1_charge_name(FcHalCharge charge);
const char* m1_tier_name(FcHalSleepMode mode);

/// Card info, waiting up to 3 s while the probe is still running.
esp_err_t m1_card_info(FcHalCardInfo* info);
/// Prints "M1: T card present=.. mounted=.. needs_format=.. cap_mb=.. free_mb=..".
void m1_log_card(const FcHalCardInfo* info);

#ifdef __cplusplus
}
#endif
