/*
 * Host test program for fc_api: the symbol whitelist and the pure parts of the
 * system dialog. Built by tools/run_host_tests.py.
 *   fc_api_host            run every suite
 *   fc_api_host <suite>    run one suite ("symbols", "dialog", "files")
 */
#include "fc_test.h"

extern const FcTestSuite fc_api_suite_symbols;
extern const FcTestSuite fc_api_suite_dialog;
extern const FcTestSuite fc_api_suite_files;

int main(int argc, char** argv) {
    static const FcTestSuite* const suites[] = { &fc_api_suite_symbols, &fc_api_suite_dialog, &fc_api_suite_files };
    const FcTestResult res = fc_test_run(suites, (int)(sizeof(suites) / sizeof(suites[0])),
                                           argc > 1 ? argv[1] : NULL);
    return (res.failed == 0 && res.run > 0) ? 0 : 1;
}
