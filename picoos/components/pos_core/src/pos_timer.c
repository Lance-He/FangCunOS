/*
 * pos_timer: software timers served by one thread ("pos_timer") that sleeps
 * until the earliest expiry. Active timers sit in a list sorted by expiry on the
 * 64-bit port clock, so expiry order never breaks when the 32-bit tick wraps.
 *
 * The lock is never held while a callback runs, so callbacks may start and stop
 * timers. `running` names the timer whose callback is in progress;
 * pos_timer_free() waits on `idle` until it is no longer that timer.
 */
#include <stdlib.h>

#include "pos_core_internal.h"
#include "pos_log.h"
#include "pos_port.h"
#include "pos_thread.h"
#include "pos_timer.h"

#define TAG "pos_timer"
#define POS_TIMER_STACK 4096u

struct PosTimer {
    PosTimer* next;          ///< link in the active list
    PosTimerType type;
    PosTimerCallback callback;
    void* ctx;
    uint32_t period_ms;
    uint64_t expiry;         ///< port clock, valid while active
    bool active;             ///< in the active list
    bool free_pending;       ///< freed from inside its own callback: free after it returns
};

static PosPortOnce s_once = POS_PORT_ONCE_INIT;
static PosPortMutex* s_lock;
static PosPortSem* s_wake;          // max 1: "the list changed, recompute the sleep"
static PosCond s_idle;              // broadcast after every callback
static PosTimer* s_active;          // sorted by expiry, earliest first
static PosTimer* s_running;         // callback in progress, or NULL
static uintptr_t s_thread_id;       // native id of the timer thread

static void insert_locked(PosTimer* t) {
    PosTimer** p = &s_active;
    while (*p != NULL && (*p)->expiry <= t->expiry) p = &(*p)->next;  // FIFO among equal expiries
    t->next = *p;
    *p = t;
    t->active = true;
}

static void remove_locked(PosTimer* t) {
    if (!t->active) return;
    for (PosTimer** p = &s_active; *p != NULL; p = &(*p)->next) {
        if (*p == t) {
            *p = t->next;
            break;
        }
    }
    t->next = NULL;
    t->active = false;
}

static int32_t timer_thread(void* arg) {
    (void)arg;
    pos_port_mutex_lock(s_lock, POS_PORT_FOREVER);
    s_thread_id = pos_port_thread_id();
    for (;;) {
        const uint64_t now = pos_port_time_ms();
        PosTimer* t = s_active;
        if (t != NULL && t->expiry <= now) {
            remove_locked(t);
            if (t->type == PosTimerPeriodic) {
                // Keep the phase; after a long stall skip the missed periods
                // instead of firing a burst.
                uint64_t next = t->expiry + t->period_ms;
                if (next <= now) next = now + t->period_ms;
                t->expiry = next;
                insert_locked(t);
            }
            s_running = t;
            pos_port_mutex_unlock(s_lock);

            t->callback(t->ctx);

            pos_port_mutex_lock(s_lock, POS_PORT_FOREVER);
            s_running = NULL;
            if (t->free_pending) {
                remove_locked(t);
                free(t);
            }
            pos_cond_broadcast(&s_idle);
            continue;
        }

        uint32_t wait = POS_PORT_FOREVER;
        if (t != NULL) {
            const uint64_t left = t->expiry - now;
            wait = left > 0x7FFFFFFFull ? 0x7FFFFFFFu : (uint32_t)left;
        }
        pos_port_mutex_unlock(s_lock);
        pos_port_sem_take(s_wake, wait);
        pos_port_mutex_lock(s_lock, POS_PORT_FOREVER);
    }
    return 0;
}

static bool timers_init(void) {
    s_lock = pos_port_mutex_create();
    s_wake = pos_port_sem_create(1, 0);
    const bool cond_ok = pos_cond_init(&s_idle);
    if (s_lock == NULL || s_wake == NULL || !cond_ok) goto fail;

    const PosThreadConfig config = {
        .name = "pos_timer",
        .stack_size = POS_TIMER_STACK,
        .priority = PosPriorityHighest,
        .core = POS_CORE_ANY,
        .app_id = POS_APP_NONE,
    };
    // Never joined: the timer thread lives as long as the system.
    if (pos_thread_start(&config, timer_thread, NULL) == NULL) goto fail;
    return true;

fail:
    POS_LOGE(TAG, "timer service init failed");
    pos_cond_deinit(&s_idle);
    pos_port_sem_destroy(s_wake);
    pos_port_mutex_destroy(s_lock);
    s_wake = NULL;
    s_lock = NULL;
    return false;
}

PosTimer* pos_timer_alloc(PosTimerType type, PosTimerCallback callback, void* ctx) {
    if (callback == NULL || (type != PosTimerOnce && type != PosTimerPeriodic)) return NULL;
    if (!pos_port_once(&s_once, timers_init)) return NULL;
    PosTimer* t = calloc(1, sizeof(*t));
    if (t == NULL) return NULL;
    t->type = type;
    t->callback = callback;
    t->ctx = ctx;
    return t;
}

void pos_timer_free(PosTimer* timer) {
    if (timer == NULL) return;
    pos_port_mutex_lock(s_lock, POS_PORT_FOREVER);
    remove_locked(timer);
    if (s_running == timer) {
        if (pos_port_thread_id() == s_thread_id) {
            // Called from its own callback, which the header forbids. Waiting
            // would deadlock; free it once the callback has returned.
            timer->free_pending = true;
            pos_port_mutex_unlock(s_lock);
            POS_LOGW(TAG, "pos_timer_free called from the timer's own callback");
            return;
        }
        while (s_running == timer) pos_cond_wait(&s_idle, s_lock, POS_DEADLINE_NEVER);
    }
    pos_port_mutex_unlock(s_lock);
    free(timer);
}

PosStatus pos_timer_start(PosTimer* timer, uint32_t period_ms) {
    if (timer == NULL || period_ms == 0) return PosErrInvalidArg;
    pos_port_mutex_lock(s_lock, POS_PORT_FOREVER);
    if (timer->free_pending) {
        pos_port_mutex_unlock(s_lock);
        return PosErrInvalidState;
    }
    remove_locked(timer);
    timer->period_ms = period_ms;
    timer->expiry = pos_port_time_ms() + period_ms;
    insert_locked(timer);
    pos_port_mutex_unlock(s_lock);
    pos_port_sem_give(s_wake);  // fails harmlessly when a wake-up is already pending
    return PosOk;
}

PosStatus pos_timer_stop(PosTimer* timer) {
    if (timer == NULL) return PosErrInvalidArg;
    pos_port_mutex_lock(s_lock, POS_PORT_FOREVER);
    remove_locked(timer);
    pos_port_mutex_unlock(s_lock);
    return PosOk;
}

bool pos_timer_is_running(PosTimer* timer) {
    if (timer == NULL) return false;
    pos_port_mutex_lock(s_lock, POS_PORT_FOREVER);
    const bool active = timer->active;
    pos_port_mutex_unlock(s_lock);
    return active;
}
