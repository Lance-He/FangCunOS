/*
 * pos_timer: software timers. Every callback runs in the one timer thread, so
 * callbacks never run concurrently with each other; they must not block.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "pos_status.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct PosTimer PosTimer;

typedef void (*PosTimerCallback)(void* ctx);

typedef enum {
    PosTimerOnce = 0,
    PosTimerPeriodic,
} PosTimerType;

/// Created stopped. NULL when out of memory. The timer thread starts on first use.
PosTimer* pos_timer_alloc(PosTimerType type, PosTimerCallback callback, void* ctx);

/// Stops it first. After this returns the callback is not running and will not run
/// again. Must not be called from the timer's own callback.
void pos_timer_free(PosTimer* timer);

/// Start, or restart with a new period. period_ms >= 1. Allowed from a callback.
PosStatus pos_timer_start(PosTimer* timer, uint32_t period_ms);

/// Stop. A callback already running finishes. Allowed from a callback.
PosStatus pos_timer_stop(PosTimer* timer);

bool pos_timer_is_running(PosTimer* timer);

#ifdef __cplusplus
}
#endif
