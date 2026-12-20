#include <string.h>

#include "pos_core.h"
#include "pos_core_suites.h"
#include "test_util.h"
#if defined(POS_HOST) && POS_HOST
#include "pos_port.h"
#endif

POS_TEST(status_names) {
    POS_EXPECT(strcmp(pos_status_name(PosOk), "ok") == 0);
    POS_EXPECT(strcmp(pos_status_name(PosErrTimeout), "timeout") == 0);
    POS_EXPECT(strcmp(pos_status_name(PosErrExists), "exists") == 0);
    POS_EXPECT(strcmp(pos_status_name((PosStatus)99), "unknown") == 0);
}

POS_TEST(delay_and_tick) {
    const uint32_t start = pos_tick_ms();
    pos_delay_ms(30);
    const uint32_t took = test_since(start);
    POS_EXPECT(took >= 28);
    POS_EXPECT(took < TEST_SLOW_MS);
    pos_delay_ms(0);  // yields, returns
}

POS_TEST(log_level) {
    const PosLogLevel saved = pos_log_get_level();
    POS_EXPECT_EQ_INT(saved, PosLogInfo);
    pos_log_set_level(PosLogWarn);
    POS_EXPECT_EQ_INT(pos_log_get_level(), PosLogWarn);
    POS_LOGI("pos_test", "this line is filtered out");
    pos_log_set_level((PosLogLevel)42);
    POS_EXPECT_EQ_INT(pos_log_get_level(), PosLogDebug);
    POS_LOGD("pos_test", "debug line %d, trailing newline dropped\n", 1);
    pos_log_set_level(saved);
    POS_LOGI("pos_test", "log ok %s", "x");
}

#if defined(POS_HOST) && POS_HOST
// Waits that span the 32-bit wrap of pos_tick_ms() must end on time.
static void wrap_timer_callback(void* p) {
    test_add((volatile int*)p, 1);
}

POS_TEST(waits_across_tick_wrap) {
    PosSemaphore* sem = pos_semaphore_alloc(1, 0);
    PosMq* mq = pos_mq_alloc(1, 4);
    volatile int fired = 0;
    PosTimer* timer = pos_timer_alloc(PosTimerOnce, wrap_timer_callback, (void*)&fired);
    POS_REQUIRE(sem != NULL && mq != NULL && timer != NULL);
    uint32_t msg = 0;

    pos_port_host_advance_clock_to(0xFFFFFFFFu - 100u);
    uint32_t start = pos_tick_ms();
    POS_EXPECT_EQ_INT(pos_semaphore_acquire(sem, 300), PosErrTimeout);
    uint32_t took = test_since(start);
    POS_EXPECT(pos_tick_ms() < start);  // wrapped during the wait
    POS_EXPECT(took >= 295 && took < TEST_SLOW_MS);

    pos_port_host_advance_clock_to(0xFFFFFFFFu - 100u);
    start = pos_tick_ms();
    POS_EXPECT_EQ_INT(pos_mq_get(mq, &msg, 300), PosErrTimeout);
    took = test_since(start);
    POS_EXPECT(took >= 295 && took < TEST_SLOW_MS);

    pos_port_host_advance_clock_to(0xFFFFFFFFu - 100u);
    start = pos_tick_ms();
    POS_EXPECT(pos_record_open("t.rec.wrap", 300) == NULL);
    took = test_since(start);
    POS_EXPECT(took >= 295 && took < TEST_SLOW_MS);

    pos_port_host_advance_clock_to(0xFFFFFFFFu - 100u);
    start = pos_tick_ms();
    POS_EXPECT_EQ_INT(pos_timer_start(timer, 300), PosOk);
    POS_EXPECT(test_wait_for(&fired, 1));
    took = test_since(start);
    POS_EXPECT(took >= 295 && took < TEST_SLOW_MS);

    pos_timer_free(timer);
    pos_mq_free(mq);
    pos_semaphore_free(sem);
}
#endif

static const PosTestCase k_cases[] = {
    POS_CASE(status_names),
    POS_CASE(delay_and_tick),
    POS_CASE(log_level),
#if defined(POS_HOST) && POS_HOST
    POS_CASE(waits_across_tick_wrap),
#endif
};
const PosTestSuite pos_core_suite_status = POS_SUITE("status", k_cases);
