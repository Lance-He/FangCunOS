/*
 * FangCunOS hardware abstraction layer (L1). Umbrella header.
 *
 * The HAL is the only layer besides fc_guard that may include the vendored
 * driver headers. Nothing in these headers exposes a vendor type.
 * Contract: docs/03_design/M1_实施规格.md §5. Do not change these headers without
 * updating the spec.
 */
#pragma once

#include "fc_hal_board.h"
#include "fc_hal_buzzer.h"
#include "fc_hal_display.h"
#include "fc_hal_imu.h"
#include "fc_hal_led.h"
#include "fc_hal_power.h"
#include "fc_hal_rtc.h"
#include "fc_hal_storage.h"
#include "fc_hal_touch.h"
