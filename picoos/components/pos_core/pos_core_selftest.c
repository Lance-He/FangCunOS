/*
 * pos_core_selftest(): the host test suites, run on the device.
 *
 * Takes a few seconds (the mutex suite alone does 200000 lock/unlock pairs).
 * Call it from a task with at least 8 KB of stack that is not a timer callback.
 * It leaves no threads, timers or records behind, apart from the timer service
 * thread, which starts on first use and stays.
 */
#include <stdio.h>

#include "pos_core_selftest.h"
#include "pos_core_suites.h"

PosTestResult pos_core_selftest(void) {
    printf("TEST check.* SKIP (pos_crash restarts the device; covered by the host tests)\n");
    fflush(stdout);
    return pos_test_run(pos_core_suites, pos_core_suite_count, NULL);
}
