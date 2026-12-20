/*
 * Host tests for logic/pos_evq.c (M2 spec §6.2: 32 entries, moves dropped first).
 */
#include "pos_evq.h"
#include "pos_test.h"

static PosEvent ev(uint8_t type, int16_t x) {
    PosEvent e = { 0 };
    e.type = type;
    e.x = x;
    return e;
}

POS_TEST(evq_fifo_and_wrap) {
    PosEvq q;
    pos_evq_init(&q);
    PosEvent out;
    POS_EXPECT(!pos_evq_pop(&q, &out));
    for (int round = 0; round < 5; round++) {
        for (int i = 0; i < 20; i++) {
            PosEvent e = ev(PosEventKeyShort, (int16_t)(round * 100 + i));
            POS_REQUIRE(pos_evq_push(&q, &e));
        }
        for (int i = 0; i < 20; i++) {
            POS_REQUIRE(pos_evq_pop(&q, &out));
            POS_EXPECT_EQ_INT(out.x, round * 100 + i);
        }
    }
    POS_EXPECT_EQ_INT(pos_evq_count(&q), 0);
}

POS_TEST(evq_full_never_drops_back) {
    // M2.3 spec §2: Back is kept like a key. A full queue of moves gives way to it;
    // a full queue of keys refuses the new one instead of dropping an old one.
    PosEvq q;
    pos_evq_init(&q);
    for (int i = 0; i < POS_EVQ_CAPACITY; i++) {
        PosEvent m = ev(PosEventTouchMove, (int16_t)i);
        POS_REQUIRE(pos_evq_push(&q, &m));
    }
    PosEvent b = ev(PosEventBack, 7);
    POS_EXPECT(pos_evq_push(&q, &b));
    PosEvent out;
    int backs = 0;
    while (pos_evq_pop(&q, &out)) backs += out.type == PosEventBack;
    POS_EXPECT_EQ_INT(backs, 1);
    // Full of Backs and keys: nothing already queued is lost.
    pos_evq_init(&q);
    for (int i = 0; i < POS_EVQ_CAPACITY; i++) {
        PosEvent e = ev(i % 2 ? PosEventBack : PosEventKeyShort, (int16_t)i);
        POS_REQUIRE(pos_evq_push(&q, &e));
    }
    PosEvent m = ev(PosEventTouchMove, 99);
    POS_EXPECT(!pos_evq_push(&q, &m));
    backs = 0;
    while (pos_evq_pop(&q, &out)) backs += out.type == PosEventBack;
    POS_EXPECT_EQ_INT(backs, POS_EVQ_CAPACITY / 2);
}

POS_TEST(evq_full_drops_oldest_move) {
    PosEvq q;
    pos_evq_init(&q);
    PosEvent d = ev(PosEventTouchDown, 0);
    POS_REQUIRE(pos_evq_push(&q, &d));
    for (int i = 1; i < POS_EVQ_CAPACITY; i++) {
        PosEvent m = ev(PosEventTouchMove, (int16_t)i);
        POS_REQUIRE(pos_evq_push(&q, &m));
    }
    POS_EXPECT_EQ_INT(pos_evq_count(&q), POS_EVQ_CAPACITY);
    PosEvent up = ev(PosEventTouchUp, 99);
    POS_EXPECT(pos_evq_push(&q, &up));
    POS_EXPECT_EQ_INT(pos_evq_count(&q), POS_EVQ_CAPACITY);
    POS_EXPECT_EQ_INT((int)q.dropped_moves, 1);
    PosEvent out;
    POS_REQUIRE(pos_evq_pop(&q, &out));
    POS_EXPECT_EQ_INT(out.type, PosEventTouchDown);
    POS_REQUIRE(pos_evq_pop(&q, &out));
    POS_EXPECT_EQ_INT(out.x, 2);  // move 1 was the one dropped
    int last = -1;
    while (pos_evq_pop(&q, &out)) last = out.type;
    POS_EXPECT_EQ_INT(last, PosEventTouchUp);
}

POS_TEST(evq_full_of_keys_refuses_and_drops_moves) {
    PosEvq q;
    pos_evq_init(&q);
    for (int i = 0; i < POS_EVQ_CAPACITY; i++) {
        PosEvent k = ev(PosEventKeyShort, (int16_t)i);
        POS_REQUIRE(pos_evq_push(&q, &k));
    }
    PosEvent m = ev(PosEventTouchMove, 0);
    POS_EXPECT(!pos_evq_push(&q, &m));
    POS_EXPECT_EQ_INT((int)q.dropped_moves, 1);
    PosEvent k = ev(PosEventKeyLong, 0);
    POS_EXPECT(!pos_evq_push(&q, &k));
    POS_EXPECT_EQ_INT((int)q.refused, 1);
    PosEvent out;
    POS_REQUIRE(pos_evq_pop(&q, &out));
    POS_EXPECT_EQ_INT(out.x, 0);  // nothing queued was lost
    POS_EXPECT_EQ_INT(pos_evq_count(&q), POS_EVQ_CAPACITY - 1);
}

POS_TEST(evq_null_arguments) {
    PosEvq q;
    pos_evq_init(&q);
    pos_evq_init(NULL);
    POS_EXPECT(!pos_evq_push(NULL, NULL));
    POS_EXPECT(!pos_evq_push(&q, NULL));
    POS_EXPECT(!pos_evq_pop(NULL, NULL));
    POS_EXPECT_EQ_INT(pos_evq_count(NULL), 0);
}

static const PosTestCase k_cases[] = {
    POS_CASE(evq_fifo_and_wrap),
    POS_CASE(evq_full_drops_oldest_move),
    POS_CASE(evq_full_never_drops_back),
    POS_CASE(evq_full_of_keys_refuses_and_drops_moves),
    POS_CASE(evq_null_arguments),
};

const PosTestSuite pos_svc_suite_evq = POS_SUITE("evq", k_cases);
