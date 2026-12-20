/*
 * pos_check needs a restart that comes back: host only. The host port calls a
 * replaceable restart hook, which here longjmp()s back into the thread that
 * failed the check.
 */
#if defined(POS_HOST) && POS_HOST

#include <setjmp.h>
#include <string.h>

#include "pos_core.h"
#include "pos_core_suites.h"
#include "pos_port.h"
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
        pos_check(c->line == 0);
        return -1;  // not reached
    }
    c->returned = 1;
    return 0;
}

POS_TEST(crash_is_recorded_once) {
    PosCrashInfo info;
    while (pos_check_take_crash(&info)) {
    }  // drop anything older
    POS_EXPECT(!pos_check_take_crash(NULL));

    pos_port_host_set_restart_hook(fake_restart);
    s_restarts = 0;
    CrashCtx c = { 0, 0 };
    const PosThreadConfig config = {
        .name = "crasher",
        .stack_size = TEST_STACK,
        .priority = PosPriorityNormal,
        .core = POS_CORE_ANY,
        .app_id = 9,
    };
    PosThread* t = pos_thread_start(&config, crashing_thread, &c);
    POS_REQUIRE(t != NULL);
    POS_EXPECT_EQ_INT(test_thread_finish(t), 0);
    pos_port_host_set_restart_hook(NULL);
    POS_EXPECT_EQ_INT(s_restarts, 1);
    POS_EXPECT_EQ_INT(c.returned, 1);

    memset(&info, 0, sizeof(info));
    POS_REQUIRE(pos_check_take_crash(&info));
    POS_EXPECT(strcmp(info.file, "pos_check_test.c") == 0);
    POS_EXPECT_EQ_INT(info.line, c.line);
    POS_EXPECT(strcmp(info.thread, "crasher") == 0);
    POS_EXPECT_EQ_INT(info.app_id, 9);
    POS_EXPECT(strcmp(info.message, "c->line == 0") == 0);

    POS_EXPECT(!pos_check_take_crash(&info));   // consumed
}

POS_TEST(crash_from_foreign_thread_and_long_text) {
    static char long_path[96];
    static char long_message[96];
    memset(long_path, 'd', sizeof(long_path) - 1);
    long_path[10] = '/';
    long_path[sizeof(long_path) - 1] = '\0';
    memset(long_message, 'm', sizeof(long_message) - 1);
    long_message[sizeof(long_message) - 1] = '\0';

    pos_port_host_set_restart_hook(fake_restart);
    s_restarts = 0;
    if (setjmp(s_back) == 0) {
        pos_crash(long_path, -5, long_message);
    }
    pos_port_host_set_restart_hook(NULL);
    POS_EXPECT_EQ_INT(s_restarts, 1);

    PosCrashInfo info;
    POS_REQUIRE(pos_check_take_crash(&info));
    POS_EXPECT_EQ_INT(strlen(info.file), sizeof(info.file) - 1);   // base name, truncated
    POS_EXPECT_EQ_INT(info.file[0], 'd');
    POS_EXPECT_EQ_INT(info.line, 0);
    POS_EXPECT(strcmp(info.thread, "") == 0);   // test runner thread is not a pos_thread
    POS_EXPECT_EQ_INT(info.app_id, POS_APP_NONE);
    POS_EXPECT_EQ_INT(strlen(info.message), sizeof(info.message) - 1);
    POS_EXPECT(!pos_check_take_crash(&info));
}

static const PosTestCase k_cases[] = {
    POS_CASE(crash_is_recorded_once),
    POS_CASE(crash_from_foreign_thread_and_long_text),
};
const PosTestSuite pos_core_suite_check = POS_SUITE("check", k_cases);

#else
// Device build: pos_check cannot be exercised without really restarting.
typedef int pos_check_test_device_unused;
#endif
