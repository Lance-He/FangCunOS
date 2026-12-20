/*
 * fc_thread: a thread with a name, a join, and an owner tag.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "fc_status.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct FcThread FcThread;

/// Thread body. The return value is delivered by fc_thread_join().
typedef int32_t (*FcThreadFn)(void* ctx);

typedef enum {
    FcPriorityIdle = 0,
    FcPriorityLow,        ///< apps
    FcPriorityNormal,     ///< storage, loader
    FcPriorityHigh,       ///< power
    FcPriorityHighest,    ///< gui, input. Still below the panel driver's feeder tasks.
} FcPriority;

#define FC_CORE_ANY (-1)
/// Owner tag of system threads. Apps get tags >= 1 from the loader (M3).
#define FC_APP_NONE 0

typedef struct {
    const char* name;      ///< copied, at most 15 characters are kept
    uint32_t stack_size;   ///< bytes; 0 selects 4096
    FcPriority priority;
    int core;              ///< 0, 1 or FC_CORE_ANY. Ignored on the host.
    uint32_t app_id;       ///< owner tag, see fc_thread_current_app()
} FcThreadConfig;

/// Create and start. NULL on bad arguments or when out of memory.
FcThread* fc_thread_start(const FcThreadConfig* config, FcThreadFn fn, void* ctx);

/// Wait for the thread to return. FcErrTimeout leaves it running and the handle
/// valid. A thread must not join itself (FcErrInvalidState).
FcStatus fc_thread_join(FcThread* thread, uint32_t timeout_ms, int32_t* exit_code);

/// Release the handle. Only after a successful join.
void fc_thread_free(FcThread* thread);

/// Handle of the calling thread; NULL when it was not created by fc_thread_start().
FcThread* fc_thread_current(void);
const char* fc_thread_name(const FcThread* thread);

/// Owner tag of the calling thread; FC_APP_NONE for foreign threads.
uint32_t fc_thread_current_app(void);

#ifdef __cplusplus
}
#endif
