#include "pos_core.h"
#include "pos_core_suites.h"
#include "test_util.h"

// ---------------------------------------------------------------------------
// pos_mutex
// ---------------------------------------------------------------------------

POS_TEST(recursive_lock) {
    PosMutex* m = pos_mutex_alloc();
    POS_REQUIRE(m != NULL);
    for (int i = 0; i < 3; i++) POS_EXPECT_EQ_INT(pos_mutex_acquire(m, 0), PosOk);
    for (int i = 0; i < 3; i++) POS_EXPECT_EQ_INT(pos_mutex_release(m), PosOk);
    POS_EXPECT_EQ_INT(pos_mutex_release(m), PosErrInvalidState);
    pos_mutex_free(m);
}

POS_TEST(release_when_not_held) {
    PosMutex* m = pos_mutex_alloc();
    POS_REQUIRE(m != NULL);
    POS_EXPECT_EQ_INT(pos_mutex_release(m), PosErrInvalidState);
    POS_EXPECT_EQ_INT(pos_mutex_acquire(NULL, 0), PosErrInvalidArg);
    POS_EXPECT_EQ_INT(pos_mutex_release(NULL), PosErrInvalidArg);
    pos_mutex_free(m);
    pos_mutex_free(NULL);
}

typedef struct {
    PosMutex* m;
    PosStatus release;
    PosStatus acquire;
    uint32_t took;
} OtherCtx;

static int32_t other_thread(void* p) {
    OtherCtx* c = p;
    c->release = pos_mutex_release(c->m);       // not ours
    const uint32_t start = pos_tick_ms();
    c->acquire = pos_mutex_acquire(c->m, 60);   // held by the test thread
    c->took = test_since(start);
    if (c->acquire == PosOk) pos_mutex_release(c->m);
    return 0;
}

POS_TEST(other_thread_cannot_release_or_take) {
    OtherCtx c = { pos_mutex_alloc(), PosOk, PosOk, 0 };
    POS_REQUIRE(c.m != NULL);
    POS_REQUIRE(pos_mutex_acquire(c.m, 0) == PosOk);
    PosThread* t = test_thread_start("mx_other", other_thread, &c);
    POS_REQUIRE(t != NULL);
    POS_EXPECT_EQ_INT(test_thread_finish(t), 0);
    POS_EXPECT_EQ_INT(c.release, PosErrInvalidState);
    POS_EXPECT_EQ_INT(c.acquire, PosErrTimeout);
    POS_EXPECT(c.took >= 55);
    POS_EXPECT_EQ_INT(pos_mutex_release(c.m), PosOk);
    pos_mutex_free(c.m);
}

#define COUNTER_LOOPS 100000

typedef struct {
    PosMutex* m;
    volatile uint32_t counter;
} CounterCtx;

static int32_t counter_thread(void* p) {
    CounterCtx* c = p;
    for (int i = 0; i < COUNTER_LOOPS; i++) {
        if (pos_mutex_acquire(c->m, POS_FOREVER) != PosOk) return -1;
        // Read-modify-write in two steps so a missing lock would lose updates.
        uint32_t v = c->counter;
        c->counter = v + 1;
        if (pos_mutex_release(c->m) != PosOk) return -2;
        // Let the idle tasks run now and then (device task watchdog).
        if ((i & 0x3FFF) == 0x3FFF) pos_delay_ms(1);
    }
    return 0;
}

POS_TEST(two_threads_count_to_200000) {
    CounterCtx c = { pos_mutex_alloc(), 0 };
    POS_REQUIRE(c.m != NULL);
    PosThread* a = test_thread_start("mx_a", counter_thread, &c);
    PosThread* b = test_thread_start("mx_b", counter_thread, &c);
    POS_REQUIRE(a != NULL && b != NULL);
    // 30 s bound: contended hand-offs are slow on some hosts.
    int32_t ca = INT32_MIN, cb = INT32_MIN;
    POS_EXPECT_EQ_INT(pos_thread_join(a, 30000, &ca), PosOk);
    POS_EXPECT_EQ_INT(pos_thread_join(b, 30000, &cb), PosOk);
    POS_EXPECT_EQ_INT(ca, 0);
    POS_EXPECT_EQ_INT(cb, 0);
    pos_thread_free(a);
    pos_thread_free(b);
    POS_EXPECT_EQ_INT(c.counter, 2 * COUNTER_LOOPS);
    pos_mutex_free(c.m);
}

static const PosTestCase k_mutex_cases[] = {
    POS_CASE(recursive_lock),
    POS_CASE(release_when_not_held),
    POS_CASE(other_thread_cannot_release_or_take),
    POS_CASE(two_threads_count_to_200000),
};
const PosTestSuite pos_core_suite_mutex = POS_SUITE("mutex", k_mutex_cases);

// ---------------------------------------------------------------------------
// pos_semaphore
// ---------------------------------------------------------------------------

POS_TEST(count_limits) {
    POS_EXPECT(pos_semaphore_alloc(0, 0) == NULL);
    POS_EXPECT(pos_semaphore_alloc(2, 3) == NULL);
    PosSemaphore* s = pos_semaphore_alloc(3, 1);
    POS_REQUIRE(s != NULL);
    POS_EXPECT_EQ_INT(pos_semaphore_count(s), 1);
    POS_EXPECT_EQ_INT(pos_semaphore_release(s), PosOk);
    POS_EXPECT_EQ_INT(pos_semaphore_release(s), PosOk);
    POS_EXPECT_EQ_INT(pos_semaphore_count(s), 3);
    POS_EXPECT_EQ_INT(pos_semaphore_release(s), PosErrInvalidState);
    POS_EXPECT_EQ_INT(pos_semaphore_count(s), 3);
    for (int i = 0; i < 3; i++) POS_EXPECT_EQ_INT(pos_semaphore_acquire(s, 0), PosOk);
    POS_EXPECT_EQ_INT(pos_semaphore_acquire(s, 0), PosErrTimeout);
    POS_EXPECT_EQ_INT(pos_semaphore_count(s), 0);
    POS_EXPECT_EQ_INT(pos_semaphore_acquire(NULL, 0), PosErrInvalidArg);
    POS_EXPECT_EQ_INT(pos_semaphore_release(NULL), PosErrInvalidArg);
    POS_EXPECT_EQ_INT(pos_semaphore_count(NULL), 0);
    pos_semaphore_free(s);
    pos_semaphore_free(NULL);
}

POS_TEST(acquire_times_out) {
    PosSemaphore* s = pos_semaphore_alloc(1, 0);
    POS_REQUIRE(s != NULL);
    const uint32_t start = pos_tick_ms();
    POS_EXPECT_EQ_INT(pos_semaphore_acquire(s, 60), PosErrTimeout);
    const uint32_t took = test_since(start);
    POS_EXPECT(took >= 55);
    POS_EXPECT(took < TEST_SLOW_MS);
    pos_semaphore_free(s);
}

static int32_t sem_waiter(void* p) {
    return (int32_t)pos_semaphore_acquire((PosSemaphore*)p, TEST_SLOW_MS);
}

POS_TEST(release_wakes_other_thread) {
    PosSemaphore* s = pos_semaphore_alloc(1, 0);
    POS_REQUIRE(s != NULL);
    PosThread* t = test_thread_start("sem_wait", sem_waiter, s);
    POS_REQUIRE(t != NULL);
    pos_delay_ms(50);
    POS_EXPECT_EQ_INT(pos_thread_join(t, 0, NULL), PosErrTimeout);
    POS_EXPECT_EQ_INT(pos_semaphore_release(s), PosOk);
    POS_EXPECT_EQ_INT(test_thread_finish(t), PosOk);
    POS_EXPECT_EQ_INT(pos_semaphore_count(s), 0);
    pos_semaphore_free(s);
}

static const PosTestCase k_sem_cases[] = {
    POS_CASE(count_limits),
    POS_CASE(acquire_times_out),
    POS_CASE(release_wakes_other_thread),
};
const PosTestSuite pos_core_suite_semaphore = POS_SUITE("semaphore", k_sem_cases);
