/*
 * Host test program for pos_ui. Built by tools/run_host_tests.py.
 *   pos_ui_host            run every suite
 *   pos_ui_host <suite>    run one suite ("canvas", "utf8", "text")
 */
#include "pos_test.h"

extern const PosTestSuite pos_ui_suite_canvas;
extern const PosTestSuite pos_ui_suite_utf8;
extern const PosTestSuite pos_ui_suite_text;

int main(int argc, char** argv) {
    static const PosTestSuite* const suites[] = {
        &pos_ui_suite_canvas,
        &pos_ui_suite_utf8,
        &pos_ui_suite_text,
    };
    const PosTestResult res = pos_test_run(suites, (int)(sizeof(suites) / sizeof(suites[0])),
                                           argc > 1 ? argv[1] : NULL);
    return (res.failed == 0 && res.run > 0) ? 0 : 1;
}
