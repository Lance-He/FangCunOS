/*
 * pos_hal_touch: touch points, the three keys below the screen, the TP_INT line.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define POS_HAL_TOUCH_MAX_POINTS 2

typedef enum {
    PosHalKeyNone = -1,
    PosHalKeyLeft = 0,    ///< KEY1
    PosHalKeyMiddle = 1,  ///< KEY2
    PosHalKeyRight = 2,   ///< KEY3
} PosHalKey;

typedef struct {
    bool active;
    uint8_t id;
    int16_t x;            ///< logical display coordinates; the key strip reports y >= 1300
    int16_t y;
} PosHalTouchPoint;

typedef struct {
    bool touched;
    uint8_t count;
    PosHalTouchPoint points[POS_HAL_TOUCH_MAX_POINTS];
    PosHalKey key;        ///< key under the first active point, PosHalKeyNone if it is on the screen
} PosHalTouch;

bool pos_hal_touch_ready(void);

/// One I2C read. ESP_ERR_INVALID_STATE when the chip is in deep sleep or not ready.
esp_err_t pos_hal_touch_read(PosHalTouch* out);

/// Pure: which key a touch coordinate belongs to. Same zones as the official
/// firmware (ui_menu.h). No hardware access; unit-tested on the host.
PosHalKey pos_hal_touch_key_at(int x, int y);

/// Block until the chip pulls TP_INT low (new report), or the timeout expires.
/// Returns true if the interrupt fired. Replaces the official 5 ms polling.
bool pos_hal_touch_wait_irq(uint32_t timeout_ms);

/// Deep sleep (about 10 uA) and wake. Wake pulses the reset line through the IO
/// expander, under the board lock, and waits for the chip to boot.
esp_err_t pos_hal_touch_sleep(void);
esp_err_t pos_hal_touch_wake(void);

#ifdef __cplusplus
}
#endif
