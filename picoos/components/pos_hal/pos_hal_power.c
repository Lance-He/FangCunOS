/*
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 *
 * ported from read_pico_firmware @ 6a247cc, main/sleep.c (app_sleep_bind,
 * app_lock_wait_key_idle, pickup_ack, pickup_ia, pickup_wait_quiet,
 * lock_arm_ioe_wakeup, app_light_sleep_wait, app_enter_host_sleep),
 * main/apps/app_pmu.c (pmu_host_reset: HOST_REQUEST_RESET payload) and
 * main/app/app.h (constants)
 *
 * pos_hal_power: PMU status, PMU events, the three lock tiers.
 *
 * PicoOS changes against the official sleep.c:
 *   - every function holds the PMU lock (the PMU host driver keeps unlocked statics);
 *   - the rails go down through pos_hal_display_rails_off() before any tier;
 *   - of pmu_selftest_prepare_powerdown() only its two actions are kept (rails down,
 *     card unmounted so pending writes land); the NVS wake-source record is not ported;
 *   - pickup wake is a parameter instead of a settings lookup;
 *   - a failed soft sleep / power-off restores the peripherals and returns the error
 *     (no fallback to light sleep here; the caller decides);
 *   - M3: optional timer wake for light sleep (the ESP timer wake source, armed with
 *     the time left before every esp_light_sleep_start(); a key press still wins).
 * Every PMU command this file sends goes through official driver functions, or is
 * copied byte for byte from main/apps/app_pmu.c.
 */
#include "pos_hal_power.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_sleep.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "pos_hal_board.h"
#include "pos_hal_display.h"
#include "pos_hal_internal.h"
#include "read_pico_board.h"
#include "read_pico_pmu.h"
#include "read_pico_sd.h"
#include "sc7a20h_lab.h"
#include "sdkconfig.h"

#if CONFIG_PM_ESP_SLEEP_POWER_DOWN_CPU
#include "esp_private/sleep_cpu.h"
#endif

static const char* TAG = POS_HAL_TAG;

// Upper bound for EN to fall after power-down; the PMU drops it about 100 ms after
// acknowledging.
#define HOST_EN_DROP_WAIT_MS 5000

// key_state bit 0: power key held (official app_lock_wait_key_idle).
#define PMU_KEY_STATE_HELD 0x01u

// Quiet time on IOE_INT before the key counts as released (official value).
#define KEY_IDLE_QUIET_MS 150

typedef enum {
    WAKE_NONE = 0,
    WAKE_KEY,
    WAKE_PICKUP,
    WAKE_TIMER,
} wake_t;

static int64_t now_ms(void) { return esp_timer_get_time() / 1000; }

static bool pmu_ready(void) {
    const PosHalBoardInfo* info = pos_hal_board_info();
    return info->pmu_ready;
}

static sc7a20h_handle_t accel(void) {
    read_pico_handle_t* hw = pos_hal_hw();
    return (hw != NULL && hw->sensor_ready) ? hw->sensor : NULL;
}

void pos_hal_power_bind(void) {
#if CONFIG_PM_ESP_SLEEP_POWER_DOWN_CPU
    // Without PM, IDF never allocates CPU retention, so light sleep keeps the CPU
    // powered; request it once here (official app_sleep_bind()).
    esp_err_t err = sleep_cpu_configure(true);
    if (err != ESP_OK) ESP_LOGW(TAG, "power: CPU light-sleep power-down off: %s", esp_err_to_name(err));
#endif
}

bool pos_hal_power_ready(void) { return pmu_ready(); }

/* ---- Status and events ---- */

static PosHalCharge map_charge(uint8_t state) {
    switch (state) {
        case PMU_CHARGE_NOT_CHARGING: return PosHalChargeNone;
        case PMU_CHARGE_CHARGING: return PosHalChargeCharging;
        case PMU_CHARGE_FULL_INFERRED: return PosHalChargeFull;
        default: return PosHalChargeUnknown;
    }
}

esp_err_t pos_hal_power_status(PosHalPowerStatus* out) {
    if (out == NULL) return ESP_ERR_INVALID_ARG;
    memset(out, 0, sizeof(*out));
    if (!pmu_ready()) return ESP_ERR_INVALID_STATE;
    pos_hal_pmu_lock();
    const esp_err_t err = read_pico_pmu_poll();
    const pmu_snapshot_t* s = read_pico_pmu_get();
    if (err == ESP_OK && s->status_ok) {
        out->valid = true;
        out->battery_mv = s->battery_mv;
        out->soc_permille = s->soc_permille;
        out->charge = map_charge(s->charge_state);
        out->key_down = (s->key_state & PMU_KEY_STATE_HELD) != 0;
        out->temp_centi = s->mcu_temp_centi;
        out->fault_flags = s->fault_flags;
    }
    pos_hal_pmu_unlock();
    if (err != ESP_OK) return err;
    return out->valid ? ESP_OK : ESP_ERR_INVALID_RESPONSE;
}

static PosHalPowerEventType map_event(uint8_t type) {
    switch (type) {
        case PMU_EVT_KEY_DOWN: return PosHalPowerEventKeyDown;
        case PMU_EVT_KEY_UP: return PosHalPowerEventKeyUp;
        case PMU_EVT_KEY_SHORT: return PosHalPowerEventKeyShort;
        case PMU_EVT_KEY_LONG: return PosHalPowerEventKeyLong;
        case PMU_EVT_KEY_FORCE_OFF: return PosHalPowerEventKeyForceOff;
        case PMU_EVT_CHARGE_STATE_CHANGED: return PosHalPowerEventChargeChanged;
        case PMU_EVT_BATTERY_LOW: return PosHalPowerEventBatteryLow;
        case PMU_EVT_BATTERY_CRITICAL: return PosHalPowerEventBatteryCritical;
        case PMU_EVT_ALARM_FIRED: return PosHalPowerEventAlarm;
        case PMU_EVT_SHUTDOWN_REQUESTED: return PosHalPowerEventShutdownRequested;
        default: return PosHalPowerEventOther;
    }
}

// Same public calls as the official read_pico_pmu_drain_events() loop body:
// poll, look at the snapshot's head event, acknowledge it by id. One per call.
bool pos_hal_power_next_event(PosHalPowerEvent* out) {
    if (out != NULL) memset(out, 0, sizeof(*out));
    if (!pmu_ready()) return false;
    bool got = false;
    pos_hal_pmu_lock();
    if (read_pico_pmu_poll() == ESP_OK) {
        const pmu_snapshot_t* s = read_pico_pmu_get();
        if (s->event_ok && s->pending_events != 0 && s->event.event_id != 0) {
            const uint16_t id = s->event.event_id;
            const uint8_t type = s->event.type;
            if (out != NULL) {
                out->type = map_event(type);
                out->raw_type = type;
                out->id = id;
            }
            got = true;
            const esp_err_t err = read_pico_pmu_event_ack(id);
            if (err != ESP_OK) ESP_LOGW(TAG, "power: ack event id=%u: %s", (unsigned)id, esp_err_to_name(err));
        }
    }
    pos_hal_pmu_unlock();
    return got;
}

void pos_hal_power_drain_events(void) {
    if (!pmu_ready()) return;
    pos_hal_pmu_lock();
    read_pico_pmu_drain_events();
    pos_hal_pmu_unlock();
}

// Official app_lock_wait_key_idle(), plus a result.
bool pos_hal_power_wait_key_release(uint32_t timeout_ms) {
    if (!pmu_ready()) return false;
    bool released = false;
    pos_hal_pmu_lock();
    const int64_t start = now_ms();
    int64_t high_from = 0;
    while (now_ms() - start < (int64_t)timeout_ms) {
        read_pico_pmu_drain_events();
        read_pico_clear_ioe_int();
        bool held = false;
        if (read_pico_pmu_poll() == ESP_OK) {
            held = (read_pico_pmu_get()->key_state & PMU_KEY_STATE_HELD) != 0;
        }
        const bool int_high = gpio_get_level((gpio_num_t)READ_PICO_IOE_INT_GPIO) != 0;
        if (!held && int_high) {
            if (high_from == 0) high_from = now_ms();
            if (now_ms() - high_from >= KEY_IDLE_QUIET_MS) {
                released = true;
                break;
            }
        } else {
            high_from = 0;
        }
        vTaskDelay(pdMS_TO_TICKS(20));
    }
    pos_hal_pmu_unlock();
    return released;
}

/* ---- Light sleep (official app_light_sleep_wait) ---- */

static void lock_arm_ioe_wakeup(void) {
    gpio_config_t io = {
        .pin_bit_mask = 1ULL << READ_PICO_IOE_INT_GPIO,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&io);
    read_pico_clear_ioe_int();
    gpio_wakeup_enable((gpio_num_t)READ_PICO_IOE_INT_GPIO, GPIO_INTR_LOW_LEVEL);
    esp_sleep_enable_gpio_wakeup();
}

static void pickup_ack(sc7a20h_handle_t acc) {
    sc7a20h_events_t ev;
    sc7a20h_read_events(acc, &ev);
    sc7a20h_ack_int(acc);
}

static bool pickup_ia(sc7a20h_handle_t acc) {
    sc7a20h_events_t ev;
    sc7a20h_aoi_src_t aoi;
    if (sc7a20h_read_events(acc, &ev) != ESP_OK) return false;
    sc7a20h_aoi_decode(ev.aoi1_src, &aoi);
    return aoi.ia;
}

// A first low is not enough: high-pass ringing can rise again. Wait for a quiet
// stretch before light sleep.
static bool pickup_wait_quiet(sc7a20h_handle_t acc, int quiet_ms, int timeout_ms) {
    const int64_t start = now_ms();
    int64_t low_from = 0;
    while (now_ms() - start < timeout_ms) {
        if (sc7a20h_int1_level(acc) == 0) {
            if (low_from == 0) low_from = now_ms();
            if (now_ms() - low_from >= quiet_ms) return true;
        } else {
            pickup_ack(acc);
            low_from = 0;
        }
        vTaskDelay(pdMS_TO_TICKS(20));
    }
    return false;
}

// deadline_us: esp_timer time at which the timer wake is due; 0 = no timer.
static wake_t light_sleep_wait(sc7a20h_handle_t acc, int64_t deadline_us) {
    bool pickup = acc != NULL;
    bool acc_armed = false;
    (void)pos_hal_board_sleep_prepare(false);
    lock_arm_ioe_wakeup();
    if (pickup) {
        sc7a20h_motion_cfg_t motion = SC7A20H_MOTION_DEFAULT();
        motion.ths_mg = 350;
        motion.duration = 3;
        sc7a20h_arm_pickup_wake(acc, &motion);
        acc_armed = true;
        pickup_ack(acc);
        if (!pickup_wait_quiet(acc, 400, 2000)) {
            pickup = false;
            ESP_LOGW(TAG, "power: pickup INT1 stuck high, key only");
        } else {
            sc7a20h_config_light_sleep_wakeup(acc);
            if (!pickup_wait_quiet(acc, 400, 1500)) {
                gpio_wakeup_disable(sc7a20h_int1_gpio(acc));
                pickup = false;
                ESP_LOGW(TAG, "power: pickup INT1 re-asserted, key only");
            } else {
                // If INT1 glitched in the quiet window, the ESP keeps a high-level wake
                // pending; disable then re-enable to clear it.
                gpio_wakeup_disable(sc7a20h_int1_gpio(acc));
                sc7a20h_config_light_sleep_wakeup(acc);
                if (sc7a20h_int1_level(acc) > 0) {
                    gpio_wakeup_disable(sc7a20h_int1_gpio(acc));
                    pickup = false;
                    ESP_LOGW(TAG, "power: pickup INT1 high at sleep, key only");
                } else {
                    ESP_LOGI(TAG, "power: wait key GPIO%d or pickup GPIO%d", READ_PICO_IOE_INT_GPIO,
                             (int)sc7a20h_int1_gpio(acc));
                }
            }
        }
    } else {
        ESP_LOGI(TAG, "power: wait key on IOE_INT GPIO%d", READ_PICO_IOE_INT_GPIO);
    }

    wake_t wake = WAKE_NONE;
    bool slept = false;
    for (;;) {
        // M3: checked at the top, so after a sleep the key checks below it have
        // already run: a press together with the timeout still unlocks.
        if (deadline_us > 0 && esp_timer_get_time() >= deadline_us) {
            wake = WAKE_TIMER;
            ESP_LOGI(TAG, "power: timer wake");
            break;
        }
        read_pico_clear_ioe_int();
        if (!slept && gpio_get_level((gpio_num_t)READ_PICO_IOE_INT_GPIO) == 0) {
            // PicoOS change (2026-12-15): the official loop drains the PMU events
            // here. Arming the pickup wake can take ~3.5 s, and longer while the
            // device moves in the hand, so a power-key press in that window was
            // thrown away and the user had to press again (seen on the device:
            // one unlock took 17.8 s). The press that requested the lock is already
            // over (pos_hal_power_wait_key_release() and a drain ran before), so a
            // key event now means "wake". Other events are acknowledged as before.
            if (read_pico_pmu_take_key_wakeup()) {
                wake = WAKE_KEY;
                break;
            }
            read_pico_clear_ioe_int();
            vTaskDelay(pdMS_TO_TICKS(20));
            continue;
        }
        if (!slept && pickup && sc7a20h_int1_level(acc) > 0) {
            pickup_ack(acc);
            vTaskDelay(pdMS_TO_TICKS(20));
            continue;
        }
        if (slept && gpio_get_level((gpio_num_t)READ_PICO_IOE_INT_GPIO) == 0) {
            if (read_pico_pmu_take_key_wakeup()) {
                wake = WAKE_KEY;
                break;
            }
            read_pico_clear_ioe_int();
            continue;
        }
        if (slept && pickup && sc7a20h_int1_level(acc) > 0 && pickup_ia(acc)) {
            wake = WAKE_PICKUP;
            ESP_LOGI(TAG, "power: pickup wake");
            break;
        }
        if (slept && pickup && sc7a20h_int1_level(acc) > 0) {
            pickup_ack(acc);
            pickup_wait_quiet(acc, 400, 1500);
            continue;
        }
        // PicoOS change (see above): a press made while the pickup wake was being
        // armed left its event in the PMU queue, but the IOE latch was cleared at
        // the top of the loop, so nothing would wake us for it. Ask the PMU once
        // before the first sleep.
        if (!slept && read_pico_pmu_take_key_wakeup()) {
            wake = WAKE_KEY;
            break;
        }
        const int64_t t0 = esp_timer_get_time();
        if (deadline_us > 0) {
            // Time left, at least 1 ms (the check at the top handles "already due").
            const int64_t left_us = deadline_us - t0;
            (void)esp_sleep_enable_timer_wakeup((uint64_t)(left_us > 1000 ? left_us : 1000));
        }
        esp_light_sleep_start();
        slept = true;
        const int64_t dt_ms = (esp_timer_get_time() - t0) / 1000;
        read_pico_clear_ioe_int();
        if (read_pico_pmu_take_key_wakeup()) {
            wake = WAKE_KEY;
            break;
        }
        if (pickup && sc7a20h_int1_level(acc) > 0 && pickup_ia(acc)) {
            if (dt_ms < 80) {
                ESP_LOGW(TAG, "power: pickup ignored, sleep %lld ms", (long long)dt_ms);
                pickup_ack(acc);
                pickup_wait_quiet(acc, 400, 1500);
                continue;
            }
            wake = WAKE_PICKUP;
            ESP_LOGI(TAG, "power: pickup wake");
            break;
        }
        if (pickup && sc7a20h_int1_level(acc) > 0) {
            pickup_ack(acc);
            pickup_wait_quiet(acc, 400, 1500);
        }
    }

    gpio_wakeup_disable((gpio_num_t)READ_PICO_IOE_INT_GPIO);
    if (deadline_us > 0) (void)esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_TIMER);
    if (acc_armed) {
        gpio_wakeup_disable(sc7a20h_int1_gpio(acc));
        sc7a20h_events_t ev;
        sc7a20h_read_events(acc, &ev);
        sc7a20h_power_down(acc);
        sc7a20h_int1_begin(acc);
    }
    (void)pos_hal_board_sleep_resume();
    return wake;
}

/* ---- Soft sleep / power-off (official app_enter_host_sleep) ---- */

// Official pmu_selftest_prepare_powerdown(), second half: unmount the card so every
// pending write is on the medium before host power goes away. (The first half, the
// rails, is pos_hal_display_rails_off() in the callers.)
static void sync_card_before_power_loss(void) {
    const esp_err_t err = read_pico_sd_sync();
    if (err != ESP_OK && err != ESP_ERR_NOT_FINISHED) {
        ESP_LOGW(TAG, "power: sd sync %s", esp_err_to_name(err));
    }
}

static esp_err_t enter_host_sleep(PosHalSleepMode mode) {
    const bool off = mode == PosHalSleepOff;
    (void)pos_hal_board_sleep_prepare(true);
    sync_card_before_power_loss();
    esp_err_t err = off ? read_pico_pmu_power_off() : read_pico_pmu_report_sleep();
    ESP_LOGI(TAG, "power: %s %s", off ? "power off" : "SOFT_SLEEP", esp_err_to_name(err));
    if (err == ESP_OK) {
        vTaskDelay(pdMS_TO_TICKS(HOST_EN_DROP_WAIT_MS));
        err = ESP_ERR_TIMEOUT;
        ESP_LOGE(TAG, "power: EN still high after PMU ack");
    }
    // The PMU did not drop EN: restore the peripherals and return instead of idling
    // at full power.
    (void)pos_hal_board_sleep_resume();
    return err;
}

esp_err_t pos_hal_power_sleep(PosHalSleepMode mode, bool pickup_wake, PosHalWake* wake) {
    return pos_hal_power_sleep_timed(mode, pickup_wake, 0, wake);
}

esp_err_t pos_hal_power_sleep_timed(PosHalSleepMode mode, bool pickup_wake, uint32_t timeout_ms,
                                    PosHalWake* wake) {
    // Measured from the call: the rail and pickup set-up count against the timeout.
    const int64_t deadline_us = timeout_ms > 0 ? esp_timer_get_time() + (int64_t)timeout_ms * 1000 : 0;
    if (wake != NULL) *wake = PosHalWakeNone;
    if (mode != PosHalSleepLight && mode != PosHalSleepSoft && mode != PosHalSleepOff) {
        return ESP_ERR_INVALID_ARG;
    }
    // Key wake and host power-down both need the PMU.
    if (!pmu_ready()) return ESP_ERR_INVALID_STATE;

    // High-voltage rails down through the normal sequence first. Not an error when
    // the display is disabled (gate failure): the rails were never powered then.
    (void)pos_hal_display_rails_off();

    pos_hal_pmu_lock();
    esp_err_t err = ESP_OK;
    if (mode == PosHalSleepLight) {
        const wake_t w = light_sleep_wait(pickup_wake ? accel() : NULL, deadline_us);
        if (wake != NULL) {
            switch (w) {
                case WAKE_KEY: *wake = PosHalWakeKey; break;
                case WAKE_PICKUP: *wake = PosHalWakePickup; break;
                case WAKE_TIMER: *wake = PosHalWakeTimer; break;
                default: *wake = PosHalWakeNone; break;
            }
        }
    } else {
        err = enter_host_sleep(mode);
    }
    pos_hal_pmu_unlock();
    return err;
}

// Official pmu_host_reset(): tell the PMU the host will reboot (payload {0, 0}),
// then the ESP resets itself; the PMU does not pull EN.
esp_err_t pos_hal_power_restart(void) {
    if (!pmu_ready()) return ESP_ERR_INVALID_STATE;
    (void)pos_hal_display_rails_off();
    pos_hal_pmu_lock();
    uint8_t req[2] = { 0, 0 };
    const esp_err_t err = read_pico_pmu_cmd(PMU_CMD_HOST_REQUEST_RESET, req, sizeof(req));
    sync_card_before_power_loss();
    ESP_LOGI(TAG, "power: HOST_REQUEST_RESET %s, restarting", esp_err_to_name(err));
    pos_hal_pmu_unlock();
    esp_restart();
}
