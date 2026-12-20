/*
 * pos_thread: a thread with a name, a join, and an owner tag.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "pos_status.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct PosThread PosThread;

/// Thread body. The return value is delivered by pos_thread_join().
typedef int32_t (*PosThreadFn)(void* ctx);

typedef enum {
    PosPriorityIdle = 0,
    PosPriorityLow,        ///< apps
    PosPriorityNormal,     ///< storage, loader
    PosPriorityHigh,       ///< power
    PosPriorityHighest,    ///< gui, input. Still below the panel driver's feeder tasks.
} PosPriority;

#define POS_CORE_ANY (-1)
/// Owner tag of system threads. Apps get tags >= 1 from the loader (M3).
#define POS_APP_NONE 0

typedef struct {
    const char* name;      ///< copied, at most 15 characters are kept
    uint32_t stack_size;   ///< bytes; 0 selects 4096
    PosPriority priority;
    int core;              ///< 0, 1 or POS_CORE_ANY. Ignored on the host.
    uint32_t app_id;       ///< owner tag, see pos_thread_current_app()
} PosThreadConfig;

/// Create and start. NULL on bad arguments or when out of memory.
PosThread* pos_thread_start(const PosThreadConfig* config, PosThreadFn fn, void* ctx);

/// Wait for the thread to return. PosErrTimeout leaves it running and the handle
/// valid. A thread must not join itself (PosErrInvalidState).
PosStatus pos_thread_join(PosThread* thread, uint32_t timeout_ms, int32_t* exit_code);

/// Release the handle. Only after a successful join.
void pos_thread_free(PosThread* thread);

/// Handle of the calling thread; NULL when it was not created by pos_thread_start().
PosThread* pos_thread_current(void);
const char* pos_thread_name(const PosThread* thread);

/// Owner tag of the calling thread; POS_APP_NONE for foreign threads.
uint32_t pos_thread_current_app(void);

#ifdef __cplusplus
}
#endif
