/*
 * fc_check needs a restart that comes back: host only. The host port calls a
 * replaceable restart hook, which here longjmp()s back into the thread that
 * failed the check.
 */
#if defined(FC_HOST) && FC_HOST

#include <setjmp.h>
#include <string.h>

#include "fc_core.h"
#include "fc_core_suites.h"
#include "fc_port.h"
#include "test_util.h"

static jmp_buf s_back;
static volatile int s_restarts;

static void fake_restart(void) {
    s_restarts++;
    longjmp(s_back, 1);
}

typedef struct {
    volatile int line;
    volatile int returned;
} CrashCtx;

static int32_t crashing_thread(void* p) {
    CrashCtx* c = p;
    if (setjmp(s_back) == 0) {
        c->line = __LINE__ + 1;
        fc_check(c->line == 0);
        return -1;  // not reached
    }
    c->returned = 1;
    return 0;
}

FC_TEST(crash_is_recorded_once) {
    FcCrashInfo info;
    while (fc_check_take_crash(&info)) {
    }  // drop anything older
    FC_EXPECT(!fc_check_take_crash(NULL));

    fc_port_host_set_restart_hook(fake_restart);
    s_restarts = 0;
    CrashCtx c = { 0, 0 };
    const FcThreadConfig config = {
        .name = "crasher",
        .stack_size = TEST_STACK,
        .priority = FcPriorityNormal,
        .core = FC_CORE_ANY,
        .app_id = 9,
    };
    FcThread* t = fc_thread_start(&config, crashing_thread, &c);
    FC_REQUIRE(t != NULL);
    FC_EXPECT_EQ_INT(test_thread_finish(t), 0);
    fc_port_host_set_restart_hook(NULL);
    FC_EXPECT_EQ_INT(s_restarts, 1);
    FC_EXPECT_EQ_INT(c.returned, 1);

    memset(&info, 0, sizeof(info));
    FC_REQUIRE(fc_check_take_crash(&info));
    FC_EXPECT(strcmp(info.file, "fc_check_test.c") == 0);
    FC_EXPECT_EQ_INT(info.line, c.line);
    FC_EXPECT(strcmp(info.thread, "crasher") == 0);
    FC_EXPECT_EQ_INT(info.app_id, 9);
    FC_EXPECT(strcmp(info.message, "c->line == 0") == 0);

    FC_EXPECT(!fc_check_take_crash(&info));   // consumed
}

FC_TEST(crash_from_foreign_thread_and_long_text) {
    static char long_path[96];
    static char long_message[96];
    memset(long_path, 'd', sizeof(long_path) - 1);
    long_path[10] = '/';
    long_path[sizeof(long_path) - 1] = '\0';
    memset(long_message, 'm', sizeof(long_message) - 1);
    long_message[sizeof(long_message) - 1] = '\0';

    fc_port_host_set_restart_hook(fake_restart);
    s_restarts = 0;
    if (setjmp(s_back) == 0) {
        fc_crash(long_path, -5, long_message);
    }
    fc_port_host_set_restart_hook(NULL);
    FC_EXPECT_EQ_INT(s_restarts, 1);

    FcCrashInfo info;
    FC_REQUIRE(fc_check_take_crash(&info));
    FC_EXPECT_EQ_INT(strlen(info.file), sizeof(info.file) - 1);   // base name, truncated
    FC_EXPECT_EQ_INT(info.file[0], 'd');
    FC_EXPECT_EQ_INT(info.line, 0);
    FC_EXPECT(strcmp(info.thread, "") == 0);   // test runner thread is not a fc_thread
    FC_EXPECT_EQ_INT(info.app_id, FC_APP_NONE);
    FC_EXPECT_EQ_INT(strlen(info.message), sizeof(info.message) - 1);
    FC_EXPECT(!fc_check_take_crash(&info));
}

static const FcTestCase k_cases[] = {
    FC_CASE(crash_is_recorded_once),
    FC_CASE(crash_from_foreign_thread_and_long_text),
};
const FcTestSuite fc_core_suite_check = FC_SUITE("check", k_cases);

#else
// Device build: fc_check cannot be exercised without really restarting.
typedef int fc_check_test_device_unused;
#endif
