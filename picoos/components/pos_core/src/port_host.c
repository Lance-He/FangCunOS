/*
 * pos_port host back end: pthreads. Built only for the host unit tests
 * (tools/run_host_tests.py, POS_HOST=1); never part of the firmware.
 *
 * Differences from the device that tests may rely on:
 *   - the clock starts 8 s before the 32-bit millisecond counter wraps, so every
 *     host run crosses the wrap of pos_tick_ms();
 *   - pos_port_restart() calls a replaceable hook (default abort()) so that
 *     pos_crash() can be tested;
 *   - retained memory is an ordinary static variable.
 */
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "pos_port.h"

// ---------------------------------------------------------------------------
// Clock
// ---------------------------------------------------------------------------

#define HOST_CLOCK_START_MS (0x100000000ull - 8000ull)

static uint64_t s_clock_offset;          // added to the raw clock, atomic access
static uint64_t s_clock_base;            // raw value at first use, atomic access

static uint64_t raw_monotonic_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000ull + (uint64_t)ts.tv_nsec / 1000000ull;
}

uint64_t pos_port_time_ms(void) {
    uint64_t raw = raw_monotonic_ms();
    uint64_t base = __atomic_load_n(&s_clock_base, __ATOMIC_ACQUIRE);
    if (base == 0) {
        uint64_t expected = 0;
        uint64_t mine = raw == 0 ? 1 : raw;
        if (__atomic_compare_exchange_n(&s_clock_base, &expected, mine, false, __ATOMIC_ACQ_REL,
                                        __ATOMIC_ACQUIRE)) {
            base = mine;
        } else {
            base = expected;
        }
    }
    uint64_t since = raw >= base ? raw - base : 0;
    return HOST_CLOCK_START_MS + since + __atomic_load_n(&s_clock_offset, __ATOMIC_ACQUIRE);
}

void pos_port_host_advance_clock_to(uint32_t low32) {
    uint64_t now = pos_port_time_ms();
    uint32_t delta = low32 - (uint32_t)now;
    __atomic_add_fetch(&s_clock_offset, (uint64_t)delta, __ATOMIC_ACQ_REL);
}

void pos_port_sleep_ms(uint32_t ms) {
    if (ms == 0) {
        sched_yield();
        return;
    }
    // Sleep against the monotonic clock so that interrupted sleeps resume.
    uint64_t deadline = raw_monotonic_ms() + ms;
    for (;;) {
        uint64_t now = raw_monotonic_ms();
        if (now >= deadline) return;
        uint64_t left = deadline - now;
        struct timespec ts = { (time_t)(left / 1000u), (long)((left % 1000u) * 1000000L) };
        nanosleep(&ts, NULL);
    }
}

// Absolute CLOCK_REALTIME time for pthread_cond_timedwait, at most `ms` from now.
// Callers loop and recompute against the monotonic clock, so a realtime clock
// step only costs one extra wake-up.
static struct timespec realtime_in(uint64_t ms) {
    if (ms > 200) ms = 200;
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    ts.tv_sec += (time_t)(ms / 1000u);
    ts.tv_nsec += (long)((ms % 1000u) * 1000000L);
    if (ts.tv_nsec >= 1000000000L) {
        ts.tv_sec += 1;
        ts.tv_nsec -= 1000000000L;
    }
    return ts;
}

// Deadline on the raw monotonic clock; UINT64_MAX for POS_PORT_FOREVER.
static uint64_t deadline_for(uint32_t timeout_ms) {
    if (timeout_ms == POS_PORT_FOREVER) return UINT64_MAX;
    return raw_monotonic_ms() + timeout_ms;
}

// One bounded wait on cond. False once the deadline has passed.
static bool cond_wait_until(pthread_cond_t* cond, pthread_mutex_t* mutex, uint64_t deadline) {
    if (deadline == UINT64_MAX) {
        pthread_cond_wait(cond, mutex);
        return true;
    }
    uint64_t now = raw_monotonic_ms();
    if (now >= deadline) return false;
    struct timespec ts = realtime_in(deadline - now);
    int rc = pthread_cond_timedwait(cond, mutex, &ts);
    (void)rc;  // ETIMEDOUT and spurious wake-ups are both handled by the caller's loop
    return true;
}

// ---------------------------------------------------------------------------
// Thread identity
// ---------------------------------------------------------------------------

static _Thread_local uintptr_t t_thread_id;
static uintptr_t s_next_thread_id = 1;

uintptr_t pos_port_thread_id(void) {
    if (t_thread_id == 0) {
        t_thread_id = __atomic_fetch_add(&s_next_thread_id, 1, __ATOMIC_RELAXED);
    }
    return t_thread_id;
}

const char* pos_port_thread_native_name(void) {
    return "";
}

// ---------------------------------------------------------------------------
// Recursive mutex: owner and depth kept explicitly so that "unlock by a thread
// that does not hold it" is reported the same way on every pthreads flavour.
// ---------------------------------------------------------------------------

struct PosPortMutex {
    pthread_mutex_t m;
    pthread_cond_t c;
    uintptr_t owner;
    uint32_t depth;
};

PosPortMutex* pos_port_mutex_create(void) {
    PosPortMutex* mx = calloc(1, sizeof(*mx));
    if (mx == NULL) return NULL;
    if (pthread_mutex_init(&mx->m, NULL) != 0) {
        free(mx);
        return NULL;
    }
    if (pthread_cond_init(&mx->c, NULL) != 0) {
        pthread_mutex_destroy(&mx->m);
        free(mx);
        return NULL;
    }
    return mx;
}

void pos_port_mutex_destroy(PosPortMutex* mx) {
    if (mx == NULL) return;
    pthread_cond_destroy(&mx->c);
    pthread_mutex_destroy(&mx->m);
    free(mx);
}

bool pos_port_mutex_lock(PosPortMutex* mx, uint32_t timeout_ms) {
    const uintptr_t self = pos_port_thread_id();
    const uint64_t deadline = deadline_for(timeout_ms);
    bool ok = false;
    pthread_mutex_lock(&mx->m);
    for (;;) {
        if (mx->depth == 0) {
            mx->owner = self;
            mx->depth = 1;
            ok = true;
            break;
        }
        if (mx->owner == self) {
            mx->depth++;
            ok = true;
            break;
        }
        if (!cond_wait_until(&mx->c, &mx->m, deadline)) break;
    }
    pthread_mutex_unlock(&mx->m);
    return ok;
}

bool pos_port_mutex_unlock(PosPortMutex* mx) {
    const uintptr_t self = pos_port_thread_id();
    bool ok = false;
    pthread_mutex_lock(&mx->m);
    if (mx->depth > 0 && mx->owner == self) {
        ok = true;
        if (--mx->depth == 0) {
            mx->owner = 0;
            pthread_cond_signal(&mx->c);
        }
    }
    pthread_mutex_unlock(&mx->m);
    return ok;
}

// ---------------------------------------------------------------------------
// Counting semaphore
// ---------------------------------------------------------------------------

struct PosPortSem {
    pthread_mutex_t m;
    pthread_cond_t c;
    uint32_t count;
    uint32_t max;
};

PosPortSem* pos_port_sem_create(uint32_t max_count, uint32_t initial_count) {
    if (max_count == 0 || initial_count > max_count) return NULL;
    PosPortSem* s = calloc(1, sizeof(*s));
    if (s == NULL) return NULL;
    if (pthread_mutex_init(&s->m, NULL) != 0) {
        free(s);
        return NULL;
    }
    if (pthread_cond_init(&s->c, NULL) != 0) {
        pthread_mutex_destroy(&s->m);
        free(s);
        return NULL;
    }
    s->count = initial_count;
    s->max = max_count;
    return s;
}

void pos_port_sem_destroy(PosPortSem* s) {
    if (s == NULL) return;
    pthread_cond_destroy(&s->c);
    pthread_mutex_destroy(&s->m);
    free(s);
}

bool pos_port_sem_take(PosPortSem* s, uint32_t timeout_ms) {
    const uint64_t deadline = deadline_for(timeout_ms);
    bool ok = false;
    pthread_mutex_lock(&s->m);
    for (;;) {
        if (s->count > 0) {
            s->count--;
            ok = true;
            break;
        }
        if (timeout_ms == 0) break;
        if (!cond_wait_until(&s->c, &s->m, deadline)) break;
    }
    pthread_mutex_unlock(&s->m);
    return ok;
}

bool pos_port_sem_give(PosPortSem* s) {
    bool ok = false;
    pthread_mutex_lock(&s->m);
    if (s->count < s->max) {
        s->count++;
        ok = true;
        pthread_cond_signal(&s->c);
    }
    pthread_mutex_unlock(&s->m);
    return ok;
}

uint32_t pos_port_sem_count(PosPortSem* s) {
    pthread_mutex_lock(&s->m);
    uint32_t n = s->count;
    pthread_mutex_unlock(&s->m);
    return n;
}

// ---------------------------------------------------------------------------
// Threads
// ---------------------------------------------------------------------------

typedef struct {
    PosPortThreadEntry entry;
    void* arg;
} HostThreadStart;

static void* host_thread_main(void* p) {
    HostThreadStart start = *(HostThreadStart*)p;
    free(p);
    start.entry(start.arg);
    return NULL;
}

bool pos_port_thread_create(const PosPortThreadConfig* config, PosPortThreadEntry entry, void* arg) {
    (void)config;  // name, stack, priority and core have no host meaning
    HostThreadStart* start = malloc(sizeof(*start));
    if (start == NULL) return false;
    start->entry = entry;
    start->arg = arg;

    pthread_attr_t attr;
    if (pthread_attr_init(&attr) != 0) {
        free(start);
        return false;
    }
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    pthread_t th;
    int rc = pthread_create(&th, &attr, host_thread_main, start);
    pthread_attr_destroy(&attr);
    if (rc != 0) {
        free(start);
        return false;
    }
    return true;
}

// ---------------------------------------------------------------------------
// Console
// ---------------------------------------------------------------------------

static pthread_mutex_t s_console_lock = PTHREAD_MUTEX_INITIALIZER;

void pos_port_log_line(int level, const char* tag, const char* line) {
    (void)level;
    (void)tag;
    pthread_mutex_lock(&s_console_lock);
    fputs(line, stdout);
    fputc('\n', stdout);
    fflush(stdout);
    pthread_mutex_unlock(&s_console_lock);
}

// ---------------------------------------------------------------------------
// Retained memory and restart
// ---------------------------------------------------------------------------

static struct {
    bool valid;
    size_t size;
    unsigned char data[POS_PORT_RETAINED_MAX];
} s_retained;

void pos_port_retained_store(const void* data, size_t size) {
    if (data == NULL || size > POS_PORT_RETAINED_MAX) return;
    memcpy(s_retained.data, data, size);
    s_retained.size = size;
    s_retained.valid = true;
}

bool pos_port_retained_load(void* data, size_t size) {
    if (data == NULL || !s_retained.valid || s_retained.size != size) return false;
    memcpy(data, s_retained.data, size);
    return true;
}

void pos_port_retained_clear(void) {
    s_retained.valid = false;
    s_retained.size = 0;
}

static void (*volatile s_restart_hook)(void);

void pos_port_host_set_restart_hook(void (*hook)(void)) {
    s_restart_hook = hook;
}

void pos_port_restart(void) {
    void (*hook)(void) = s_restart_hook;
    if (hook != NULL) hook();
    fflush(stdout);
    abort();
}

// ---------------------------------------------------------------------------
// Once
// ---------------------------------------------------------------------------

bool pos_port_once(PosPortOnce* once, bool (*init)(void)) {
    for (;;) {
        int state = __atomic_load_n(&once->state, __ATOMIC_ACQUIRE);
        if (state == 2) return true;
        if (state == 0) {
            int expected = 0;
            if (__atomic_compare_exchange_n(&once->state, &expected, 1, false, __ATOMIC_ACQ_REL,
                                            __ATOMIC_ACQUIRE)) {
                bool ok = init();
                __atomic_store_n(&once->state, ok ? 2 : 0, __ATOMIC_RELEASE);
                return ok;
            }
            continue;
        }
        pos_port_sleep_ms(1);
    }
}
