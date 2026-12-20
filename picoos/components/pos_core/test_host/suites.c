#include "pos_core_suites.h"

const PosTestSuite* const pos_core_suites[] = {
    &pos_core_suite_status,
    &pos_core_suite_mutex,
    &pos_core_suite_semaphore,
    &pos_core_suite_thread,
    &pos_core_suite_mq,
    &pos_core_suite_pubsub,
    &pos_core_suite_record,
    &pos_core_suite_timer,
#if defined(POS_HOST) && POS_HOST
    &pos_core_suite_check,
#endif
};

const int pos_core_suite_count = (int)(sizeof(pos_core_suites) / sizeof(pos_core_suites[0]));
