#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    PosOk = 0,
    PosErrTimeout,
    PosErrNoMem,
    PosErrInvalidArg,
    PosErrInvalidState,
    PosErrNotFound,
    PosErrExists,
} PosStatus;

/// Timeout value meaning "wait without limit".
#define POS_FOREVER 0xFFFFFFFFu

const char* pos_status_name(PosStatus status);

/// Milliseconds since boot (monotonic, wraps after about 49 days).
uint32_t pos_tick_ms(void);

/// Sleep the calling thread.
void pos_delay_ms(uint32_t ms);

#ifdef __cplusplus
}
#endif
