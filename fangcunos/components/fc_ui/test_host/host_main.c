/*
 * Host test program for fc_ui. Built by tools/run_host_tests.py.
 *   fc_ui_host            run every suite
 *   fc_ui_host <suite>    run one suite ("canvas", "utf8", "text")
 */
#include "fc_test.h"

extern const FcTestSuite fc_ui_suite_canvas;
extern const FcTestSuite fc_ui_suite_utf8;
extern const FcTestSuite fc_ui_suite_text;

int main(int argc, char** argv) {
    static const FcTestSuite* const suites[] = {
        &fc_ui_suite_canvas,
        &fc_ui_suite_utf8,
        &fc_ui_suite_text,
    };
    const FcTestResult res = fc_test_run(suites, (int)(sizeof(suites) / sizeof(suites[0])),
                                           argc > 1 ? argv[1] : NULL);
    return (res.failed == 0 && res.run > 0) ? 0 : 1;
}
