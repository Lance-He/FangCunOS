#include <stdio.h>

#include "pos_core.h"
#include "pos_core_suites.h"
#include "test_util.h"

// Names are prefixed so they cannot collide with records a firmware registers
// before running the self-test.

typedef struct {
    const char* name;
    void* got;
} OpenCtx;

static int32_t opener(void* p) {
    OpenCtx* c = p;
    c->got = pos_record_open(c->name, TEST_SLOW_MS);
    return c->got != NULL ? 0 : -1;
}

POS_TEST(open_waits_for_create) {
    static int service = 1;
    OpenCtx c = { "t.rec.late", NULL };
    PosThread* t = test_thread_start("rec_open", opener, &c);
    POS_REQUIRE(t != NULL);
    pos_delay_ms(50);
    POS_EXPECT_EQ_INT(pos_thread_join(t, 0, NULL), PosErrTimeout);  // still waiting
    POS_EXPECT_EQ_INT(pos_record_create("t.rec.late", &service), PosOk);
    POS_EXPECT_EQ_INT(test_thread_finish(t), 0);
    POS_EXPECT(c.got == &service);
    POS_EXPECT_EQ_INT(pos_record_close("t.rec.late"), PosOk);
    POS_EXPECT_EQ_INT(pos_record_destroy("t.rec.late"), PosOk);
}

POS_TEST(duplicate_name) {
    static int a = 1, b = 2;
    POS_EXPECT_EQ_INT(pos_record_create("t.rec.dup", &a), PosOk);
    POS_EXPECT_EQ_INT(pos_record_create("t.rec.dup", &b), PosErrExists);
    POS_EXPECT(pos_record_open("t.rec.dup", 0) == &a);
    POS_EXPECT_EQ_INT(pos_record_close("t.rec.dup"), PosOk);
    POS_EXPECT_EQ_INT(pos_record_destroy("t.rec.dup"), PosOk);
}

POS_TEST(destroy_while_held) {
    static int a = 1;
    POS_EXPECT_EQ_INT(pos_record_create("t.rec.held", &a), PosOk);
    POS_EXPECT(pos_record_open("t.rec.held", 0) == &a);
    POS_EXPECT(pos_record_open("t.rec.held", 0) == &a);
    POS_EXPECT_EQ_INT(pos_record_destroy("t.rec.held"), PosErrInvalidState);
    POS_EXPECT_EQ_INT(pos_record_close("t.rec.held"), PosOk);
    POS_EXPECT_EQ_INT(pos_record_destroy("t.rec.held"), PosErrInvalidState);
    POS_EXPECT_EQ_INT(pos_record_close("t.rec.held"), PosOk);
    POS_EXPECT_EQ_INT(pos_record_close("t.rec.held"), PosErrInvalidState);  // nothing held
    POS_EXPECT_EQ_INT(pos_record_destroy("t.rec.held"), PosOk);
    POS_EXPECT_EQ_INT(pos_record_destroy("t.rec.held"), PosErrNotFound);
    POS_EXPECT_EQ_INT(pos_record_close("t.rec.held"), PosErrNotFound);
}

POS_TEST(open_times_out) {
    POS_EXPECT(pos_record_open("t.rec.none", 0) == NULL);
    const uint32_t start = pos_tick_ms();
    POS_EXPECT(pos_record_open("t.rec.none", 60) == NULL);
    const uint32_t took = test_since(start);
    POS_EXPECT(took >= 55);
    POS_EXPECT(took < TEST_SLOW_MS);
}

POS_TEST(name_rules) {
    static int a = 1;
    POS_EXPECT_EQ_INT(pos_record_create(NULL, &a), PosErrInvalidArg);
    POS_EXPECT_EQ_INT(pos_record_create("", &a), PosErrInvalidArg);
    POS_EXPECT_EQ_INT(pos_record_create("t.rec.null", NULL), PosErrInvalidArg);
    POS_EXPECT_EQ_INT(pos_record_create("t.rec.0123456789abcdefgh", &a), PosErrInvalidArg);  // 24
    POS_EXPECT_EQ_INT(pos_record_create("t.rec.0123456789abcdefg", &a), PosOk);              // 23
    POS_EXPECT(pos_record_open("t.rec.0123456789abcdefgh", 0) == NULL);
    POS_EXPECT(pos_record_open(NULL, 0) == NULL);
    POS_EXPECT_EQ_INT(pos_record_close(NULL), PosErrInvalidArg);
    POS_EXPECT_EQ_INT(pos_record_destroy(""), PosErrInvalidArg);
    POS_EXPECT_EQ_INT(pos_record_destroy("t.rec.0123456789abcdefg"), PosOk);
}

POS_TEST(table_full) {
    static int a = 1;
    char name[24];
    int created = 0;
    PosStatus last = PosOk;
    for (int i = 0; i < 20; i++) {
        snprintf(name, sizeof(name), "t.rec.fill%d", i);
        last = pos_record_create(name, &a);
        if (last != PosOk) break;
        created++;
    }
    POS_EXPECT_EQ_INT(last, PosErrNoMem);
    POS_EXPECT(created >= 1 && created <= 16);
    for (int i = 0; i < created; i++) {
        snprintf(name, sizeof(name), "t.rec.fill%d", i);
        POS_EXPECT_EQ_INT(pos_record_destroy(name), PosOk);
    }
    // A slot is free again.
    POS_EXPECT_EQ_INT(pos_record_create("t.rec.after", &a), PosOk);
    POS_EXPECT_EQ_INT(pos_record_destroy("t.rec.after"), PosOk);
}

static const PosTestCase k_cases[] = {
    POS_CASE(open_waits_for_create),
    POS_CASE(duplicate_name),
    POS_CASE(destroy_while_held),
    POS_CASE(open_times_out),
    POS_CASE(name_rules),
    POS_CASE(table_full),
};
const PosTestSuite pos_core_suite_record = POS_SUITE("record", k_cases);
