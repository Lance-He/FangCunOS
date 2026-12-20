/*
 * Host test program for fc_hal's pure logic. Built by tools/run_host_tests.py.
 *   fc_hal_host            run every suite
 *   fc_hal_host <suite>    run one suite ("keymap", "refresh")
 */
#include "fc_test.h"

extern const FcTestSuite fc_hal_suite_keymap;
extern const FcTestSuite fc_hal_suite_refresh;

int main(int argc, char** argv) {
    static const FcTestSuite* const suites[] = {
        &fc_hal_suite_keymap,
        &fc_hal_suite_refresh,
    };
    const FcTestResult res = fc_test_run(suites, (int)(sizeof(suites) / sizeof(suites[0])),
                                           argc > 1 ? argv[1] : NULL);
    return (res.failed == 0 && res.run > 0) ? 0 : 1;
}
