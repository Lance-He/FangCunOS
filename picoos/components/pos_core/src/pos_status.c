/*
 * pos_status: status names, the public clock, sleep, and the private deadline
 * and condition-wait helpers every other primitive uses.
 */
#include <stddef.h>

#include "pos_core_internal.h"
#include "pos_port.h"
#include "pos_status.h"

const char* pos_status_name(PosStatus status) {
    switch (status) {
    case PosOk: return "ok";
    case PosErrTimeout: return "timeout";
    case PosErrNoMem: return "no_mem";
    case PosErrInvalidArg: return "invalid_arg";
    case PosErrInvalidState: return "invalid_state";
    case PosErrNotFound: return "not_found";
    case PosErrExists: return "exists";
    }
    return "unknown";
}

uint32_t pos_tick_ms(void) {
    return (uint32_t)pos_port_time_ms();
}

void pos_delay_ms(uint32_t ms) {
    pos_port_sleep_ms(ms);
}

// ---------------------------------------------------------------------------
// Deadlines
// ---------------------------------------------------------------------------

uint64_t pos_deadline_from_timeout(uint32_t timeout_ms) {
    if (timeout_ms == POS_FOREVER) return POS_DEADLINE_NEVER;
    return pos_port_time_ms() + timeout_ms;
}

uint32_t pos_deadline_remaining(uint64_t deadline) {
    if (deadline == POS_DEADLINE_NEVER) return POS_PORT_FOREVER;
    const uint64_t now = pos_port_time_ms();
    if (now >= deadline) return 0;
    const uint64_t left = deadline - now;
    return left > 0x7FFFFFFFull ? 0x7FFFFFFFu : (uint32_t)left;
}

// ---------------------------------------------------------------------------
// PosCond
//
// `waiters` counts threads that wait and have not been signalled. A signal
// moves one of them out of that count and adds one count to the semaphore.
// A waiter whose wait times out re-takes the lock and then either finds a count
// meant for it (a signal raced with the timeout: it counts as signalled) or
// removes itself from `waiters`. So the semaphore never holds more counts than
// there are signalled-but-not-yet-returned waiters, and no signal is lost.
// ---------------------------------------------------------------------------

#define POS_COND_MAX_WAITERS 0x7FFFFFFFu

bool pos_cond_init(PosCond* cond) {
    cond->waiters = 0;
    cond->sem = pos_port_sem_create(POS_COND_MAX_WAITERS, 0);
    return cond->sem != NULL;
}

void pos_cond_deinit(PosCond* cond) {
    pos_port_sem_destroy(cond->sem);
    cond->sem = NULL;
}

bool pos_cond_wait(PosCond* cond, PosPortMutex* lock, uint64_t deadline) {
    if (pos_deadline_remaining(deadline) == 0) return false;
    cond->waiters++;
    pos_port_mutex_unlock(lock);

    bool signalled = false;
    for (;;) {
        const uint32_t left = pos_deadline_remaining(deadline);
        if (left == 0) break;
        if (pos_port_sem_take(cond->sem, left)) {
            signalled = true;
            break;
        }
    }

    pos_port_mutex_lock(lock, POS_PORT_FOREVER);
    if (!signalled) {
        if (pos_port_sem_take(cond->sem, 0)) {
            signalled = true;
        } else {
            cond->waiters--;
        }
    }
    return signalled;
}

void pos_cond_signal(PosCond* cond) {
    if (cond->waiters > 0) {
        cond->waiters--;
        pos_port_sem_give(cond->sem);
    }
}

void pos_cond_broadcast(PosCond* cond) {
    while (cond->waiters > 0) {
        cond->waiters--;
        pos_port_sem_give(cond->sem);
    }
}
