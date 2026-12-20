/*
 * pos_hal_touch: touch points, the three keys below the screen, the TP_INT line.
 *
 * TP_INT (GPIO43) is open-drain, active-low. A falling-edge interrupt releases a
 * binary semaphore; pos_hal_touch_wait_irq() waits on it instead of the official
 * 5 ms polling loop. Touch coordinates are used as reported: the official firmware
 * does not transform them, they already match the logical display coordinates.
 */
#include "pos_hal_touch.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "driver/gpio.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "pos_hal_board.h"
#include "pos_hal_internal.h"
#include "pos_hal_keymap.h"
#include "read_pico_board.h"

static const char* TAG = POS_HAL_TAG;

_Static_assert(PosHalKeyLeft == 0 && PosHalKeyMiddle == 1 && PosHalKeyRight == 2,
               "PosHalKey values must equal the keymap indices");
_Static_assert(PosHalKeyNone == POS_HAL_KEYMAP_NONE, "PosHalKeyNone must equal POS_HAL_KEYMAP_NONE");
_Static_assert(POS_HAL_TOUCH_MAX_POINTS == CST836U_MAX_POINTS, "touch point count");

static SemaphoreHandle_t s_irq_sem;
static StaticSemaphore_t s_irq_sem_buf;
static bool s_irq_installed;

static cst836u_handle_t touch_handle(void) {
    read_pico_handle_t* hw = pos_hal_hw();
    return (hw != NULL && hw->touch_ready) ? hw->touch : NULL;
}

bool pos_hal_touch_ready(void) { return touch_handle() != NULL; }

PosHalKey pos_hal_touch_key_at(int x, int y) {
    return (PosHalKey)pos_hal_keymap_key_at(x, y);
}

esp_err_t pos_hal_touch_read(PosHalTouch* out) {
    if (out == NULL) return ESP_ERR_INVALID_ARG;
    memset(out, 0, sizeof(*out));
    out->key = PosHalKeyNone;
    cst836u_handle_t tp = touch_handle();
    if (tp == NULL) return ESP_ERR_INVALID_STATE;
    // The driver returns an empty report while the chip is in deep sleep; the HAL
    // contract reports that as an error instead.
    if (cst836u_get_mode(tp) == CST836U_MODE_DEEPSLEEP) return ESP_ERR_INVALID_STATE;

    cst836u_touch_t raw;
    const esp_err_t err = cst836u_read(tp, &raw);
    if (err != ESP_OK) return err;

    out->touched = raw.touched;
    uint8_t n = 0;
    for (int i = 0; i < CST836U_MAX_POINTS; i++) {
        const cst836u_point_t* src = &raw.points[i];
        PosHalTouchPoint* dst = &out->points[i];
        dst->active = src->active;
        dst->id = src->id;
        dst->x = (int16_t)src->x;
        dst->y = (int16_t)src->y;
        if (src->active) {
            if (n == 0) out->key = pos_hal_touch_key_at(src->x, src->y);
            n++;
        }
    }
    out->count = n;
    return ESP_OK;
}

static void IRAM_ATTR tp_int_isr(void* arg) {
    (void)arg;
    BaseType_t woken = pdFALSE;
    xSemaphoreGiveFromISR(s_irq_sem, &woken);
    if (woken == pdTRUE) portYIELD_FROM_ISR();
}

esp_err_t pos_hal_touch_install_irq(void) {
    if (s_irq_installed) return ESP_OK;
    if (s_irq_sem == NULL) s_irq_sem = xSemaphoreCreateBinaryStatic(&s_irq_sem_buf);
    const gpio_num_t pin = (gpio_num_t)READ_PICO_TP_INT_GPIO;
    // The touch driver already configured the pin as an input with pull-up; only
    // the edge type is added here.
    esp_err_t err = gpio_set_intr_type(pin, GPIO_INTR_NEGEDGE);
    if (err != ESP_OK) return err;
    err = gpio_install_isr_service(0);
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) return err;  // INVALID_STATE: already installed
    err = gpio_isr_handler_add(pin, tp_int_isr, NULL);
    if (err != ESP_OK) return err;
    err = gpio_intr_enable(pin);
    if (err != ESP_OK) {
        (void)gpio_isr_handler_remove(pin);
        return err;
    }
    s_irq_installed = true;
    ESP_LOGI(TAG, "touch: TP_INT GPIO%d falling-edge interrupt installed", (int)pin);
    return ESP_OK;
}

bool pos_hal_touch_wait_irq(uint32_t timeout_ms) {
    const gpio_num_t pin = (gpio_num_t)READ_PICO_TP_INT_GPIO;
    if (!s_irq_installed) {
        // Polling fallback: 5 ms steps, like the official loop.
        uint32_t waited = 0;
        for (;;) {
            if (gpio_get_level(pin) == 0) return true;
            if (waited >= timeout_ms) return false;
            vTaskDelay(pdMS_TO_TICKS(5));
            waited += 5;
        }
    }
    // Consume an edge left over from an earlier report, then check the line itself:
    // a report still pending (line low) returns at once.
    (void)xSemaphoreTake(s_irq_sem, 0);
    if (gpio_get_level(pin) == 0) return true;
    return xSemaphoreTake(s_irq_sem, pdMS_TO_TICKS(timeout_ms)) == pdTRUE;
}

esp_err_t pos_hal_touch_sleep(void) {
    cst836u_handle_t tp = touch_handle();
    if (tp == NULL) return ESP_ERR_INVALID_STATE;
    if (cst836u_get_mode(tp) == CST836U_MODE_DEEPSLEEP) return ESP_OK;
    return cst836u_set_mode(tp, CST836U_MODE_DEEPSLEEP);
}

// Pulses TP_RST through the IO expander: the whole wake runs under the board lock so
// no refresh can interleave with the read-modify-write of the output shadow.
esp_err_t pos_hal_touch_wake(void) {
    cst836u_handle_t tp = touch_handle();
    if (tp == NULL) return ESP_ERR_INVALID_STATE;
    pos_hal_board_lock();
    const esp_err_t err = cst836u_wake(tp);
    pos_hal_board_unlock();
    return err;
}
