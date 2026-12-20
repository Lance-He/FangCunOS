/*
 * Host test program for pos_hal's pure logic. Built by tools/run_host_tests.py.
 *   pos_hal_host            run every suite
 *   pos_hal_host <suite>    run one suite ("keymap", "refresh")
 */
#include "pos_test.h"

extern const PosTestSuite pos_hal_suite_keymap;
extern const PosTestSuite pos_hal_suite_refresh;

int main(int argc, char** argv) {
    static const PosTestSuite* const suites[] = {
        &pos_hal_suite_keymap,
        &pos_hal_suite_refresh,
    };
    const PosTestResult res = pos_test_run(suites, (int)(sizeof(suites) / sizeof(suites[0])),
                                           argc > 1 ? argv[1] : NULL);
    return (res.failed == 0 && res.run > 0) ? 0 : 1;
}
