/*
 * Host tests for logic/pos_hal_refresh.c (M1 spec §5.6).
 */
#include "pos_hal_refresh.h"
#include "pos_test.h"

POS_TEST(promote_on_14th_soft) {
    PosHalRefreshCounter c;
    pos_hal_refresh_reset(&c);
    for (int i = 1; i <= 13; i++) {
        POS_EXPECT(!pos_hal_refresh_note(&c, PosHalUpdateSoft));
        POS_EXPECT_EQ_INT(c.soft_count, i);
    }
    POS_EXPECT(pos_hal_refresh_note(&c, PosHalUpdateSoft));
    POS_EXPECT_EQ_INT(c.soft_count, 0);
    // The cycle starts over: the next promotion is again the 14th.
    for (int i = 1; i <= 13; i++) POS_EXPECT(!pos_hal_refresh_note(&c, PosHalUpdateSoft));
    POS_EXPECT(pos_hal_refresh_note(&c, PosHalUpdateSoft));
}

POS_TEST(promote_count_over_long_run) {
    PosHalRefreshCounter c;
    pos_hal_refresh_reset(&c);
    int promoted = 0;
    for (int i = 0; i < 14 * 10; i++) {
        if (pos_hal_refresh_note(&c, PosHalUpdateSoft)) promoted++;
    }
    POS_EXPECT_EQ_INT(promoted, 10);
}

POS_TEST(gc16_resets_count) {
    PosHalRefreshCounter c;
    pos_hal_refresh_reset(&c);
    for (int i = 0; i < 10; i++) (void)pos_hal_refresh_note(&c, PosHalUpdateSoft);
    POS_EXPECT_EQ_INT(c.soft_count, 10);
    POS_EXPECT(!pos_hal_refresh_note(&c, PosHalUpdateGc16));
    POS_EXPECT_EQ_INT(c.soft_count, 0);
    for (int i = 0; i < 13; i++) POS_EXPECT(!pos_hal_refresh_note(&c, PosHalUpdateSoft));
    POS_EXPECT(pos_hal_refresh_note(&c, PosHalUpdateSoft));
}

POS_TEST(follow_du_does_not_count) {
    PosHalRefreshCounter c;
    pos_hal_refresh_reset(&c);
    for (int i = 0; i < 13; i++) (void)pos_hal_refresh_note(&c, PosHalUpdateSoft);
    for (int i = 0; i < 100; i++) POS_EXPECT(!pos_hal_refresh_note(&c, PosHalUpdateFollow));
    POS_EXPECT_EQ_INT(c.soft_count, 13);
    POS_EXPECT(pos_hal_refresh_note(&c, PosHalUpdateSoft));
}

POS_TEST(reset_and_null_are_safe) {
    PosHalRefreshCounter c = { 9 };
    pos_hal_refresh_reset(&c);
    POS_EXPECT_EQ_INT(c.soft_count, 0);
    pos_hal_refresh_reset(NULL);
    POS_EXPECT(!pos_hal_refresh_note(NULL, PosHalUpdateSoft));
}

POS_TEST(rails_disarmed_never_expires) {
    PosHalRailsTimer t;
    pos_hal_rails_disarm(&t);
    POS_EXPECT(!pos_hal_rails_expired(&t, 0));
    POS_EXPECT(!pos_hal_rails_expired(&t, 1000000));
    POS_EXPECT_EQ_INT(pos_hal_rails_wait_ms(&t, 0), -1);
    POS_EXPECT(!pos_hal_rails_expired(NULL, 5));
    POS_EXPECT_EQ_INT(pos_hal_rails_wait_ms(NULL, 5), -1);
}

POS_TEST(rails_expire_after_timeout) {
    PosHalRailsTimer t;
    pos_hal_rails_disarm(&t);
    pos_hal_rails_keepalive(&t, 1000);
    POS_EXPECT(!pos_hal_rails_expired(&t, 1000));
    POS_EXPECT(!pos_hal_rails_expired(&t, 1000 + POS_HAL_RAILS_IDLE_TIMEOUT_MS - 1));
    POS_EXPECT(pos_hal_rails_expired(&t, 1000 + POS_HAL_RAILS_IDLE_TIMEOUT_MS));
    POS_EXPECT(pos_hal_rails_expired(&t, 1000 + POS_HAL_RAILS_IDLE_TIMEOUT_MS + 50000));
    const int64_t full = POS_HAL_RAILS_IDLE_TIMEOUT_MS;
    int64_t w = pos_hal_rails_wait_ms(&t, 1000);
    POS_EXPECT_EQ_INT(w, full);
    w = pos_hal_rails_wait_ms(&t, 3000);
    POS_EXPECT_EQ_INT(w, full - 2000);
    w = pos_hal_rails_wait_ms(&t, 1000 + full + 5);
    POS_EXPECT_EQ_INT(w, 0);
}

POS_TEST(rails_keepalive_extends) {
    PosHalRailsTimer t;
    pos_hal_rails_disarm(&t);
    pos_hal_rails_keepalive(&t, 0);
    pos_hal_rails_keepalive(&t, 7000);  // a present 1 s before the deadline
    POS_EXPECT(!pos_hal_rails_expired(&t, 8000));
    POS_EXPECT(!pos_hal_rails_expired(&t, 14999));
    POS_EXPECT(pos_hal_rails_expired(&t, 15000));
    POS_EXPECT_EQ_INT(pos_hal_rails_wait_ms(&t, 8000), 7000);
}

POS_TEST(rails_disarm_after_power_down) {
    PosHalRailsTimer t;
    pos_hal_rails_disarm(&t);
    pos_hal_rails_keepalive(&t, 0);
    POS_EXPECT(pos_hal_rails_expired(&t, POS_HAL_RAILS_IDLE_TIMEOUT_MS));
    pos_hal_rails_disarm(&t);
    POS_EXPECT(!pos_hal_rails_expired(&t, POS_HAL_RAILS_IDLE_TIMEOUT_MS * 4));
    POS_EXPECT_EQ_INT(pos_hal_rails_wait_ms(&t, 0), -1);
}

POS_TEST(rails_large_uptime) {
    // 64-bit milliseconds: no wrap at 2^32 ms (about 49 days).
    PosHalRailsTimer t;
    pos_hal_rails_disarm(&t);
    const int64_t now = (int64_t)0xFFFFFFFFLL - 100;
    pos_hal_rails_keepalive(&t, now);
    POS_EXPECT(!pos_hal_rails_expired(&t, now + 200));
    POS_EXPECT(pos_hal_rails_expired(&t, now + POS_HAL_RAILS_IDLE_TIMEOUT_MS));
}

static const PosTestCase k_cases[] = {
    POS_CASE(promote_on_14th_soft),
    POS_CASE(promote_count_over_long_run),
    POS_CASE(gc16_resets_count),
    POS_CASE(follow_du_does_not_count),
    POS_CASE(reset_and_null_are_safe),
    POS_CASE(rails_disarmed_never_expires),
    POS_CASE(rails_expire_after_timeout),
    POS_CASE(rails_keepalive_extends),
    POS_CASE(rails_disarm_after_power_down),
    POS_CASE(rails_large_uptime),
};

const PosTestSuite pos_hal_suite_refresh = POS_SUITE("refresh", k_cases);
