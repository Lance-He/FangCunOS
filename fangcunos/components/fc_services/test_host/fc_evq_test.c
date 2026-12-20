/*
 * Host tests for logic/fc_evq.c (M2 spec §6.2: 32 entries, moves dropped first).
 */
#include "fc_evq.h"
#include "fc_test.h"

static FcEvent ev(uint8_t type, int16_t x) {
    FcEvent e = { 0 };
    e.type = type;
    e.x = x;
    return e;
}

FC_TEST(evq_fifo_and_wrap) {
    FcEvq q;
    fc_evq_init(&q);
    FcEvent out;
    FC_EXPECT(!fc_evq_pop(&q, &out));
    for (int round = 0; round < 5; round++) {
        for (int i = 0; i < 20; i++) {
            FcEvent e = ev(FcEventKeyShort, (int16_t)(round * 100 + i));
            FC_REQUIRE(fc_evq_push(&q, &e));
        }
        for (int i = 0; i < 20; i++) {
            FC_REQUIRE(fc_evq_pop(&q, &out));
            FC_EXPECT_EQ_INT(out.x, round * 100 + i);
        }
    }
    FC_EXPECT_EQ_INT(fc_evq_count(&q), 0);
}

FC_TEST(evq_full_never_drops_back) {
    // M2.3 spec §2: Back is kept like a key. A full queue of moves gives way to it;
    // a full queue of keys refuses the new one instead of dropping an old one.
    FcEvq q;
    fc_evq_init(&q);
    for (int i = 0; i < FC_EVQ_CAPACITY; i++) {
        FcEvent m = ev(FcEventTouchMove, (int16_t)i);
        FC_REQUIRE(fc_evq_push(&q, &m));
    }
    FcEvent b = ev(FcEventBack, 7);
    FC_EXPECT(fc_evq_push(&q, &b));
    FcEvent out;
    int backs = 0;
    while (fc_evq_pop(&q, &out)) backs += out.type == FcEventBack;
    FC_EXPECT_EQ_INT(backs, 1);
    // Full of Backs and keys: nothing already queued is lost.
    fc_evq_init(&q);
    for (int i = 0; i < FC_EVQ_CAPACITY; i++) {
        FcEvent e = ev(i % 2 ? FcEventBack : FcEventKeyShort, (int16_t)i);
        FC_REQUIRE(fc_evq_push(&q, &e));
    }
    FcEvent m = ev(FcEventTouchMove, 99);
    FC_EXPECT(!fc_evq_push(&q, &m));
    backs = 0;
    while (fc_evq_pop(&q, &out)) backs += out.type == FcEventBack;
    FC_EXPECT_EQ_INT(backs, FC_EVQ_CAPACITY / 2);
}

FC_TEST(evq_full_drops_oldest_move) {
    FcEvq q;
    fc_evq_init(&q);
    FcEvent d = ev(FcEventTouchDown, 0);
    FC_REQUIRE(fc_evq_push(&q, &d));
    for (int i = 1; i < FC_EVQ_CAPACITY; i++) {
        FcEvent m = ev(FcEventTouchMove, (int16_t)i);
        FC_REQUIRE(fc_evq_push(&q, &m));
    }
    FC_EXPECT_EQ_INT(fc_evq_count(&q), FC_EVQ_CAPACITY);
    FcEvent up = ev(FcEventTouchUp, 99);
    FC_EXPECT(fc_evq_push(&q, &up));
    FC_EXPECT_EQ_INT(fc_evq_count(&q), FC_EVQ_CAPACITY);
    FC_EXPECT_EQ_INT((int)q.dropped_moves, 1);
    FcEvent out;
    FC_REQUIRE(fc_evq_pop(&q, &out));
    FC_EXPECT_EQ_INT(out.type, FcEventTouchDown);
    FC_REQUIRE(fc_evq_pop(&q, &out));
    FC_EXPECT_EQ_INT(out.x, 2);  // move 1 was the one dropped
    int last = -1;
    while (fc_evq_pop(&q, &out)) last = out.type;
    FC_EXPECT_EQ_INT(last, FcEventTouchUp);
}

FC_TEST(evq_full_of_keys_refuses_and_drops_moves) {
    FcEvq q;
    fc_evq_init(&q);
    for (int i = 0; i < FC_EVQ_CAPACITY; i++) {
        FcEvent k = ev(FcEventKeyShort, (int16_t)i);
        FC_REQUIRE(fc_evq_push(&q, &k));
    }
    FcEvent m = ev(FcEventTouchMove, 0);
    FC_EXPECT(!fc_evq_push(&q, &m));
    FC_EXPECT_EQ_INT((int)q.dropped_moves, 1);
    FcEvent k = ev(FcEventKeyLong, 0);
    FC_EXPECT(!fc_evq_push(&q, &k));
    FC_EXPECT_EQ_INT((int)q.refused, 1);
    FcEvent out;
    FC_REQUIRE(fc_evq_pop(&q, &out));
    FC_EXPECT_EQ_INT(out.x, 0);  // nothing queued was lost
    FC_EXPECT_EQ_INT(fc_evq_count(&q), FC_EVQ_CAPACITY - 1);
}

FC_TEST(evq_null_arguments) {
    FcEvq q;
    fc_evq_init(&q);
    fc_evq_init(NULL);
    FC_EXPECT(!fc_evq_push(NULL, NULL));
    FC_EXPECT(!fc_evq_push(&q, NULL));
    FC_EXPECT(!fc_evq_pop(NULL, NULL));
    FC_EXPECT_EQ_INT(fc_evq_count(NULL), 0);
}

static const FcTestCase k_cases[] = {
    FC_CASE(evq_fifo_and_wrap),
    FC_CASE(evq_full_drops_oldest_move),
    FC_CASE(evq_full_never_drops_back),
    FC_CASE(evq_full_of_keys_refuses_and_drops_moves),
    FC_CASE(evq_null_arguments),
};

const FcTestSuite fc_svc_suite_evq = FC_SUITE("evq", k_cases);
