#include <string.h>

#include "fc_core.h"
#include "fc_core_suites.h"
#include "test_util.h"

static int32_t return_1234(void* p) {
    (void)p;
    return 1234;
}

FC_TEST(join_returns_exit_code) {
    FcThread* t = test_thread_start("th_ret", return_1234, NULL);
    FC_REQUIRE(t != NULL);
    int32_t code = 0;
    FC_EXPECT_EQ_INT(fc_thread_join(t, TEST_SLOW_MS, &code), FcOk);
    FC_EXPECT_EQ_INT(code, 1234);
    // The handle stays valid after the thread has returned; joining again works.
    code = 0;
    FC_EXPECT_EQ_INT(fc_thread_join(t, 0, &code), FcOk);
    FC_EXPECT_EQ_INT(code, 1234);
    FC_EXPECT(strcmp(fc_thread_name(t), "th_ret") == 0);
    fc_thread_free(t);
}

static int32_t wait_for_release(void* p) {
    return fc_semaphore_acquire((FcSemaphore*)p, TEST_SLOW_MS) == FcOk ? 7 : -1;
}

FC_TEST(join_timeout_leaves_thread_running) {
    FcSemaphore* go = fc_semaphore_alloc(1, 0);
    FC_REQUIRE(go != NULL);
    FcThread* t = test_thread_start("th_wait", wait_for_release, go);
    FC_REQUIRE(t != NULL);
    const uint32_t start = fc_tick_ms();
    FC_EXPECT_EQ_INT(fc_thread_join(t, 60, NULL), FcErrTimeout);
    FC_EXPECT(test_since(start) >= 55);
    // Still running and the handle still valid: release it and collect its code.
    FC_EXPECT_EQ_INT(fc_semaphore_release(go), FcOk);
    FC_EXPECT_EQ_INT(test_thread_finish(t), 7);
    fc_semaphore_free(go);
}

typedef struct {
    FcThread* self_seen;
    uint32_t app;
    char name[16];
    FcStatus self_join;
} SelfCtx;

static int32_t inspect_self(void* p) {
    SelfCtx* c = p;
    c->self_seen = fc_thread_current();
    c->app = fc_thread_current_app();
    strncpy(c->name, fc_thread_name(c->self_seen), sizeof(c->name) - 1);
    c->self_join = fc_thread_join(c->self_seen, 0, NULL);
    return 0;
}

FC_TEST(current_and_app_id) {
    SelfCtx c;
    memset(&c, 0, sizeof(c));
    const FcThreadConfig config = {
        .name = "th_app_with_a_long_name",
        .stack_size = TEST_STACK,
        .priority = FcPriorityLow,
        .core = FC_CORE_ANY,
        .app_id = 42,
    };
    FcThread* t = fc_thread_start(&config, inspect_self, &c);
    FC_REQUIRE(t != NULL);
    FC_EXPECT_EQ_INT(test_thread_finish(t), 0);
    FC_EXPECT(c.self_seen == t);
    FC_EXPECT_EQ_INT(c.app, 42);
    FC_EXPECT(strcmp(c.name, "th_app_with_a_l") == 0);  // 15 characters kept
    FC_EXPECT_EQ_INT(c.self_join, FcErrInvalidState);
    // The host runner's thread (and app_main on the device) is not a fc_thread.
    // A firmware may also run the self-test from a fc_thread; then it is itself.
    FcThread* runner = fc_thread_current();
    if (runner == NULL) FC_EXPECT_EQ_INT(fc_thread_current_app(), FC_APP_NONE);
    FC_EXPECT(runner != t);
}

static int32_t sleep_briefly(void* p) {
    (void)p;
    fc_delay_ms(30);
    return 0;
}

FC_TEST(bad_arguments) {
    FcThreadConfig config = {
        .name = "th_bad",
        .stack_size = 0,
        .priority = FcPriorityNormal,
        .core = FC_CORE_ANY,
        .app_id = FC_APP_NONE,
    };
    FC_EXPECT(fc_thread_start(NULL, return_1234, NULL) == NULL);
    FC_EXPECT(fc_thread_start(&config, NULL, NULL) == NULL);
    config.core = 2;
    FC_EXPECT(fc_thread_start(&config, return_1234, NULL) == NULL);
    config.core = FC_CORE_ANY;
    config.priority = (FcPriority)99;
    FC_EXPECT(fc_thread_start(&config, return_1234, NULL) == NULL);
    config.priority = FcPriorityNormal;
    config.name = NULL;
    FC_EXPECT(fc_thread_start(&config, return_1234, NULL) == NULL);
    FC_EXPECT_EQ_INT(fc_thread_join(NULL, 0, NULL), FcErrInvalidArg);
    fc_thread_free(NULL);
    FC_EXPECT(strcmp(fc_thread_name(NULL), "") == 0);

    // stack_size 0 selects the default and works.
    config.name = "th_default";
    FcThread* t = fc_thread_start(&config, return_1234, NULL);
    FC_REQUIRE(t != NULL);
    FC_EXPECT_EQ_INT(test_thread_finish(t), 1234);
}

FC_TEST(free_before_join_is_deferred) {
    // Contract violation the implementation tolerates: the handle is released
    // by the thread itself when it returns, instead of being freed under it.
    FcThread* t = test_thread_start("th_early", sleep_briefly, NULL);
    FC_REQUIRE(t != NULL);
    fc_thread_free(t);
    fc_delay_ms(150);   // passes when nothing crashed while the thread finished
}

static const FcTestCase k_cases[] = {
    FC_CASE(join_returns_exit_code),
    FC_CASE(join_timeout_leaves_thread_running),
    FC_CASE(current_and_app_id),
    FC_CASE(bad_arguments),
    FC_CASE(free_before_join_is_deferred),
};
const FcTestSuite fc_core_suite_thread = FC_SUITE("thread", k_cases);
