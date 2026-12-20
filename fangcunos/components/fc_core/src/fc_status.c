/*
 * fc_status: status names, the public clock, sleep, and the private deadline
 * and condition-wait helpers every other primitive uses.
 */
#include <stddef.h>

#include "fc_core_internal.h"
#include "fc_port.h"
#include "fc_status.h"

const char* fc_status_name(FcStatus status) {
    switch (status) {
    case FcOk: return "ok";
    case FcErrTimeout: return "timeout";
    case FcErrNoMem: return "no_mem";
    case FcErrInvalidArg: return "invalid_arg";
    case FcErrInvalidState: return "invalid_state";
    case FcErrNotFound: return "not_found";
    case FcErrExists: return "exists";
    }
    return "unknown";
}

uint32_t fc_tick_ms(void) {
    return (uint32_t)fc_port_time_ms();
}

void fc_delay_ms(uint32_t ms) {
    fc_port_sleep_ms(ms);
}

// ---------------------------------------------------------------------------
// Deadlines
// ---------------------------------------------------------------------------

uint64_t fc_deadline_from_timeout(uint32_t timeout_ms) {
    if (timeout_ms == FC_FOREVER) return FC_DEADLINE_NEVER;
    return fc_port_time_ms() + timeout_ms;
}

uint32_t fc_deadline_remaining(uint64_t deadline) {
    if (deadline == FC_DEADLINE_NEVER) return FC_PORT_FOREVER;
    const uint64_t now = fc_port_time_ms();
    if (now >= deadline) return 0;
    const uint64_t left = deadline - now;
    return left > 0x7FFFFFFFull ? 0x7FFFFFFFu : (uint32_t)left;
}

// ---------------------------------------------------------------------------
// FcCond
//
// `waiters` counts threads that wait and have not been signalled. A signal
// moves one of them out of that count and adds one count to the semaphore.
// A waiter whose wait times out re-takes the lock and then either finds a count
// meant for it (a signal raced with the timeout: it counts as signalled) or
// removes itself from `waiters`. So the semaphore never holds more counts than
// there are signalled-but-not-yet-returned waiters, and no signal is lost.
// ---------------------------------------------------------------------------

#define FC_COND_MAX_WAITERS 0x7FFFFFFFu

bool fc_cond_init(FcCond* cond) {
    cond->waiters = 0;
    cond->sem = fc_port_sem_create(FC_COND_MAX_WAITERS, 0);
    return cond->sem != NULL;
}

void fc_cond_deinit(FcCond* cond) {
    fc_port_sem_destroy(cond->sem);
    cond->sem = NULL;
}

bool fc_cond_wait(FcCond* cond, FcPortMutex* lock, uint64_t deadline) {
    if (fc_deadline_remaining(deadline) == 0) return false;
    cond->waiters++;
    fc_port_mutex_unlock(lock);

    bool signalled = false;
    for (;;) {
        const uint32_t left = fc_deadline_remaining(deadline);
        if (left == 0) break;
        if (fc_port_sem_take(cond->sem, left)) {
            signalled = true;
            break;
        }
    }

    fc_port_mutex_lock(lock, FC_PORT_FOREVER);
    if (!signalled) {
        if (fc_port_sem_take(cond->sem, 0)) {
            signalled = true;
        } else {
            cond->waiters--;
        }
    }
    return signalled;
}

void fc_cond_signal(FcCond* cond) {
    if (cond->waiters > 0) {
        cond->waiters--;
        fc_port_sem_give(cond->sem);
    }
}

void fc_cond_broadcast(FcCond* cond) {
    while (cond->waiters > 0) {
        cond->waiters--;
        fc_port_sem_give(cond->sem);
    }
}
