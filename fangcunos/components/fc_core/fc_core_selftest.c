/*
 * fc_core_selftest(): the host test suites, run on the device.
 *
 * Takes a few seconds (the mutex suite alone does 200000 lock/unlock pairs).
 * Call it from a task with at least 8 KB of stack that is not a timer callback.
 * It leaves no threads, timers or records behind, apart from the timer service
 * thread, which starts on first use and stays.
 */
#include <stdio.h>

#include "fc_core_selftest.h"
#include "fc_core_suites.h"

FcTestResult fc_core_selftest(void) {
    printf("TEST check.* SKIP (fc_crash restarts the device; covered by the host tests)\n");
    fflush(stdout);
    return fc_test_run(fc_core_suites, fc_core_suite_count, NULL);
}
