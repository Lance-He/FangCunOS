/*
 * Host test program for pos_services' pure logic. Built by tools/run_host_tests.py.
 *   pos_services_host            run every suite
 *   pos_services_host <suite>    run one suite ("evq", "input", "util", "apps", "shutdown", "m22", "settings", "power", "sound", "link", "guard")
 */
#include "pos_test.h"

extern const PosTestSuite pos_svc_suite_evq;
extern const PosTestSuite pos_svc_suite_input;
extern const PosTestSuite pos_svc_suite_util;
extern const PosTestSuite pos_svc_suite_apps;
extern const PosTestSuite pos_svc_suite_shutdown;
extern const PosTestSuite pos_svc_suite_m22;
extern const PosTestSuite pos_svc_suite_settings;
extern const PosTestSuite pos_svc_suite_power;
extern const PosTestSuite pos_svc_suite_sound;
extern const PosTestSuite pos_svc_suite_link;
extern const PosTestSuite pos_svc_suite_guard;

int main(int argc, char** argv) {
    static const PosTestSuite* const suites[] = {
        &pos_svc_suite_evq,
        &pos_svc_suite_input,
        &pos_svc_suite_util,
        &pos_svc_suite_apps,
        &pos_svc_suite_shutdown,
        &pos_svc_suite_m22,
        &pos_svc_suite_settings,
        &pos_svc_suite_power,
        &pos_svc_suite_sound,
        &pos_svc_suite_link,
        &pos_svc_suite_guard,
    };
    const PosTestResult res = pos_test_run(suites, (int)(sizeof(suites) / sizeof(suites[0])),
                                           argc > 1 ? argv[1] : NULL);
    return (res.failed == 0 && res.run > 0) ? 0 : 1;
}
