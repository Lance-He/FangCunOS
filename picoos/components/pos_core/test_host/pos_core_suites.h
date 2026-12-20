/*
 * pos_core test suites. The same sources build into the host test program
 * (host_main.c) and into the firmware (pos_core_selftest.c).
 */
#pragma once

#include "pos_test.h"

#ifdef __cplusplus
extern "C" {
#endif

extern const PosTestSuite pos_core_suite_status;
extern const PosTestSuite pos_core_suite_mutex;
extern const PosTestSuite pos_core_suite_semaphore;
extern const PosTestSuite pos_core_suite_thread;
extern const PosTestSuite pos_core_suite_mq;
extern const PosTestSuite pos_core_suite_pubsub;
extern const PosTestSuite pos_core_suite_record;
extern const PosTestSuite pos_core_suite_timer;
#if defined(POS_HOST) && POS_HOST
extern const PosTestSuite pos_core_suite_check;   // needs the host restart hook
#endif

extern const PosTestSuite* const pos_core_suites[];
extern const int pos_core_suite_count;

#ifdef __cplusplus
}
#endif
