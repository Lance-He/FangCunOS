/*
 * pos_core on-device self-test. Runs the same test sources as the host test
 * program (components/pos_core/test_host/), except the pos_check suite, which
 * would have to really restart the device.
 */
#pragma once

#include "pos_test.h"

#ifdef __cplusplus
extern "C" {
#endif

// Runs every pos_core suite on the device. Prints one line per case and a summary.
PosTestResult pos_core_selftest(void);

#ifdef __cplusplus
}
#endif
