/*
 * Host test program for the desktop's pure logic. Built by tools/run_host_tests.py.
 *   desktop_host            run every suite
 *   desktop_host <suite>    run one suite ("hit", "paging", "format", "frame", "keyboard",
 *                          "time", "values", "flow")
 */
#include "pos_test.h"

extern const PosTestSuite desktop_suite_hit;
extern const PosTestSuite desktop_suite_paging;
extern const PosTestSuite desktop_suite_format;
extern const PosTestSuite desktop_suite_flow;
extern const PosTestSuite desktop_suite_frame;
extern const PosTestSuite desktop_suite_keyboard;
extern const PosTestSuite desktop_suite_time;
extern const PosTestSuite desktop_suite_values;

int main(int argc, char** argv) {
    static const PosTestSuite* const suites[] = {
        &desktop_suite_hit,
        &desktop_suite_paging,
        &desktop_suite_format,
        &desktop_suite_frame,
        &desktop_suite_keyboard,
        &desktop_suite_time,
        &desktop_suite_values,
        &desktop_suite_flow,
    };
    const PosTestResult res = pos_test_run(suites, (int)(sizeof(suites) / sizeof(suites[0])),
                                           argc > 1 ? argv[1] : NULL);
    return (res.failed == 0 && res.run > 0) ? 0 : 1;
}
