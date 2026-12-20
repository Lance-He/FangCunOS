/*
 * PicoOS M1 test firmware: small shared helpers.
 */
#include <stdbool.h>
#include <stdint.h>

#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "m1.h"

static const char* TAG = M1_TAG;

#define CARD_PROBE_WAIT_MS 3000

static int s_passed;
static int s_failed;

void m1_count_result(bool pass) {
    if (pass) {
        s_passed++;
    } else {
        s_failed++;
    }
}

int m1_passed(void) { return s_passed; }
int m1_failed(void) { return s_failed; }

int64_t m1_now_ms(void) { return esp_timer_get_time() / 1000; }

const char* m1_charge_name(PosHalCharge charge) {
    switch (charge) {
        case PosHalChargeNone: return "battery";
        case PosHalChargeCharging: return "charging";
        case PosHalChargeFull: return "full";
        case PosHalChargeUnknown:
        default: return "unknown";
    }
}

const char* m1_tier_name(PosHalSleepMode mode) {
    switch (mode) {
        case PosHalSleepLight: return "LIGHT";
        case PosHalSleepSoft: return "SOFT";
        case PosHalSleepOff: return "OFF";
        default: return "?";
    }
}

esp_err_t m1_card_info(PosHalCardInfo* info) {
    const int64_t start = m1_now_ms();
    for (;;) {
        const esp_err_t err = pos_hal_storage_info(info);
        if (err != ESP_ERR_NOT_FINISHED) return err;
        if (m1_now_ms() - start >= CARD_PROBE_WAIT_MS) return ESP_ERR_TIMEOUT;
        vTaskDelay(pdMS_TO_TICKS(50));
    }
}

void m1_log_card(const PosHalCardInfo* info) {
    ESP_LOGI(TAG, "M1: T card present=%d mounted=%d needs_format=%d cap_mb=%llu free_mb=%llu",
             info->present ? 1 : 0, info->mounted ? 1 : 0, info->needs_format ? 1 : 0,
             (unsigned long long)(info->capacity_bytes / (1024u * 1024u)),
             (unsigned long long)(info->free_bytes / (1024u * 1024u)));
}
