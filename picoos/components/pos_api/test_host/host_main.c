/*
 * Host test program for pos_api: the symbol whitelist and the pure parts of the
 * system dialog. Built by tools/run_host_tests.py.
 *   pos_api_host            run every suite
 *   pos_api_host <suite>    run one suite ("symbols", "dialog", "files")
 */
#include "pos_test.h"

extern const PosTestSuite pos_api_suite_symbols;
extern const PosTestSuite pos_api_suite_dialog;
extern const PosTestSuite pos_api_suite_files;

int main(int argc, char** argv) {
    static const PosTestSuite* const suites[] = { &pos_api_suite_symbols, &pos_api_suite_dialog, &pos_api_suite_files };
    const PosTestResult res = pos_test_run(suites, (int)(sizeof(suites) / sizeof(suites[0])),
                                           argc > 1 ? argv[1] : NULL);
    return (res.failed == 0 && res.run > 0) ? 0 : 1;
}
