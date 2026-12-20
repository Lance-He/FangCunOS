/*
 * Host test program for fc_core (tools/run_host_tests.py). Optional argument:
 * the name of one suite to run.
 */
#include <stdio.h>

#include "fc_core_suites.h"

int main(int argc, char** argv) {
    setvbuf(stdout, NULL, _IOLBF, 0);
    const char* only = argc > 1 ? argv[1] : NULL;
    const FcTestResult res = fc_test_run(fc_core_suites, fc_core_suite_count, only);
    return res.failed == 0 && res.run > 0 ? 0 : 1;
}
