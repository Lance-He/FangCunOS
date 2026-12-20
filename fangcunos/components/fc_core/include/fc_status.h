#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    FcOk = 0,
    FcErrTimeout,
    FcErrNoMem,
    FcErrInvalidArg,
    FcErrInvalidState,
    FcErrNotFound,
    FcErrExists,
} FcStatus;

/// Timeout value meaning "wait without limit".
#define FC_FOREVER 0xFFFFFFFFu

const char* fc_status_name(FcStatus status);

/// Milliseconds since boot (monotonic, wraps after about 49 days).
uint32_t fc_tick_ms(void);

/// Sleep the calling thread.
void fc_delay_ms(uint32_t ms);

#ifdef __cplusplus
}
#endif
