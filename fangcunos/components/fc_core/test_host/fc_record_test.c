#include <stdio.h>

#include "fc_core.h"
#include "fc_core_suites.h"
#include "test_util.h"

// Names are prefixed so they cannot collide with records a firmware registers
// before running the self-test.

typedef struct {
    const char* name;
    void* got;
} OpenCtx;

static int32_t opener(void* p) {
    OpenCtx* c = p;
    c->got = fc_record_open(c->name, TEST_SLOW_MS);
    return c->got != NULL ? 0 : -1;
}

FC_TEST(open_waits_for_create) {
    static int service = 1;
    OpenCtx c = { "t.rec.late", NULL };
    FcThread* t = test_thread_start("rec_open", opener, &c);
    FC_REQUIRE(t != NULL);
    fc_delay_ms(50);
    FC_EXPECT_EQ_INT(fc_thread_join(t, 0, NULL), FcErrTimeout);  // still waiting
    FC_EXPECT_EQ_INT(fc_record_create("t.rec.late", &service), FcOk);
    FC_EXPECT_EQ_INT(test_thread_finish(t), 0);
    FC_EXPECT(c.got == &service);
    FC_EXPECT_EQ_INT(fc_record_close("t.rec.late"), FcOk);
    FC_EXPECT_EQ_INT(fc_record_destroy("t.rec.late"), FcOk);
}

FC_TEST(duplicate_name) {
    static int a = 1, b = 2;
    FC_EXPECT_EQ_INT(fc_record_create("t.rec.dup", &a), FcOk);
    FC_EXPECT_EQ_INT(fc_record_create("t.rec.dup", &b), FcErrExists);
    FC_EXPECT(fc_record_open("t.rec.dup", 0) == &a);
    FC_EXPECT_EQ_INT(fc_record_close("t.rec.dup"), FcOk);
    FC_EXPECT_EQ_INT(fc_record_destroy("t.rec.dup"), FcOk);
}

FC_TEST(destroy_while_held) {
    static int a = 1;
    FC_EXPECT_EQ_INT(fc_record_create("t.rec.held", &a), FcOk);
    FC_EXPECT(fc_record_open("t.rec.held", 0) == &a);
    FC_EXPECT(fc_record_open("t.rec.held", 0) == &a);
    FC_EXPECT_EQ_INT(fc_record_destroy("t.rec.held"), FcErrInvalidState);
    FC_EXPECT_EQ_INT(fc_record_close("t.rec.held"), FcOk);
    FC_EXPECT_EQ_INT(fc_record_destroy("t.rec.held"), FcErrInvalidState);
    FC_EXPECT_EQ_INT(fc_record_close("t.rec.held"), FcOk);
    FC_EXPECT_EQ_INT(fc_record_close("t.rec.held"), FcErrInvalidState);  // nothing held
    FC_EXPECT_EQ_INT(fc_record_destroy("t.rec.held"), FcOk);
    FC_EXPECT_EQ_INT(fc_record_destroy("t.rec.held"), FcErrNotFound);
    FC_EXPECT_EQ_INT(fc_record_close("t.rec.held"), FcErrNotFound);
}

FC_TEST(open_times_out) {
    FC_EXPECT(fc_record_open("t.rec.none", 0) == NULL);
    const uint32_t start = fc_tick_ms();
    FC_EXPECT(fc_record_open("t.rec.none", 60) == NULL);
    const uint32_t took = test_since(start);
    FC_EXPECT(took >= 55);
    FC_EXPECT(took < TEST_SLOW_MS);
}

FC_TEST(name_rules) {
    static int a = 1;
    FC_EXPECT_EQ_INT(fc_record_create(NULL, &a), FcErrInvalidArg);
    FC_EXPECT_EQ_INT(fc_record_create("", &a), FcErrInvalidArg);
    FC_EXPECT_EQ_INT(fc_record_create("t.rec.null", NULL), FcErrInvalidArg);
    FC_EXPECT_EQ_INT(fc_record_create("t.rec.0123456789abcdefgh", &a), FcErrInvalidArg);  // 24
    FC_EXPECT_EQ_INT(fc_record_create("t.rec.0123456789abcdefg", &a), FcOk);              // 23
    FC_EXPECT(fc_record_open("t.rec.0123456789abcdefgh", 0) == NULL);
    FC_EXPECT(fc_record_open(NULL, 0) == NULL);
    FC_EXPECT_EQ_INT(fc_record_close(NULL), FcErrInvalidArg);
    FC_EXPECT_EQ_INT(fc_record_destroy(""), FcErrInvalidArg);
    FC_EXPECT_EQ_INT(fc_record_destroy("t.rec.0123456789abcdefg"), FcOk);
}

FC_TEST(table_full) {
    static int a = 1;
    char name[24];
    int created = 0;
    FcStatus last = FcOk;
    for (int i = 0; i < 20; i++) {
        snprintf(name, sizeof(name), "t.rec.fill%d", i);
        last = fc_record_create(name, &a);
        if (last != FcOk) break;
        created++;
    }
    FC_EXPECT_EQ_INT(last, FcErrNoMem);
    FC_EXPECT(created >= 1 && created <= 16);
    for (int i = 0; i < created; i++) {
        snprintf(name, sizeof(name), "t.rec.fill%d", i);
        FC_EXPECT_EQ_INT(fc_record_destroy(name), FcOk);
    }
    // A slot is free again.
    FC_EXPECT_EQ_INT(fc_record_create("t.rec.after", &a), FcOk);
    FC_EXPECT_EQ_INT(fc_record_destroy("t.rec.after"), FcOk);
}

static const FcTestCase k_cases[] = {
    FC_CASE(open_waits_for_create),
    FC_CASE(duplicate_name),
    FC_CASE(destroy_while_held),
    FC_CASE(open_times_out),
    FC_CASE(name_rules),
    FC_CASE(table_full),
};
const FcTestSuite fc_core_suite_record = FC_SUITE("record", k_cases);
