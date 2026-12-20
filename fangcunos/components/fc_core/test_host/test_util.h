/*
 * Helpers shared by the fc_core tests. Threads are always fc_threads so the
 * tests build on the device as well.
 */
#pragma once

#include "fc_core.h"

#define TEST_STACK 6144u
/// Generous upper bound for "should happen promptly" waits; hosts can stall.
#define TEST_SLOW_MS 5000u

static inline FcThread* test_thread_start(const char* name, FcThreadFn fn, void* ctx) {
    const FcThreadConfig config = {
        .name = name,
        .stack_size = TEST_STACK,
        .priority = FcPriorityNormal,
        .core = FC_CORE_ANY,
        .app_id = FC_APP_NONE,
    };
    return fc_thread_start(&config, fn, ctx);
}

/// Join with the slow bound and free; returns the exit code, or INT32_MIN when
/// the thread did not finish (it is then leaked rather than freed while running).
static inline int32_t test_thread_finish(FcThread* thread) {
    int32_t code = INT32_MIN;
    if (thread == NULL) return code;
    if (fc_thread_join(thread, TEST_SLOW_MS, &code) != FcOk) return INT32_MIN;
    fc_thread_free(thread);
    return code;
}

static inline uint32_t test_since(uint32_t start_ms) {
    return fc_tick_ms() - start_ms;  // unsigned: correct across the 32-bit wrap
}

static inline int test_load(const volatile int* p) {
    return __atomic_load_n(p, __ATOMIC_ACQUIRE);
}

static inline void test_store(volatile int* p, int v) {
    __atomic_store_n(p, v, __ATOMIC_RELEASE);
}

static inline int test_add(volatile int* p, int v) {
    return __atomic_add_fetch(p, v, __ATOMIC_ACQ_REL);
}

/// Poll until *p >= want or the slow bound passes. True when reached. ("At least",
/// not "equal": a counter may move past `want` between two coarse host polls.)
static inline bool test_wait_for(const volatile int* p, int want) {
    const uint32_t start = fc_tick_ms();
    while (test_load(p) < want) {
        if (test_since(start) > TEST_SLOW_MS) return false;
        fc_delay_ms(1);
    }
    return true;
}
