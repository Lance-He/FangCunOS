/*
 * Private helpers shared by the pos_core primitives. Portable: built on
 * pos_port.h only.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "pos_port.h"

#ifdef __cplusplus
extern "C" {
#endif

// ---------------------------------------------------------------------------
// Deadlines on the 64-bit port clock, so a wait can never be stretched by the
// 32-bit millisecond counter wrapping.
// ---------------------------------------------------------------------------

#define POS_DEADLINE_NEVER UINT64_MAX

/// Deadline for a public timeout value (POS_FOREVER, 0 or a count of ms).
uint64_t pos_deadline_from_timeout(uint32_t timeout_ms);

/// Milliseconds left until the deadline, as a port timeout: POS_PORT_FOREVER for
/// POS_DEADLINE_NEVER, 0 once it has passed, never more than 0x7FFFFFFF (callers
/// loop until the deadline).
uint32_t pos_deadline_remaining(uint64_t deadline);

// ---------------------------------------------------------------------------
// PosCond: a condition variable built from a port semaphore and a waiter count.
// Every call is made with `lock` held exactly once by the caller.
// ---------------------------------------------------------------------------

typedef struct {
    PosPortSem* sem;     ///< one count per waiter that has been signalled
    uint32_t waiters;    ///< threads that wait and have not been signalled yet
} PosCond;

bool pos_cond_init(PosCond* cond);
void pos_cond_deinit(PosCond* cond);

/// Release `lock`, wait for a signal or the deadline, re-acquire `lock`.
/// True when signalled. Spurious returns are possible; callers re-check their
/// condition in a loop. A deadline that has already passed returns false at once.
bool pos_cond_wait(PosCond* cond, PosPortMutex* lock, uint64_t deadline);

/// Wake one waiter / every waiter.
void pos_cond_signal(PosCond* cond);
void pos_cond_broadcast(PosCond* cond);

// ---------------------------------------------------------------------------
// Used by pos_check.
// ---------------------------------------------------------------------------

/// Copies the calling thread's name (or "" when unknown) and returns its owner
/// tag. Gives up on the registry lock after `timeout_ms` so a crash report can
/// never hang.
uint32_t pos_thread_describe_current(char* name, uint32_t name_size, uint32_t timeout_ms);

#ifdef __cplusplus
}
#endif
