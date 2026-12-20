#include "pos_core.h"
#include "pos_core_suites.h"
#include "test_util.h"

typedef struct {
    volatile int count;
    volatile int in_callback;
    PosTimer* timer;
    int restart_until;        ///< restart_self: restart while count is below this
    uint32_t callback_ms;     ///< slow_callback: how long each call takes
} TimerCtx;

static void count_callback(void* p) {
    TimerCtx* c = p;
    test_add(&c->count, 1);
}

static void restart_self(void* p) {
    TimerCtx* c = p;
    if (test_add(&c->count, 1) < c->restart_until) pos_timer_start(c->timer, 10);
}

static void slow_callback(void* p) {
    TimerCtx* c = p;
    test_store(&c->in_callback, 1);
    pos_delay_ms(c->callback_ms);   // deliberately blocking, for the test only
    test_add(&c->count, 1);
    test_store(&c->in_callback, 0);
}

POS_TEST(once_fires_once) {
    TimerCtx c = { 0 };
    PosTimer* t = pos_timer_alloc(PosTimerOnce, count_callback, &c);
    POS_REQUIRE(t != NULL);
    POS_EXPECT(!pos_timer_is_running(t));
    POS_EXPECT_EQ_INT(pos_timer_start(t, 30), PosOk);
    POS_EXPECT(pos_timer_is_running(t));
    POS_EXPECT(test_wait_for(&c.count, 1));
    pos_delay_ms(150);
    POS_EXPECT_EQ_INT(test_load(&c.count), 1);
    POS_EXPECT(!pos_timer_is_running(t));
    pos_timer_free(t);
}

POS_TEST(once_not_early) {
    TimerCtx c = { 0 };
    PosTimer* t = pos_timer_alloc(PosTimerOnce, count_callback, &c);
    POS_REQUIRE(t != NULL);
    const uint32_t start = pos_tick_ms();
    POS_EXPECT_EQ_INT(pos_timer_start(t, 80), PosOk);
    POS_EXPECT(test_wait_for(&c.count, 1));
    POS_EXPECT(test_since(start) >= 75);
    pos_timer_free(t);
}

POS_TEST(periodic_rate) {
    TimerCtx c = { 0 };
    PosTimer* t = pos_timer_alloc(PosTimerPeriodic, count_callback, &c);
    POS_REQUIRE(t != NULL);
    const uint32_t start = pos_tick_ms();
    POS_EXPECT_EQ_INT(pos_timer_start(t, 10), PosOk);
    pos_delay_ms(100);
    POS_EXPECT_EQ_INT(pos_timer_stop(t), PosOk);
    const uint32_t window = test_since(start);
    const int n = test_load(&c.count);
    // Ideal is 10 in 100 ms. Coarse host sleeps make it lower; the phase-keeping
    // schedule means it can never exceed one call per elapsed period (+1 for a
    // callback running at stop time).
    POS_EXPECT(n >= 2);
    POS_EXPECT(n <= (int)(window / 10) + 1);
    pos_timer_free(t);
}

POS_TEST(stop_prevents_further_calls) {
    TimerCtx c = { 0 };
    PosTimer* t = pos_timer_alloc(PosTimerPeriodic, count_callback, &c);
    POS_REQUIRE(t != NULL);
    POS_EXPECT_EQ_INT(pos_timer_start(t, 10), PosOk);
    POS_EXPECT(test_wait_for(&c.count, 2));
    POS_EXPECT_EQ_INT(pos_timer_stop(t), PosOk);
    POS_EXPECT(!pos_timer_is_running(t));
    pos_delay_ms(20);   // a callback that was already running may still finish
    const int after_stop = test_load(&c.count);
    pos_delay_ms(100);
    POS_EXPECT_EQ_INT(test_load(&c.count), after_stop);
    pos_timer_free(t);
}

POS_TEST(restart_from_callback) {
    TimerCtx c = { 0 };
    c.restart_until = 3;
    c.timer = pos_timer_alloc(PosTimerOnce, restart_self, &c);
    POS_REQUIRE(c.timer != NULL);
    POS_EXPECT_EQ_INT(pos_timer_start(c.timer, 10), PosOk);
    POS_EXPECT(test_wait_for(&c.count, 3));
    pos_delay_ms(100);
    POS_EXPECT_EQ_INT(test_load(&c.count), 3);
    POS_EXPECT(!pos_timer_is_running(c.timer));
    pos_timer_free(c.timer);
}

POS_TEST(restart_with_new_period) {
    TimerCtx c = { 0 };
    PosTimer* t = pos_timer_alloc(PosTimerOnce, count_callback, &c);
    POS_REQUIRE(t != NULL);
    POS_EXPECT_EQ_INT(pos_timer_start(t, 60000), PosOk);
    POS_EXPECT_EQ_INT(pos_timer_start(t, 20), PosOk);   // replaces the long one
    POS_EXPECT(test_wait_for(&c.count, 1));
    POS_EXPECT(!pos_timer_is_running(t));
    pos_timer_free(t);
}

POS_TEST(free_waits_for_running_callback) {
    TimerCtx c = { 0 };
    c.callback_ms = 50;
    PosTimer* t = pos_timer_alloc(PosTimerPeriodic, slow_callback, &c);
    POS_REQUIRE(t != NULL);
    POS_EXPECT_EQ_INT(pos_timer_start(t, 5), PosOk);
    POS_REQUIRE(test_wait_for(&c.in_callback, 1));
    pos_timer_free(t);
    // The callback is not running now and never runs again.
    POS_EXPECT_EQ_INT(test_load(&c.in_callback), 0);
    const int after_free = test_load(&c.count);
    pos_delay_ms(100);
    POS_EXPECT_EQ_INT(test_load(&c.count), after_free);
    POS_EXPECT_EQ_INT(test_load(&c.in_callback), 0);
}

POS_TEST(many_timers_fire_in_order) {
    // Expiry order across several timers started out of order.
    enum { N = 5 };
    TimerCtx c[N];
    PosTimer* t[N];
    for (int i = 0; i < N; i++) {
        c[i] = (TimerCtx){ 0 };
        t[i] = pos_timer_alloc(PosTimerOnce, count_callback, &c[i]);
        POS_REQUIRE(t[i] != NULL);
    }
    for (int i = N - 1; i >= 0; i--) POS_EXPECT_EQ_INT(pos_timer_start(t[i], 40 + 40 * (uint32_t)i), PosOk);
    POS_EXPECT(test_wait_for(&c[0].count, 1));
    POS_EXPECT_EQ_INT(test_load(&c[N - 1].count), 0);   // fires 160 ms later
    for (int i = 0; i < N; i++) POS_EXPECT(test_wait_for(&c[i].count, 1));
    for (int i = 0; i < N; i++) pos_timer_free(t[i]);
}

POS_TEST(bad_arguments) {
    TimerCtx c = { 0 };
    POS_EXPECT(pos_timer_alloc(PosTimerOnce, NULL, &c) == NULL);
    POS_EXPECT(pos_timer_alloc((PosTimerType)7, count_callback, &c) == NULL);
    PosTimer* t = pos_timer_alloc(PosTimerOnce, count_callback, &c);
    POS_REQUIRE(t != NULL);
    POS_EXPECT_EQ_INT(pos_timer_start(t, 0), PosErrInvalidArg);
    POS_EXPECT_EQ_INT(pos_timer_start(NULL, 10), PosErrInvalidArg);
    POS_EXPECT_EQ_INT(pos_timer_stop(NULL), PosErrInvalidArg);
    POS_EXPECT_EQ_INT(pos_timer_stop(t), PosOk);   // stopping a stopped timer is fine
    POS_EXPECT(!pos_timer_is_running(NULL));
    pos_timer_free(NULL);
    pos_timer_free(t);
}

static const PosTestCase k_cases[] = {
    POS_CASE(once_fires_once),
    POS_CASE(once_not_early),
    POS_CASE(periodic_rate),
    POS_CASE(stop_prevents_further_calls),
    POS_CASE(restart_from_callback),
    POS_CASE(restart_with_new_period),
    POS_CASE(free_waits_for_running_callback),
    POS_CASE(many_timers_fire_in_order),
    POS_CASE(bad_arguments),
};
const PosTestSuite pos_core_suite_timer = POS_SUITE("timer", k_cases);
