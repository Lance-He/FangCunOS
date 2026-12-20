/*
 * PicoOS hardware abstraction layer (L1). Umbrella header.
 *
 * The HAL is the only layer besides pos_guard that may include the vendored
 * driver headers. Nothing in these headers exposes a vendor type.
 * Contract: docs/03_design/M1_实施规格.md §5. Do not change these headers without
 * updating the spec.
 */
#pragma once

#include "pos_hal_board.h"
#include "pos_hal_buzzer.h"
#include "pos_hal_display.h"
#include "pos_hal_imu.h"
#include "pos_hal_led.h"
#include "pos_hal_power.h"
#include "pos_hal_rtc.h"
#include "pos_hal_storage.h"
#include "pos_hal_touch.h"
