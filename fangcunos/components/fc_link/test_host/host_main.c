/*
 * Host test program for fc_link's pure logic. Built by tools/run_host_tests.py.
 *   fc_link_host            run every suite
 *   fc_link_host <suite>    run one suite ("codec", "names", "auth", "json", "req")
 */
#include "fc_test.h"

extern const FcTestSuite fc_link_suite_codec;
extern const FcTestSuite fc_link_suite_names;
extern const FcTestSuite fc_link_suite_auth;
extern const FcTestSuite fc_link_suite_json;
extern const FcTestSuite fc_link_suite_req;

int main(int argc, char** argv) {
    static const FcTestSuite* const suites[] = {
        &fc_link_suite_codec, &fc_link_suite_names, &fc_link_suite_auth,
        &fc_link_suite_json,  &fc_link_suite_req,
    };
    const FcTestResult res = fc_test_run(suites, (int)(sizeof(suites) / sizeof(suites[0])),
                                           argc > 1 ? argv[1] : NULL);
    return (res.failed == 0 && res.run > 0) ? 0 : 1;
}
