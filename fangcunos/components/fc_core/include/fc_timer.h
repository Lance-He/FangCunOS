/*
 * fc_timer: software timers. Every callback runs in the one timer thread, so
 * callbacks never run concurrently with each other; they must not block.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "fc_status.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct FcTimer FcTimer;

typedef void (*FcTimerCallback)(void* ctx);

typedef enum {
    FcTimerOnce = 0,
    FcTimerPeriodic,
} FcTimerType;

/// Created stopped. NULL when out of memory. The timer thread starts on first use.
FcTimer* fc_timer_alloc(FcTimerType type, FcTimerCallback callback, void* ctx);

/// Stops it first. After this returns the callback is not running and will not run
/// again. Must not be called from the timer's own callback.
void fc_timer_free(FcTimer* timer);

/// Start, or restart with a new period. period_ms >= 1. Allowed from a callback.
FcStatus fc_timer_start(FcTimer* timer, uint32_t period_ms);

/// Stop. A callback already running finishes. Allowed from a callback.
FcStatus fc_timer_stop(FcTimer* timer);

bool fc_timer_is_running(FcTimer* timer);

#ifdef __cplusplus
}
#endif
