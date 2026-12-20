/*
 * Host test program for pos_link's pure logic. Built by tools/run_host_tests.py.
 *   pos_link_host            run every suite
 *   pos_link_host <suite>    run one suite ("codec", "names", "auth", "json", "req")
 */
#include "pos_test.h"

extern const PosTestSuite pos_link_suite_codec;
extern const PosTestSuite pos_link_suite_names;
extern const PosTestSuite pos_link_suite_auth;
extern const PosTestSuite pos_link_suite_json;
extern const PosTestSuite pos_link_suite_req;

int main(int argc, char** argv) {
    static const PosTestSuite* const suites[] = {
        &pos_link_suite_codec, &pos_link_suite_names, &pos_link_suite_auth,
        &pos_link_suite_json,  &pos_link_suite_req,
    };
    const PosTestResult res = pos_test_run(suites, (int)(sizeof(suites) / sizeof(suites[0])),
                                           argc > 1 ? argv[1] : NULL);
    return (res.failed == 0 && res.run > 0) ? 0 : 1;
}
