#include "fc_core.h"
#include "fc_core_suites.h"
#include "test_util.h"

// ---------------------------------------------------------------------------
// fc_mutex
// ---------------------------------------------------------------------------

FC_TEST(recursive_lock) {
    FcMutex* m = fc_mutex_alloc();
    FC_REQUIRE(m != NULL);
    for (int i = 0; i < 3; i++) FC_EXPECT_EQ_INT(fc_mutex_acquire(m, 0), FcOk);
    for (int i = 0; i < 3; i++) FC_EXPECT_EQ_INT(fc_mutex_release(m), FcOk);
    FC_EXPECT_EQ_INT(fc_mutex_release(m), FcErrInvalidState);
    fc_mutex_free(m);
}

FC_TEST(release_when_not_held) {
    FcMutex* m = fc_mutex_alloc();
    FC_REQUIRE(m != NULL);
    FC_EXPECT_EQ_INT(fc_mutex_release(m), FcErrInvalidState);
    FC_EXPECT_EQ_INT(fc_mutex_acquire(NULL, 0), FcErrInvalidArg);
    FC_EXPECT_EQ_INT(fc_mutex_release(NULL), FcErrInvalidArg);
    fc_mutex_free(m);
    fc_mutex_free(NULL);
}

typedef struct {
    FcMutex* m;
    FcStatus release;
    FcStatus acquire;
    uint32_t took;
} OtherCtx;

static int32_t other_thread(void* p) {
    OtherCtx* c = p;
    c->release = fc_mutex_release(c->m);       // not ours
    const uint32_t start = fc_tick_ms();
    c->acquire = fc_mutex_acquire(c->m, 60);   // held by the test thread
    c->took = test_since(start);
    if (c->acquire == FcOk) fc_mutex_release(c->m);
    return 0;
}

FC_TEST(other_thread_cannot_release_or_take) {
    OtherCtx c = { fc_mutex_alloc(), FcOk, FcOk, 0 };
    FC_REQUIRE(c.m != NULL);
    FC_REQUIRE(fc_mutex_acquire(c.m, 0) == FcOk);
    FcThread* t = test_thread_start("mx_other", other_thread, &c);
    FC_REQUIRE(t != NULL);
    FC_EXPECT_EQ_INT(test_thread_finish(t), 0);
    FC_EXPECT_EQ_INT(c.release, FcErrInvalidState);
    FC_EXPECT_EQ_INT(c.acquire, FcErrTimeout);
    FC_EXPECT(c.took >= 55);
    FC_EXPECT_EQ_INT(fc_mutex_release(c.m), FcOk);
    fc_mutex_free(c.m);
}

#define COUNTER_LOOPS 100000

typedef struct {
    FcMutex* m;
    volatile uint32_t counter;
} CounterCtx;

static int32_t counter_thread(void* p) {
    CounterCtx* c = p;
    for (int i = 0; i < COUNTER_LOOPS; i++) {
        if (fc_mutex_acquire(c->m, FC_FOREVER) != FcOk) return -1;
        // Read-modify-write in two steps so a missing lock would lose updates.
        uint32_t v = c->counter;
        c->counter = v + 1;
        if (fc_mutex_release(c->m) != FcOk) return -2;
        // Let the idle tasks run now and then (device task watchdog).
        if ((i & 0x3FFF) == 0x3FFF) fc_delay_ms(1);
    }
    return 0;
}

FC_TEST(two_threads_count_to_200000) {
    CounterCtx c = { fc_mutex_alloc(), 0 };
    FC_REQUIRE(c.m != NULL);
    FcThread* a = test_thread_start("mx_a", counter_thread, &c);
    FcThread* b = test_thread_start("mx_b", counter_thread, &c);
    FC_REQUIRE(a != NULL && b != NULL);
    // 30 s bound: contended hand-offs are slow on some hosts.
    int32_t ca = INT32_MIN, cb = INT32_MIN;
    FC_EXPECT_EQ_INT(fc_thread_join(a, 30000, &ca), FcOk);
    FC_EXPECT_EQ_INT(fc_thread_join(b, 30000, &cb), FcOk);
    FC_EXPECT_EQ_INT(ca, 0);
    FC_EXPECT_EQ_INT(cb, 0);
    fc_thread_free(a);
    fc_thread_free(b);
    FC_EXPECT_EQ_INT(c.counter, 2 * COUNTER_LOOPS);
    fc_mutex_free(c.m);
}

static const FcTestCase k_mutex_cases[] = {
    FC_CASE(recursive_lock),
    FC_CASE(release_when_not_held),
    FC_CASE(other_thread_cannot_release_or_take),
    FC_CASE(two_threads_count_to_200000),
};
const FcTestSuite fc_core_suite_mutex = FC_SUITE("mutex", k_mutex_cases);

// ---------------------------------------------------------------------------
// fc_semaphore
// ---------------------------------------------------------------------------

FC_TEST(count_limits) {
    FC_EXPECT(fc_semaphore_alloc(0, 0) == NULL);
    FC_EXPECT(fc_semaphore_alloc(2, 3) == NULL);
    FcSemaphore* s = fc_semaphore_alloc(3, 1);
    FC_REQUIRE(s != NULL);
    FC_EXPECT_EQ_INT(fc_semaphore_count(s), 1);
    FC_EXPECT_EQ_INT(fc_semaphore_release(s), FcOk);
    FC_EXPECT_EQ_INT(fc_semaphore_release(s), FcOk);
    FC_EXPECT_EQ_INT(fc_semaphore_count(s), 3);
    FC_EXPECT_EQ_INT(fc_semaphore_release(s), FcErrInvalidState);
    FC_EXPECT_EQ_INT(fc_semaphore_count(s), 3);
    for (int i = 0; i < 3; i++) FC_EXPECT_EQ_INT(fc_semaphore_acquire(s, 0), FcOk);
    FC_EXPECT_EQ_INT(fc_semaphore_acquire(s, 0), FcErrTimeout);
    FC_EXPECT_EQ_INT(fc_semaphore_count(s), 0);
    FC_EXPECT_EQ_INT(fc_semaphore_acquire(NULL, 0), FcErrInvalidArg);
    FC_EXPECT_EQ_INT(fc_semaphore_release(NULL), FcErrInvalidArg);
    FC_EXPECT_EQ_INT(fc_semaphore_count(NULL), 0);
    fc_semaphore_free(s);
    fc_semaphore_free(NULL);
}

FC_TEST(acquire_times_out) {
    FcSemaphore* s = fc_semaphore_alloc(1, 0);
    FC_REQUIRE(s != NULL);
    const uint32_t start = fc_tick_ms();
    FC_EXPECT_EQ_INT(fc_semaphore_acquire(s, 60), FcErrTimeout);
    const uint32_t took = test_since(start);
    FC_EXPECT(took >= 55);
    FC_EXPECT(took < TEST_SLOW_MS);
    fc_semaphore_free(s);
}

static int32_t sem_waiter(void* p) {
    return (int32_t)fc_semaphore_acquire((FcSemaphore*)p, TEST_SLOW_MS);
}

FC_TEST(release_wakes_other_thread) {
    FcSemaphore* s = fc_semaphore_alloc(1, 0);
    FC_REQUIRE(s != NULL);
    FcThread* t = test_thread_start("sem_wait", sem_waiter, s);
    FC_REQUIRE(t != NULL);
    fc_delay_ms(50);
    FC_EXPECT_EQ_INT(fc_thread_join(t, 0, NULL), FcErrTimeout);
    FC_EXPECT_EQ_INT(fc_semaphore_release(s), FcOk);
    FC_EXPECT_EQ_INT(test_thread_finish(t), FcOk);
    FC_EXPECT_EQ_INT(fc_semaphore_count(s), 0);
    fc_semaphore_free(s);
}

static const FcTestCase k_sem_cases[] = {
    FC_CASE(count_limits),
    FC_CASE(acquire_times_out),
    FC_CASE(release_wakes_other_thread),
};
const FcTestSuite fc_core_suite_semaphore = FC_SUITE("semaphore", k_sem_cases);
