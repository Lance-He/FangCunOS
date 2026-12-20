#include <string.h>

#include "pos_core.h"
#include "pos_core_suites.h"
#include "test_util.h"

static int32_t return_1234(void* p) {
    (void)p;
    return 1234;
}

POS_TEST(join_returns_exit_code) {
    PosThread* t = test_thread_start("th_ret", return_1234, NULL);
    POS_REQUIRE(t != NULL);
    int32_t code = 0;
    POS_EXPECT_EQ_INT(pos_thread_join(t, TEST_SLOW_MS, &code), PosOk);
    POS_EXPECT_EQ_INT(code, 1234);
    // The handle stays valid after the thread has returned; joining again works.
    code = 0;
    POS_EXPECT_EQ_INT(pos_thread_join(t, 0, &code), PosOk);
    POS_EXPECT_EQ_INT(code, 1234);
    POS_EXPECT(strcmp(pos_thread_name(t), "th_ret") == 0);
    pos_thread_free(t);
}

static int32_t wait_for_release(void* p) {
    return pos_semaphore_acquire((PosSemaphore*)p, TEST_SLOW_MS) == PosOk ? 7 : -1;
}

POS_TEST(join_timeout_leaves_thread_running) {
    PosSemaphore* go = pos_semaphore_alloc(1, 0);
    POS_REQUIRE(go != NULL);
    PosThread* t = test_thread_start("th_wait", wait_for_release, go);
    POS_REQUIRE(t != NULL);
    const uint32_t start = pos_tick_ms();
    POS_EXPECT_EQ_INT(pos_thread_join(t, 60, NULL), PosErrTimeout);
    POS_EXPECT(test_since(start) >= 55);
    // Still running and the handle still valid: release it and collect its code.
    POS_EXPECT_EQ_INT(pos_semaphore_release(go), PosOk);
    POS_EXPECT_EQ_INT(test_thread_finish(t), 7);
    pos_semaphore_free(go);
}

typedef struct {
    PosThread* self_seen;
    uint32_t app;
    char name[16];
    PosStatus self_join;
} SelfCtx;

static int32_t inspect_self(void* p) {
    SelfCtx* c = p;
    c->self_seen = pos_thread_current();
    c->app = pos_thread_current_app();
    strncpy(c->name, pos_thread_name(c->self_seen), sizeof(c->name) - 1);
    c->self_join = pos_thread_join(c->self_seen, 0, NULL);
    return 0;
}

POS_TEST(current_and_app_id) {
    SelfCtx c;
    memset(&c, 0, sizeof(c));
    const PosThreadConfig config = {
        .name = "th_app_with_a_long_name",
        .stack_size = TEST_STACK,
        .priority = PosPriorityLow,
        .core = POS_CORE_ANY,
        .app_id = 42,
    };
    PosThread* t = pos_thread_start(&config, inspect_self, &c);
    POS_REQUIRE(t != NULL);
    POS_EXPECT_EQ_INT(test_thread_finish(t), 0);
    POS_EXPECT(c.self_seen == t);
    POS_EXPECT_EQ_INT(c.app, 42);
    POS_EXPECT(strcmp(c.name, "th_app_with_a_l") == 0);  // 15 characters kept
    POS_EXPECT_EQ_INT(c.self_join, PosErrInvalidState);
    // The host runner's thread (and app_main on the device) is not a pos_thread.
    // A firmware may also run the self-test from a pos_thread; then it is itself.
    PosThread* runner = pos_thread_current();
    if (runner == NULL) POS_EXPECT_EQ_INT(pos_thread_current_app(), POS_APP_NONE);
    POS_EXPECT(runner != t);
}

static int32_t sleep_briefly(void* p) {
    (void)p;
    pos_delay_ms(30);
    return 0;
}

POS_TEST(bad_arguments) {
    PosThreadConfig config = {
        .name = "th_bad",
        .stack_size = 0,
        .priority = PosPriorityNormal,
        .core = POS_CORE_ANY,
        .app_id = POS_APP_NONE,
    };
    POS_EXPECT(pos_thread_start(NULL, return_1234, NULL) == NULL);
    POS_EXPECT(pos_thread_start(&config, NULL, NULL) == NULL);
    config.core = 2;
    POS_EXPECT(pos_thread_start(&config, return_1234, NULL) == NULL);
    config.core = POS_CORE_ANY;
    config.priority = (PosPriority)99;
    POS_EXPECT(pos_thread_start(&config, return_1234, NULL) == NULL);
    config.priority = PosPriorityNormal;
    config.name = NULL;
    POS_EXPECT(pos_thread_start(&config, return_1234, NULL) == NULL);
    POS_EXPECT_EQ_INT(pos_thread_join(NULL, 0, NULL), PosErrInvalidArg);
    pos_thread_free(NULL);
    POS_EXPECT(strcmp(pos_thread_name(NULL), "") == 0);

    // stack_size 0 selects the default and works.
    config.name = "th_default";
    PosThread* t = pos_thread_start(&config, return_1234, NULL);
    POS_REQUIRE(t != NULL);
    POS_EXPECT_EQ_INT(test_thread_finish(t), 1234);
}

POS_TEST(free_before_join_is_deferred) {
    // Contract violation the implementation tolerates: the handle is released
    // by the thread itself when it returns, instead of being freed under it.
    PosThread* t = test_thread_start("th_early", sleep_briefly, NULL);
    POS_REQUIRE(t != NULL);
    pos_thread_free(t);
    pos_delay_ms(150);   // passes when nothing crashed while the thread finished
}

static const PosTestCase k_cases[] = {
    POS_CASE(join_returns_exit_code),
    POS_CASE(join_timeout_leaves_thread_running),
    POS_CASE(current_and_app_id),
    POS_CASE(bad_arguments),
    POS_CASE(free_before_join_is_deferred),
};
const PosTestSuite pos_core_suite_thread = POS_SUITE("thread", k_cases);
