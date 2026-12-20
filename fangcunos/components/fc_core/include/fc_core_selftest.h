/*
 * fc_core on-device self-test. Runs the same test sources as the host test
 * program (components/fc_core/test_host/), except the fc_check suite, which
 * would have to really restart the device.
 */
#pragma once

#include "fc_test.h"

#ifdef __cplusplus
extern "C" {
#endif

// Runs every fc_core suite on the device. Prints one line per case and a summary.
FcTestResult fc_core_selftest(void);

#ifdef __cplusplus
}
#endif
