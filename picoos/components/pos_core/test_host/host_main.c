/*
 * Host test program for pos_core (tools/run_host_tests.py). Optional argument:
 * the name of one suite to run.
 */
#include <stdio.h>

#include "pos_core_suites.h"

int main(int argc, char** argv) {
    setvbuf(stdout, NULL, _IOLBF, 0);
    const char* only = argc > 1 ? argv[1] : NULL;
    const PosTestResult res = pos_test_run(pos_core_suites, pos_core_suite_count, only);
    return res.failed == 0 && res.run > 0 ? 0 : 1;
}
