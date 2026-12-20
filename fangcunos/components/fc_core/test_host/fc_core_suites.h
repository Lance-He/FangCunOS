/*
 * fc_core test suites. The same sources build into the host test program
 * (host_main.c) and into the firmware (fc_core_selftest.c).
 */
#pragma once

#include "fc_test.h"

#ifdef __cplusplus
extern "C" {
#endif

extern const FcTestSuite fc_core_suite_status;
extern const FcTestSuite fc_core_suite_mutex;
extern const FcTestSuite fc_core_suite_semaphore;
extern const FcTestSuite fc_core_suite_thread;
extern const FcTestSuite fc_core_suite_mq;
extern const FcTestSuite fc_core_suite_pubsub;
extern const FcTestSuite fc_core_suite_record;
extern const FcTestSuite fc_core_suite_timer;
#if defined(FC_HOST) && FC_HOST
extern const FcTestSuite fc_core_suite_check;   // needs the host restart hook
#endif

extern const FcTestSuite* const fc_core_suites[];
extern const int fc_core_suite_count;

#ifdef __cplusplus
}
#endif
