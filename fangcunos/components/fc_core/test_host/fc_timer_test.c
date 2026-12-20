#include "fc_core.h"
#include "fc_core_suites.h"
#include "test_util.h"

typedef struct {
    volatile int count;
    volatile int in_callback;
    FcTimer* timer;
    int restart_until;        ///< restart_self: restart while count is below this
    uint32_t callback_ms;     ///< slow_callback: how long each call takes
} TimerCtx;

static void count_callback(void* p) {
    TimerCtx* c = p;
    test_add(&c->count, 1);
}

static void restart_self(void* p) {
    TimerCtx* c = p;
    if (test_add(&c->count, 1) < c->restart_until) fc_timer_start(c->timer, 10);
}

static void slow_callback(void* p) {
    TimerCtx* c = p;
    test_store(&c->in_callback, 1);
    fc_delay_ms(c->callback_ms);   // deliberately blocking, for the test only
    test_add(&c->count, 1);
    test_store(&c->in_callback, 0);
}

FC_TEST(once_fires_once) {
    TimerCtx c = { 0 };
    FcTimer* t = fc_timer_alloc(FcTimerOnce, count_callback, &c);
    FC_REQUIRE(t != NULL);
    FC_EXPECT(!fc_timer_is_running(t));
    FC_EXPECT_EQ_INT(fc_timer_start(t, 30), FcOk);
    FC_EXPECT(fc_timer_is_running(t));
    FC_EXPECT(test_wait_for(&c.count, 1));
    fc_delay_ms(150);
    FC_EXPECT_EQ_INT(test_load(&c.count), 1);
    FC_EXPECT(!fc_timer_is_running(t));
    fc_timer_free(t);
}

FC_TEST(once_not_early) {
    TimerCtx c = { 0 };
    FcTimer* t = fc_timer_alloc(FcTimerOnce, count_callback, &c);
    FC_REQUIRE(t != NULL);
    const uint32_t start = fc_tick_ms();
    FC_EXPECT_EQ_INT(fc_timer_start(t, 80), FcOk);
    FC_EXPECT(test_wait_for(&c.count, 1));
    FC_EXPECT(test_since(start) >= 75);
    fc_timer_free(t);
}

FC_TEST(periodic_rate) {
    TimerCtx c = { 0 };
    FcTimer* t = fc_timer_alloc(FcTimerPeriodic, count_callback, &c);
    FC_REQUIRE(t != NULL);
    const uint32_t start = fc_tick_ms();
    FC_EXPECT_EQ_INT(fc_timer_start(t, 10), FcOk);
    fc_delay_ms(100);
    FC_EXPECT_EQ_INT(fc_timer_stop(t), FcOk);
    const uint32_t window = test_since(start);
    const int n = test_load(&c.count);
    // Ideal is 10 in 100 ms. Coarse host sleeps make it lower; the phase-keeping
    // schedule means it can never exceed one call per elapsed period (+1 for a
    // callback running at stop time).
    FC_EXPECT(n >= 2);
    FC_EXPECT(n <= (int)(window / 10) + 1);
    fc_timer_free(t);
}

FC_TEST(stop_prevents_further_calls) {
    TimerCtx c = { 0 };
    FcTimer* t = fc_timer_alloc(FcTimerPeriodic, count_callback, &c);
    FC_REQUIRE(t != NULL);
    FC_EXPECT_EQ_INT(fc_timer_start(t, 10), FcOk);
    FC_EXPECT(test_wait_for(&c.count, 2));
    FC_EXPECT_EQ_INT(fc_timer_stop(t), FcOk);
    FC_EXPECT(!fc_timer_is_running(t));
    fc_delay_ms(20);   // a callback that was already running may still finish
    const int after_stop = test_load(&c.count);
    fc_delay_ms(100);
    FC_EXPECT_EQ_INT(test_load(&c.count), after_stop);
    fc_timer_free(t);
}

FC_TEST(restart_from_callback) {
    TimerCtx c = { 0 };
    c.restart_until = 3;
    c.timer = fc_timer_alloc(FcTimerOnce, restart_self, &c);
    FC_REQUIRE(c.timer != NULL);
    FC_EXPECT_EQ_INT(fc_timer_start(c.timer, 10), FcOk);
    FC_EXPECT(test_wait_for(&c.count, 3));
    fc_delay_ms(100);
    FC_EXPECT_EQ_INT(test_load(&c.count), 3);
    FC_EXPECT(!fc_timer_is_running(c.timer));
    fc_timer_free(c.timer);
}

FC_TEST(restart_with_new_period) {
    TimerCtx c = { 0 };
    FcTimer* t = fc_timer_alloc(FcTimerOnce, count_callback, &c);
    FC_REQUIRE(t != NULL);
    FC_EXPECT_EQ_INT(fc_timer_start(t, 60000), FcOk);
    FC_EXPECT_EQ_INT(fc_timer_start(t, 20), FcOk);   // replaces the long one
    FC_EXPECT(test_wait_for(&c.count, 1));
    FC_EXPECT(!fc_timer_is_running(t));
    fc_timer_free(t);
}

FC_TEST(free_waits_for_running_callback) {
    TimerCtx c = { 0 };
    c.callback_ms = 50;
    FcTimer* t = fc_timer_alloc(FcTimerPeriodic, slow_callback, &c);
    FC_REQUIRE(t != NULL);
    FC_EXPECT_EQ_INT(fc_timer_start(t, 5), FcOk);
    FC_REQUIRE(test_wait_for(&c.in_callback, 1));
    fc_timer_free(t);
    // The callback is not running now and never runs again.
    FC_EXPECT_EQ_INT(test_load(&c.in_callback), 0);
    const int after_free = test_load(&c.count);
    fc_delay_ms(100);
    FC_EXPECT_EQ_INT(test_load(&c.count), after_free);
    FC_EXPECT_EQ_INT(test_load(&c.in_callback), 0);
}

FC_TEST(many_timers_fire_in_order) {
    // Expiry order across several timers started out of order.
    enum { N = 5 };
    TimerCtx c[N];
    FcTimer* t[N];
    for (int i = 0; i < N; i++) {
        c[i] = (TimerCtx){ 0 };
        t[i] = fc_timer_alloc(FcTimerOnce, count_callback, &c[i]);
        FC_REQUIRE(t[i] != NULL);
    }
    for (int i = N - 1; i >= 0; i--) FC_EXPECT_EQ_INT(fc_timer_start(t[i], 40 + 40 * (uint32_t)i), FcOk);
    FC_EXPECT(test_wait_for(&c[0].count, 1));
    FC_EXPECT_EQ_INT(test_load(&c[N - 1].count), 0);   // fires 160 ms later
    for (int i = 0; i < N; i++) FC_EXPECT(test_wait_for(&c[i].count, 1));
    for (int i = 0; i < N; i++) fc_timer_free(t[i]);
}

FC_TEST(bad_arguments) {
    TimerCtx c = { 0 };
    FC_EXPECT(fc_timer_alloc(FcTimerOnce, NULL, &c) == NULL);
    FC_EXPECT(fc_timer_alloc((FcTimerType)7, count_callback, &c) == NULL);
    FcTimer* t = fc_timer_alloc(FcTimerOnce, count_callback, &c);
    FC_REQUIRE(t != NULL);
    FC_EXPECT_EQ_INT(fc_timer_start(t, 0), FcErrInvalidArg);
    FC_EXPECT_EQ_INT(fc_timer_start(NULL, 10), FcErrInvalidArg);
    FC_EXPECT_EQ_INT(fc_timer_stop(NULL), FcErrInvalidArg);
    FC_EXPECT_EQ_INT(fc_timer_stop(t), FcOk);   // stopping a stopped timer is fine
    FC_EXPECT(!fc_timer_is_running(NULL));
    fc_timer_free(NULL);
    fc_timer_free(t);
}

static const FcTestCase k_cases[] = {
    FC_CASE(once_fires_once),
    FC_CASE(once_not_early),
    FC_CASE(periodic_rate),
    FC_CASE(stop_prevents_further_calls),
    FC_CASE(restart_from_callback),
    FC_CASE(restart_with_new_period),
    FC_CASE(free_waits_for_running_callback),
    FC_CASE(many_timers_fire_in_order),
    FC_CASE(bad_arguments),
};
const FcTestSuite fc_core_suite_timer = FC_SUITE("timer", k_cases);
