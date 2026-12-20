#include "fc_core_suites.h"

const FcTestSuite* const fc_core_suites[] = {
    &fc_core_suite_status,
    &fc_core_suite_mutex,
    &fc_core_suite_semaphore,
    &fc_core_suite_thread,
    &fc_core_suite_mq,
    &fc_core_suite_pubsub,
    &fc_core_suite_record,
    &fc_core_suite_timer,
#if defined(FC_HOST) && FC_HOST
    &fc_core_suite_check,
#endif
};

const int fc_core_suite_count = (int)(sizeof(fc_core_suites) / sizeof(fc_core_suites[0]));
