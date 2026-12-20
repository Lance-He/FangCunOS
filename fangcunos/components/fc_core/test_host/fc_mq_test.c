#include <stdint.h>

#include "fc_core.h"
#include "fc_core_suites.h"
#include "test_util.h"

FC_TEST(fifo_order) {
    FcMq* mq = fc_mq_alloc(4, sizeof(uint32_t));
    FC_REQUIRE(mq != NULL);
    for (uint32_t i = 1; i <= 4; i++) FC_EXPECT_EQ_INT(fc_mq_put(mq, &i, 0), FcOk);
    FC_EXPECT_EQ_INT(fc_mq_count(mq), 4);
    FC_EXPECT_EQ_INT(fc_mq_space(mq), 0);
    for (uint32_t i = 1; i <= 4; i++) {
        uint32_t v = 0;
        FC_EXPECT_EQ_INT(fc_mq_get(mq, &v, 0), FcOk);
        FC_EXPECT_EQ_INT(v, i);
    }
    // Wrap the ring a few times.
    for (uint32_t round = 0; round < 10; round++) {
        for (uint32_t i = 0; i < 3; i++) {
            uint32_t v = round * 10 + i;
            FC_EXPECT_EQ_INT(fc_mq_put(mq, &v, 0), FcOk);
        }
        for (uint32_t i = 0; i < 3; i++) {
            uint32_t v = 0;
            FC_EXPECT_EQ_INT(fc_mq_get(mq, &v, 0), FcOk);
            FC_EXPECT_EQ_INT(v, round * 10 + i);
        }
    }
    FC_EXPECT_EQ_INT(fc_mq_count(mq), 0);
    FC_EXPECT_EQ_INT(fc_mq_space(mq), 4);
    fc_mq_free(mq);
}

FC_TEST(put_times_out_when_full) {
    FcMq* mq = fc_mq_alloc(2, sizeof(uint32_t));
    FC_REQUIRE(mq != NULL);
    uint32_t v = 7;
    FC_EXPECT_EQ_INT(fc_mq_put(mq, &v, 0), FcOk);
    FC_EXPECT_EQ_INT(fc_mq_put(mq, &v, 0), FcOk);
    FC_EXPECT_EQ_INT(fc_mq_put(mq, &v, 0), FcErrTimeout);
    const uint32_t start = fc_tick_ms();
    FC_EXPECT_EQ_INT(fc_mq_put(mq, &v, 60), FcErrTimeout);
    const uint32_t took = test_since(start);
    FC_EXPECT(took >= 55);
    FC_EXPECT(took < TEST_SLOW_MS);
    FC_EXPECT_EQ_INT(fc_mq_count(mq), 2);
    fc_mq_free(mq);
}

FC_TEST(get_times_out_when_empty) {
    FcMq* mq = fc_mq_alloc(2, sizeof(uint32_t));
    FC_REQUIRE(mq != NULL);
    uint32_t v = 0;
    FC_EXPECT_EQ_INT(fc_mq_get(mq, &v, 0), FcErrTimeout);
    const uint32_t start = fc_tick_ms();
    FC_EXPECT_EQ_INT(fc_mq_get(mq, &v, 60), FcErrTimeout);
    const uint32_t took = test_since(start);
    FC_EXPECT(took >= 55);
    FC_EXPECT(took < TEST_SLOW_MS);
    fc_mq_free(mq);
}

typedef struct {
    FcMq* mq;
    uint32_t value;
} GetCtx;

static int32_t blocked_getter(void* p) {
    GetCtx* c = p;
    return (int32_t)fc_mq_get(c->mq, &c->value, FC_FOREVER);
}

FC_TEST(blocked_get_woken_by_put) {
    GetCtx c = { fc_mq_alloc(1, sizeof(uint32_t)), 0 };
    FC_REQUIRE(c.mq != NULL);
    FcThread* t = test_thread_start("mq_get", blocked_getter, &c);
    FC_REQUIRE(t != NULL);
    fc_delay_ms(50);
    FC_EXPECT_EQ_INT(fc_thread_join(t, 0, NULL), FcErrTimeout);  // still blocked
    uint32_t v = 42;
    FC_EXPECT_EQ_INT(fc_mq_put(c.mq, &v, 0), FcOk);
    FC_EXPECT_EQ_INT(test_thread_finish(t), FcOk);
    FC_EXPECT_EQ_INT(c.value, 42);
    fc_mq_free(c.mq);
}

static int32_t blocked_putter(void* p) {
    FcMq* mq = p;
    uint32_t v = 99;
    return (int32_t)fc_mq_put(mq, &v, FC_FOREVER);
}

FC_TEST(blocked_put_woken_by_get) {
    FcMq* mq = fc_mq_alloc(1, sizeof(uint32_t));
    FC_REQUIRE(mq != NULL);
    uint32_t v = 1;
    FC_EXPECT_EQ_INT(fc_mq_put(mq, &v, 0), FcOk);
    FcThread* t = test_thread_start("mq_put", blocked_putter, mq);
    FC_REQUIRE(t != NULL);
    fc_delay_ms(50);
    FC_EXPECT_EQ_INT(fc_thread_join(t, 0, NULL), FcErrTimeout);
    FC_EXPECT_EQ_INT(fc_mq_get(mq, &v, 0), FcOk);
    FC_EXPECT_EQ_INT(v, 1);
    FC_EXPECT_EQ_INT(test_thread_finish(t), FcOk);
    FC_EXPECT_EQ_INT(fc_mq_get(mq, &v, 0), FcOk);
    FC_EXPECT_EQ_INT(v, 99);
    fc_mq_free(mq);
}

#define MPMC_THREADS 4
#define MPMC_PER_THREAD 1000

typedef struct {
    FcMq* mq;
    uint32_t id;
    uint32_t received;
    uint64_t sum;
    uint32_t order_errors;   ///< messages from one producer seen out of order
} MpmcCtx;

static int32_t mpmc_producer(void* p) {
    MpmcCtx* c = p;
    for (uint32_t i = 0; i < MPMC_PER_THREAD; i++) {
        uint32_t msg = (c->id << 16) | i;
        if (fc_mq_put(c->mq, &msg, TEST_SLOW_MS) != FcOk) return -1;
    }
    return 0;
}

static int32_t mpmc_consumer(void* p) {
    MpmcCtx* c = p;
    int32_t last[MPMC_THREADS];
    for (int i = 0; i < MPMC_THREADS; i++) last[i] = -1;
    for (uint32_t i = 0; i < MPMC_PER_THREAD; i++) {
        uint32_t msg = 0;
        if (fc_mq_get(c->mq, &msg, TEST_SLOW_MS) != FcOk) return -1;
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

FC_TEST(four_producers_four_consumers) {
    FcMq* mq = fc_mq_alloc(16, sizeof(uint32_t));
    FC_REQUIRE(mq != NULL);
    MpmcCtx prod[MPMC_THREADS] = { 0 };
    MpmcCtx cons[MPMC_THREADS] = { 0 };
    FcThread* threads[2 * MPMC_THREADS] = { 0 };
    for (uint32_t i = 0; i < MPMC_THREADS; i++) {
        cons[i].mq = mq;
        cons[i].id = i;
        threads[i] = test_thread_start("mq_cons", mpmc_consumer, &cons[i]);
        FC_EXPECT(threads[i] != NULL);
    }
    for (uint32_t i = 0; i < MPMC_THREADS; i++) {
        prod[i].mq = mq;
        prod[i].id = i;
        threads[MPMC_THREADS + i] = test_thread_start("mq_prod", mpmc_producer, &prod[i]);
        FC_EXPECT(threads[MPMC_THREADS + i] != NULL);
    }
    for (int i = 0; i < 2 * MPMC_THREADS; i++) {
        if (threads[i] != NULL) FC_EXPECT_EQ_INT(test_thread_finish(threads[i]), 0);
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
    FC_EXPECT_EQ_INT(got_count, MPMC_THREADS * MPMC_PER_THREAD);
    FC_EXPECT(got_sum == want_sum);
    FC_EXPECT_EQ_INT(order_errors, 0);
    FC_EXPECT_EQ_INT(fc_mq_count(mq), 0);
    fc_mq_free(mq);
}

FC_TEST(reset_drops_messages) {
    FcMq* mq = fc_mq_alloc(3, sizeof(uint16_t));
    FC_REQUIRE(mq != NULL);
    for (uint16_t i = 0; i < 3; i++) FC_EXPECT_EQ_INT(fc_mq_put(mq, &i, 0), FcOk);
    fc_mq_reset(mq);
    FC_EXPECT_EQ_INT(fc_mq_count(mq), 0);
    FC_EXPECT_EQ_INT(fc_mq_space(mq), 3);
    uint16_t v = 0;
    FC_EXPECT_EQ_INT(fc_mq_get(mq, &v, 0), FcErrTimeout);
    v = 5;
    FC_EXPECT_EQ_INT(fc_mq_put(mq, &v, 0), FcOk);
    v = 0;
    FC_EXPECT_EQ_INT(fc_mq_get(mq, &v, 0), FcOk);
    FC_EXPECT_EQ_INT(v, 5);
    fc_mq_free(mq);
}

FC_TEST(free_releases_blocked_getter) {
    GetCtx c = { fc_mq_alloc(1, sizeof(uint32_t)), 0 };
    FC_REQUIRE(c.mq != NULL);
    FcThread* t = test_thread_start("mq_get", blocked_getter, &c);
    FC_REQUIRE(t != NULL);
    fc_delay_ms(50);
    fc_mq_free(c.mq);  // returns only after the getter has left
    FC_EXPECT_EQ_INT(test_thread_finish(t), FcErrInvalidState);
}

FC_TEST(bad_arguments) {
    FC_EXPECT(fc_mq_alloc(0, 4) == NULL);
    FC_EXPECT(fc_mq_alloc(4, 0) == NULL);
    uint32_t v = 0;
    FC_EXPECT_EQ_INT(fc_mq_put(NULL, &v, 0), FcErrInvalidArg);
    FC_EXPECT_EQ_INT(fc_mq_get(NULL, &v, 0), FcErrInvalidArg);
    FcMq* mq = fc_mq_alloc(1, sizeof(v));
    FC_REQUIRE(mq != NULL);
    FC_EXPECT_EQ_INT(fc_mq_put(mq, NULL, 0), FcErrInvalidArg);
    FC_EXPECT_EQ_INT(fc_mq_get(mq, NULL, 0), FcErrInvalidArg);
    FC_EXPECT_EQ_INT(fc_mq_count(NULL), 0);
    FC_EXPECT_EQ_INT(fc_mq_space(NULL), 0);
    fc_mq_reset(NULL);
    fc_mq_free(NULL);
    fc_mq_free(mq);
}

static const FcTestCase k_cases[] = {
    FC_CASE(fifo_order),
    FC_CASE(put_times_out_when_full),
    FC_CASE(get_times_out_when_empty),
    FC_CASE(blocked_get_woken_by_put),
    FC_CASE(blocked_put_woken_by_get),
    FC_CASE(four_producers_four_consumers),
    FC_CASE(reset_drops_messages),
    FC_CASE(free_releases_blocked_getter),
    FC_CASE(bad_arguments),
};
const FcTestSuite fc_core_suite_mq = FC_SUITE("mq", k_cases);
