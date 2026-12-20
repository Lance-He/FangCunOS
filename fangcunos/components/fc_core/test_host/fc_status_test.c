#include <string.h>

#include "fc_core.h"
#include "fc_core_suites.h"
#include "test_util.h"
#if defined(FC_HOST) && FC_HOST
#include "fc_port.h"
#endif

FC_TEST(status_names) {
    FC_EXPECT(strcmp(fc_status_name(FcOk), "ok") == 0);
    FC_EXPECT(strcmp(fc_status_name(FcErrTimeout), "timeout") == 0);
    FC_EXPECT(strcmp(fc_status_name(FcErrExists), "exists") == 0);
    FC_EXPECT(strcmp(fc_status_name((FcStatus)99), "unknown") == 0);
}

FC_TEST(delay_and_tick) {
    const uint32_t start = fc_tick_ms();
    fc_delay_ms(30);
    const uint32_t took = test_since(start);
    FC_EXPECT(took >= 28);
    FC_EXPECT(took < TEST_SLOW_MS);
    fc_delay_ms(0);  // yields, returns
}

FC_TEST(log_level) {
    const FcLogLevel saved = fc_log_get_level();
    FC_EXPECT_EQ_INT(saved, FcLogInfo);
    fc_log_set_level(FcLogWarn);
    FC_EXPECT_EQ_INT(fc_log_get_level(), FcLogWarn);
    FC_LOGI("fc_test", "this line is filtered out");
    fc_log_set_level((FcLogLevel)42);
    FC_EXPECT_EQ_INT(fc_log_get_level(), FcLogDebug);
    FC_LOGD("fc_test", "debug line %d, trailing newline dropped\n", 1);
    fc_log_set_level(saved);
    FC_LOGI("fc_test", "log ok %s", "x");
}

#if defined(FC_HOST) && FC_HOST
// Waits that span the 32-bit wrap of fc_tick_ms() must end on time.
static void wrap_timer_callback(void* p) {
    test_add((volatile int*)p, 1);
}

FC_TEST(waits_across_tick_wrap) {
    FcSemaphore* sem = fc_semaphore_alloc(1, 0);
    FcMq* mq = fc_mq_alloc(1, 4);
    volatile int fired = 0;
    FcTimer* timer = fc_timer_alloc(FcTimerOnce, wrap_timer_callback, (void*)&fired);
    FC_REQUIRE(sem != NULL && mq != NULL && timer != NULL);
    uint32_t msg = 0;

    fc_port_host_advance_clock_to(0xFFFFFFFFu - 100u);
    uint32_t start = fc_tick_ms();
    FC_EXPECT_EQ_INT(fc_semaphore_acquire(sem, 300), FcErrTimeout);
    uint32_t took = test_since(start);
    FC_EXPECT(fc_tick_ms() < start);  // wrapped during the wait
    FC_EXPECT(took >= 295 && took < TEST_SLOW_MS);

    fc_port_host_advance_clock_to(0xFFFFFFFFu - 100u);
    start = fc_tick_ms();
    FC_EXPECT_EQ_INT(fc_mq_get(mq, &msg, 300), FcErrTimeout);
    took = test_since(start);
    FC_EXPECT(took >= 295 && took < TEST_SLOW_MS);

    fc_port_host_advance_clock_to(0xFFFFFFFFu - 100u);
    start = fc_tick_ms();
    FC_EXPECT(fc_record_open("t.rec.wrap", 300) == NULL);
    took = test_since(start);
    FC_EXPECT(took >= 295 && took < TEST_SLOW_MS);

    fc_port_host_advance_clock_to(0xFFFFFFFFu - 100u);
    start = fc_tick_ms();
    FC_EXPECT_EQ_INT(fc_timer_start(timer, 300), FcOk);
    FC_EXPECT(test_wait_for(&fired, 1));
    took = test_since(start);
    FC_EXPECT(took >= 295 && took < TEST_SLOW_MS);

    fc_timer_free(timer);
    fc_mq_free(mq);
    fc_semaphore_free(sem);
}
#endif

static const FcTestCase k_cases[] = {
    FC_CASE(status_names),
    FC_CASE(delay_and_tick),
    FC_CASE(log_level),
#if defined(FC_HOST) && FC_HOST
    FC_CASE(waits_across_tick_wrap),
#endif
};
const FcTestSuite fc_core_suite_status = FC_SUITE("status", k_cases);
