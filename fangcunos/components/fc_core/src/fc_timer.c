/*
 * fc_timer: software timers served by one thread ("fc_timer") that sleeps
 * until the earliest expiry. Active timers sit in a list sorted by expiry on the
 * 64-bit port clock, so expiry order never breaks when the 32-bit tick wraps.
 *
 * The lock is never held while a callback runs, so callbacks may start and stop
 * timers. `running` names the timer whose callback is in progress;
 * fc_timer_free() waits on `idle` until it is no longer that timer.
 */
#include <stdlib.h>

#include "fc_core_internal.h"
#include "fc_log.h"
#include "fc_port.h"
#include "fc_thread.h"
#include "fc_timer.h"

#define TAG "fc_timer"
#define FC_TIMER_STACK 4096u

struct FcTimer {
    FcTimer* next;          ///< link in the active list
    FcTimerType type;
    FcTimerCallback callback;
    void* ctx;
    uint32_t period_ms;
    uint64_t expiry;         ///< port clock, valid while active
    bool active;             ///< in the active list
    bool free_pending;       ///< freed from inside its own callback: free after it returns
};

static FcPortOnce s_once = FC_PORT_ONCE_INIT;
static FcPortMutex* s_lock;
static FcPortSem* s_wake;          // max 1: "the list changed, recompute the sleep"
static FcCond s_idle;              // broadcast after every callback
static FcTimer* s_active;          // sorted by expiry, earliest first
static FcTimer* s_running;         // callback in progress, or NULL
static uintptr_t s_thread_id;       // native id of the timer thread

static void insert_locked(FcTimer* t) {
    FcTimer** p = &s_active;
    while (*p != NULL && (*p)->expiry <= t->expiry) p = &(*p)->next;  // FIFO among equal expiries
    t->next = *p;
    *p = t;
    t->active = true;
}

static void remove_locked(FcTimer* t) {
    if (!t->active) return;
    for (FcTimer** p = &s_active; *p != NULL; p = &(*p)->next) {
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
    fc_port_mutex_lock(s_lock, FC_PORT_FOREVER);
    s_thread_id = fc_port_thread_id();
    for (;;) {
        const uint64_t now = fc_port_time_ms();
        FcTimer* t = s_active;
        if (t != NULL && t->expiry <= now) {
            remove_locked(t);
            if (t->type == FcTimerPeriodic) {
                // Keep the phase; after a long stall skip the missed periods
                // instead of firing a burst.
                uint64_t next = t->expiry + t->period_ms;
                if (next <= now) next = now + t->period_ms;
                t->expiry = next;
                insert_locked(t);
            }
            s_running = t;
            fc_port_mutex_unlock(s_lock);

            t->callback(t->ctx);

            fc_port_mutex_lock(s_lock, FC_PORT_FOREVER);
            s_running = NULL;
            if (t->free_pending) {
                remove_locked(t);
                free(t);
            }
            fc_cond_broadcast(&s_idle);
            continue;
        }

        uint32_t wait = FC_PORT_FOREVER;
        if (t != NULL) {
            const uint64_t left = t->expiry - now;
            wait = left > 0x7FFFFFFFull ? 0x7FFFFFFFu : (uint32_t)left;
        }
        fc_port_mutex_unlock(s_lock);
        fc_port_sem_take(s_wake, wait);
        fc_port_mutex_lock(s_lock, FC_PORT_FOREVER);
    }
    return 0;
}

static bool timers_init(void) {
    s_lock = fc_port_mutex_create();
    s_wake = fc_port_sem_create(1, 0);
    const bool cond_ok = fc_cond_init(&s_idle);
    if (s_lock == NULL || s_wake == NULL || !cond_ok) goto fail;

    const FcThreadConfig config = {
        .name = "fc_timer",
        .stack_size = FC_TIMER_STACK,
        .priority = FcPriorityHighest,
        .core = FC_CORE_ANY,
        .app_id = FC_APP_NONE,
    };
    // Never joined: the timer thread lives as long as the system.
    if (fc_thread_start(&config, timer_thread, NULL) == NULL) goto fail;
    return true;

fail:
    FC_LOGE(TAG, "timer service init failed");
    fc_cond_deinit(&s_idle);
    fc_port_sem_destroy(s_wake);
    fc_port_mutex_destroy(s_lock);
    s_wake = NULL;
    s_lock = NULL;
    return false;
}

FcTimer* fc_timer_alloc(FcTimerType type, FcTimerCallback callback, void* ctx) {
    if (callback == NULL || (type != FcTimerOnce && type != FcTimerPeriodic)) return NULL;
    if (!fc_port_once(&s_once, timers_init)) return NULL;
    FcTimer* t = calloc(1, sizeof(*t));
    if (t == NULL) return NULL;
    t->type = type;
    t->callback = callback;
    t->ctx = ctx;
    return t;
}

void fc_timer_free(FcTimer* timer) {
    if (timer == NULL) return;
    fc_port_mutex_lock(s_lock, FC_PORT_FOREVER);
    remove_locked(timer);
    if (s_running == timer) {
        if (fc_port_thread_id() == s_thread_id) {
            // Called from its own callback, which the header forbids. Waiting
            // would deadlock; free it once the callback has returned.
            timer->free_pending = true;
            fc_port_mutex_unlock(s_lock);
            FC_LOGW(TAG, "fc_timer_free called from the timer's own callback");
            return;
        }
        while (s_running == timer) fc_cond_wait(&s_idle, s_lock, FC_DEADLINE_NEVER);
    }
    fc_port_mutex_unlock(s_lock);
    free(timer);
}

FcStatus fc_timer_start(FcTimer* timer, uint32_t period_ms) {
    if (timer == NULL || period_ms == 0) return FcErrInvalidArg;
    fc_port_mutex_lock(s_lock, FC_PORT_FOREVER);
    if (timer->free_pending) {
        fc_port_mutex_unlock(s_lock);
        return FcErrInvalidState;
    }
    remove_locked(timer);
    timer->period_ms = period_ms;
    timer->expiry = fc_port_time_ms() + period_ms;
    insert_locked(timer);
    fc_port_mutex_unlock(s_lock);
    fc_port_sem_give(s_wake);  // fails harmlessly when a wake-up is already pending
    return FcOk;
}

FcStatus fc_timer_stop(FcTimer* timer) {
    if (timer == NULL) return FcErrInvalidArg;
    fc_port_mutex_lock(s_lock, FC_PORT_FOREVER);
    remove_locked(timer);
    fc_port_mutex_unlock(s_lock);
    return FcOk;
}

bool fc_timer_is_running(FcTimer* timer) {
    if (timer == NULL) return false;
    fc_port_mutex_lock(s_lock, FC_PORT_FOREVER);
    const bool active = timer->active;
    fc_port_mutex_unlock(s_lock);
    return active;
}
