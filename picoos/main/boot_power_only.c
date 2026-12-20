/*
 * Boot without a display (gate self-test failed), as M1's m1_power_only_loop():
 * the panel stays unpowered, the power key (or 10 idle minutes) switches off.
 */
#include "boot_power_only.h"

#include <stdbool.h>
#include <stdint.h>

#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "pos_hal.h"

static const char* TAG = "picoos";

#define KEY_IGNORE_MS 2000          // official APP_LOCK_IGNORE_BOOT_MS
#define PMU_POLL_MS 200             // official APP_LOCK_POLL_MS
#define IDLE_OFF_MS (10 * 60 * 1000)
#define KEY_RELEASE_WAIT_MS 800
#define MAX_EVENTS_PER_POLL 8

static int64_t now_ms(void) { return esp_timer_get_time() / 1000; }

void boot_power_only_loop(void) {
    if (!pos_hal_power_ready()) {
        ESP_LOGE(TAG, "M2: PMU not ready, cannot power off; parked");
        for (;;) vTaskDelay(pdMS_TO_TICKS(60000));
    }
    int64_t now = now_ms();
    int64_t ignore_until = now + KEY_IGNORE_MS;
    int64_t last_activity = now;
    int64_t last_poll = 0;
    ESP_LOGI(TAG, "M2: power key only (auto off after %d min)", IDLE_OFF_MS / 60000);
    for (;;) {
        now = now_ms();
        bool off = false;
        if (now - last_poll >= PMU_POLL_MS) {
            last_poll = now;
            PosHalPowerEvent ev;
            for (int i = 0; i < MAX_EVENTS_PER_POLL && pos_hal_power_next_event(&ev); i++) {
                if (ev.type == PosHalPowerEventKeyShort && now >= ignore_until) off = true;
            }
        }
        if (!off && now - last_activity >= IDLE_OFF_MS) off = true;
        if (off) {
            ESP_LOGI(TAG, "M2: power off");
            (void)pos_hal_power_wait_key_release(KEY_RELEASE_WAIT_MS);
            const esp_err_t err = pos_hal_power_sleep(PosHalSleepOff, false, NULL);
            ESP_LOGE(TAG, "M2: power off failed: %s", esp_err_to_name(err));
            now = now_ms();
            ignore_until = now + KEY_IGNORE_MS;
            last_activity = now;
        }
        vTaskDelay(pdMS_TO_TICKS(50));
    }
}
