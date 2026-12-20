#include <stdint.h>

#include "pos_core.h"
#include "pos_core_suites.h"
#include "test_util.h"

POS_TEST(fifo_order) {
    PosMq* mq = pos_mq_alloc(4, sizeof(uint32_t));
    POS_REQUIRE(mq != NULL);
    for (uint32_t i = 1; i <= 4; i++) POS_EXPECT_EQ_INT(pos_mq_put(mq, &i, 0), PosOk);
    POS_EXPECT_EQ_INT(pos_mq_count(mq), 4);
    POS_EXPECT_EQ_INT(pos_mq_space(mq), 0);
    for (uint32_t i = 1; i <= 4; i++) {
        uint32_t v = 0;
        POS_EXPECT_EQ_INT(pos_mq_get(mq, &v, 0), PosOk);
        POS_EXPECT_EQ_INT(v, i);
    }
    // Wrap the ring a few times.
    for (uint32_t round = 0; round < 10; round++) {
        for (uint32_t i = 0; i < 3; i++) {
            uint32_t v = round * 10 + i;
            POS_EXPECT_EQ_INT(pos_mq_put(mq, &v, 0), PosOk);
        }
        for (uint32_t i = 0; i < 3; i++) {
            uint32_t v = 0;
            POS_EXPECT_EQ_INT(pos_mq_get(mq, &v, 0), PosOk);
            POS_EXPECT_EQ_INT(v, round * 10 + i);
        }
    }
    POS_EXPECT_EQ_INT(pos_mq_count(mq), 0);
    POS_EXPECT_EQ_INT(pos_mq_space(mq), 4);
    pos_mq_free(mq);
}

POS_TEST(put_times_out_when_full) {
    PosMq* mq = pos_mq_alloc(2, sizeof(uint32_t));
    POS_REQUIRE(mq != NULL);
    uint32_t v = 7;
    POS_EXPECT_EQ_INT(pos_mq_put(mq, &v, 0), PosOk);
    POS_EXPECT_EQ_INT(pos_mq_put(mq, &v, 0), PosOk);
    POS_EXPECT_EQ_INT(pos_mq_put(mq, &v, 0), PosErrTimeout);
    const uint32_t start = pos_tick_ms();
    POS_EXPECT_EQ_INT(pos_mq_put(mq, &v, 60), PosErrTimeout);
    const uint32_t took = test_since(start);
    POS_EXPECT(took >= 55);
    POS_EXPECT(took < TEST_SLOW_MS);
    POS_EXPECT_EQ_INT(pos_mq_count(mq), 2);
    pos_mq_free(mq);
}

POS_TEST(get_times_out_when_empty) {
    PosMq* mq = pos_mq_alloc(2, sizeof(uint32_t));
    POS_REQUIRE(mq != NULL);
    uint32_t v = 0;
    POS_EXPECT_EQ_INT(pos_mq_get(mq, &v, 0), PosErrTimeout);
    const uint32_t start = pos_tick_ms();
    POS_EXPECT_EQ_INT(pos_mq_get(mq, &v, 60), PosErrTimeout);
    const uint32_t took = test_since(start);
    POS_EXPECT(took >= 55);
    POS_EXPECT(took < TEST_SLOW_MS);
    pos_mq_free(mq);
}

typedef struct {
    PosMq* mq;
    uint32_t value;
} GetCtx;

static int32_t blocked_getter(void* p) {
    GetCtx* c = p;
    return (int32_t)pos_mq_get(c->mq, &c->value, POS_FOREVER);
}

POS_TEST(blocked_get_woken_by_put) {
    GetCtx c = { pos_mq_alloc(1, sizeof(uint32_t)), 0 };
    POS_REQUIRE(c.mq != NULL);
    PosThread* t = test_thread_start("mq_get", blocked_getter, &c);
    POS_REQUIRE(t != NULL);
    pos_delay_ms(50);
    POS_EXPECT_EQ_INT(pos_thread_join(t, 0, NULL), PosErrTimeout);  // still blocked
    uint32_t v = 42;
    POS_EXPECT_EQ_INT(pos_mq_put(c.mq, &v, 0), PosOk);
    POS_EXPECT_EQ_INT(test_thread_finish(t), PosOk);
    POS_EXPECT_EQ_INT(c.value, 42);
    pos_mq_free(c.mq);
}

static int32_t blocked_putter(void* p) {
    PosMq* mq = p;
    uint32_t v = 99;
    return (int32_t)pos_mq_put(mq, &v, POS_FOREVER);
}

POS_TEST(blocked_put_woken_by_get) {
    PosMq* mq = pos_mq_alloc(1, sizeof(uint32_t));
    POS_REQUIRE(mq != NULL);
    uint32_t v = 1;
    POS_EXPECT_EQ_INT(pos_mq_put(mq, &v, 0), PosOk);
    PosThread* t = test_thread_start("mq_put", blocked_putter, mq);
    POS_REQUIRE(t != NULL);
    pos_delay_ms(50);
    POS_EXPECT_EQ_INT(pos_thread_join(t, 0, NULL), PosErrTimeout);
    POS_EXPECT_EQ_INT(pos_mq_get(mq, &v, 0), PosOk);
    POS_EXPECT_EQ_INT(v, 1);
    POS_EXPECT_EQ_INT(test_thread_finish(t), PosOk);
    POS_EXPECT_EQ_INT(pos_mq_get(mq, &v, 0), PosOk);
    POS_EXPECT_EQ_INT(v, 99);
    pos_mq_free(mq);
}

#define MPMC_THREADS 4
#define MPMC_PER_THREAD 1000

typedef struct {
    PosMq* mq;
    uint32_t id;
    uint32_t received;
    uint64_t sum;
    uint32_t order_errors;   ///< messages from one producer seen out of order
} MpmcCtx;

static int32_t mpmc_producer(void* p) {
    MpmcCtx* c = p;
    for (uint32_t i = 0; i < MPMC_PER_THREAD; i++) {
        uint32_t msg = (c->id << 16) | i;
        if (pos_mq_put(c->mq, &msg, TEST_SLOW_MS) != PosOk) return -1;
    }
    return 0;
}

static int32_t mpmc_consumer(void* p) {
    MpmcCtx* c = p;
    int32_t last[MPMC_THREADS];
    for (int i = 0; i < MPMC_THREADS; i++) last[i] = -1;
    for (uint32_t i = 0; i < MPMC_PER_THREAD; i++) {
        uint32_t msg = 0;
        if (pos_mq_get(c->mq, &msg, TEST_SLOW_MS) != PosOk) return -1;
        const uint32_t producer = msg >> 16;
        const int32_t seq = (int32_t)(msg & 0xFFFFu);
        if (producer >= MPMC_THREADS) return -2;
        if (seq <= last[producer]) c->order_errors++;
        last[producer] = seq;
        c->received++;
        c->sum += msg;
    }
    return 0;
}

POS_TEST(four_producers_four_consumers) {
    PosMq* mq = pos_mq_alloc(16, sizeof(uint32_t));
    POS_REQUIRE(mq != NULL);
    MpmcCtx prod[MPMC_THREADS] = { 0 };
    MpmcCtx cons[MPMC_THREADS] = { 0 };
    PosThread* threads[2 * MPMC_THREADS] = { 0 };
    for (uint32_t i = 0; i < MPMC_THREADS; i++) {
        cons[i].mq = mq;
        cons[i].id = i;
        threads[i] = test_thread_start("mq_cons", mpmc_consumer, &cons[i]);
        POS_EXPECT(threads[i] != NULL);
    }
    for (uint32_t i = 0; i < MPMC_THREADS; i++) {
        prod[i].mq = mq;
        prod[i].id = i;
        threads[MPMC_THREADS + i] = test_thread_start("mq_prod", mpmc_producer, &prod[i]);
        POS_EXPECT(threads[MPMC_THREADS + i] != NULL);
    }
    for (int i = 0; i < 2 * MPMC_THREADS; i++) {
        if (threads[i] != NULL) POS_EXPECT_EQ_INT(test_thread_finish(threads[i]), 0);
    }

    uint64_t want_sum = 0;
    for (uint32_t p = 0; p < MPMC_THREADS; p++) {
        for (uint32_t i = 0; i < MPMC_PER_THREAD; i++) want_sum += (p << 16) | i;
    }
    uint64_t got_sum = 0;
    uint32_t got_count = 0;
    uint32_t order_errors = 0;
    for (int i = 0; i < MPMC_THREADS; i++) {
        got_sum += cons[i].sum;
        got_count += cons[i].received;
        order_errors += cons[i].order_errors;
    }
    POS_EXPECT_EQ_INT(got_count, MPMC_THREADS * MPMC_PER_THREAD);
    POS_EXPECT(got_sum == want_sum);
    POS_EXPECT_EQ_INT(order_errors, 0);
    POS_EXPECT_EQ_INT(pos_mq_count(mq), 0);
    pos_mq_free(mq);
}

POS_TEST(reset_drops_messages) {
    PosMq* mq = pos_mq_alloc(3, sizeof(uint16_t));
    POS_REQUIRE(mq != NULL);
    for (uint16_t i = 0; i < 3; i++) POS_EXPECT_EQ_INT(pos_mq_put(mq, &i, 0), PosOk);
    pos_mq_reset(mq);
    POS_EXPECT_EQ_INT(pos_mq_count(mq), 0);
    POS_EXPECT_EQ_INT(pos_mq_space(mq), 3);
    uint16_t v = 0;
    POS_EXPECT_EQ_INT(pos_mq_get(mq, &v, 0), PosErrTimeout);
    v = 5;
    POS_EXPECT_EQ_INT(pos_mq_put(mq, &v, 0), PosOk);
    v = 0;
    POS_EXPECT_EQ_INT(pos_mq_get(mq, &v, 0), PosOk);
    POS_EXPECT_EQ_INT(v, 5);
    pos_mq_free(mq);
}

POS_TEST(free_releases_blocked_getter) {
    GetCtx c = { pos_mq_alloc(1, sizeof(uint32_t)), 0 };
    POS_REQUIRE(c.mq != NULL);
    PosThread* t = test_thread_start("mq_get", blocked_getter, &c);
    POS_REQUIRE(t != NULL);
    pos_delay_ms(50);
    pos_mq_free(c.mq);  // returns only after the getter has left
    POS_EXPECT_EQ_INT(test_thread_finish(t), PosErrInvalidState);
}

POS_TEST(bad_arguments) {
    POS_EXPECT(pos_mq_alloc(0, 4) == NULL);
    POS_EXPECT(pos_mq_alloc(4, 0) == NULL);
    uint32_t v = 0;
    POS_EXPECT_EQ_INT(pos_mq_put(NULL, &v, 0), PosErrInvalidArg);
    POS_EXPECT_EQ_INT(pos_mq_get(NULL, &v, 0), PosErrInvalidArg);
    PosMq* mq = pos_mq_alloc(1, sizeof(v));
    POS_REQUIRE(mq != NULL);
    POS_EXPECT_EQ_INT(pos_mq_put(mq, NULL, 0), PosErrInvalidArg);
    POS_EXPECT_EQ_INT(pos_mq_get(mq, NULL, 0), PosErrInvalidArg);
    POS_EXPECT_EQ_INT(pos_mq_count(NULL), 0);
    POS_EXPECT_EQ_INT(pos_mq_space(NULL), 0);
    pos_mq_reset(NULL);
    pos_mq_free(NULL);
    pos_mq_free(mq);
}

static const PosTestCase k_cases[] = {
    POS_CASE(fifo_order),
    POS_CASE(put_times_out_when_full),
    POS_CASE(get_times_out_when_empty),
    POS_CASE(blocked_get_woken_by_put),
    POS_CASE(blocked_put_woken_by_get),
    POS_CASE(four_producers_four_consumers),
    POS_CASE(reset_drops_messages),
    POS_CASE(free_releases_blocked_getter),
    POS_CASE(bad_arguments),
};
const PosTestSuite pos_core_suite_mq = POS_SUITE("mq", k_cases);
