/*
 * Host test program for fc_services' pure logic. Built by tools/run_host_tests.py.
 *   fc_services_host            run every suite
 *   fc_services_host <suite>    run one suite ("evq", "input", "util", "apps", "shutdown", "m22", "settings", "power", "sound", "link", "guard", "migrate")
 */
#include "fc_test.h"

extern const FcTestSuite fc_svc_suite_evq;
extern const FcTestSuite fc_svc_suite_input;
extern const FcTestSuite fc_svc_suite_util;
extern const FcTestSuite fc_svc_suite_apps;
extern const FcTestSuite fc_svc_suite_shutdown;
extern const FcTestSuite fc_svc_suite_m22;
extern const FcTestSuite fc_svc_suite_settings;
extern const FcTestSuite fc_svc_suite_power;
extern const FcTestSuite fc_svc_suite_sound;
extern const FcTestSuite fc_svc_suite_link;
extern const FcTestSuite fc_svc_suite_guard;
extern const FcTestSuite fc_svc_suite_migrate;

int main(int argc, char** argv) {
    static const FcTestSuite* const suites[] = {
        &fc_svc_suite_evq,
        &fc_svc_suite_input,
        &fc_svc_suite_util,
        &fc_svc_suite_apps,
        &fc_svc_suite_shutdown,
        &fc_svc_suite_m22,
        &fc_svc_suite_settings,
        &fc_svc_suite_power,
        &fc_svc_suite_sound,
        &fc_svc_suite_link,
        &fc_svc_suite_guard,
        &fc_svc_suite_migrate,
    };
    const FcTestResult res = fc_test_run(suites, (int)(sizeof(suites) / sizeof(suites[0])),
                                           argc > 1 ? argv[1] : NULL);
    return (res.failed == 0 && res.run > 0) ? 0 : 1;
}
