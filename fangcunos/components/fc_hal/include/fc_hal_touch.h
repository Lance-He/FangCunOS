/*
 * fc_hal_touch: touch points, the three keys below the screen, the TP_INT line.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define FC_HAL_TOUCH_MAX_POINTS 2

typedef enum {
    FcHalKeyNone = -1,
    FcHalKeyLeft = 0,    ///< KEY1
    FcHalKeyMiddle = 1,  ///< KEY2
    FcHalKeyRight = 2,   ///< KEY3
} FcHalKey;

typedef struct {
    bool active;
    uint8_t id;
    int16_t x;            ///< logical display coordinates; the key strip reports y >= 1300
    int16_t y;
} FcHalTouchPoint;

typedef struct {
    bool touched;
    uint8_t count;
    FcHalTouchPoint points[FC_HAL_TOUCH_MAX_POINTS];
    FcHalKey key;        ///< key under the first active point, FcHalKeyNone if it is on the screen
} FcHalTouch;

bool fc_hal_touch_ready(void);

/// One I2C read. ESP_ERR_INVALID_STATE when the chip is in deep sleep or not ready.
esp_err_t fc_hal_touch_read(FcHalTouch* out);

/// Pure: which key a touch coordinate belongs to. Same zones as the official
/// firmware (ui_menu.h). No hardware access; unit-tested on the host.
FcHalKey fc_hal_touch_key_at(int x, int y);

/// Block until the chip pulls TP_INT low (new report), or the timeout expires.
/// Returns true if the interrupt fired. Replaces the official 5 ms polling.
bool fc_hal_touch_wait_irq(uint32_t timeout_ms);

/// Deep sleep (about 10 uA) and wake. Wake pulses the reset line through the IO
/// expander, under the board lock, and waits for the chip to boot.
esp_err_t fc_hal_touch_sleep(void);
esp_err_t fc_hal_touch_wake(void);

#ifdef __cplusplus
}
#endif
