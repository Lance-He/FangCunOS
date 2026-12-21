/*
 * Host tests for logic/fc_hal_refresh.c (M1 spec §5.6).
 */
#include "fc_hal_refresh.h"
#include "fc_test.h"

FC_TEST(promote_on_14th_soft) {
    FcHalRefreshCounter c;
    fc_hal_refresh_reset(&c);
    for (int i = 1; i <= 13; i++) {
        FC_EXPECT(!fc_hal_refresh_note(&c, FcHalUpdateSoft));
        FC_EXPECT_EQ_INT(c.soft_count, i);
    }
    FC_EXPECT(fc_hal_refresh_note(&c, FcHalUpdateSoft));
    FC_EXPECT_EQ_INT(c.soft_count, 0);
    // The cycle starts over: the next promotion is again the 14th.
    for (int i = 1; i <= 13; i++) FC_EXPECT(!fc_hal_refresh_note(&c, FcHalUpdateSoft));
    FC_EXPECT(fc_hal_refresh_note(&c, FcHalUpdateSoft));
}

FC_TEST(promote_count_over_long_run) {
    FcHalRefreshCounter c;
    fc_hal_refresh_reset(&c);
    int promoted = 0;
    for (int i = 0; i < 14 * 10; i++) {
        if (fc_hal_refresh_note(&c, FcHalUpdateSoft)) promoted++;
    }
    FC_EXPECT_EQ_INT(promoted, 10);
}

FC_TEST(gc16_resets_count) {
    FcHalRefreshCounter c;
    fc_hal_refresh_reset(&c);
    for (int i = 0; i < 10; i++) (void)fc_hal_refresh_note(&c, FcHalUpdateSoft);
    FC_EXPECT_EQ_INT(c.soft_count, 10);
    FC_EXPECT(!fc_hal_refresh_note(&c, FcHalUpdateGc16));
    FC_EXPECT_EQ_INT(c.soft_count, 0);
    for (int i = 0; i < 13; i++) FC_EXPECT(!fc_hal_refresh_note(&c, FcHalUpdateSoft));
    FC_EXPECT(fc_hal_refresh_note(&c, FcHalUpdateSoft));
}

FC_TEST(follow_du_does_not_count) {
    FcHalRefreshCounter c;
    fc_hal_refresh_reset(&c);
    for (int i = 0; i < 13; i++) (void)fc_hal_refresh_note(&c, FcHalUpdateSoft);
    for (int i = 0; i < 100; i++) FC_EXPECT(!fc_hal_refresh_note(&c, FcHalUpdateFollow));
    FC_EXPECT_EQ_INT(c.soft_count, 13);
    FC_EXPECT(fc_hal_refresh_note(&c, FcHalUpdateSoft));
}

FC_TEST(runtime_interval_and_off) {
    FcHalRefreshCounter c;
    fc_hal_refresh_reset(&c);
    for (int i = 0; i < 6; i++) FC_EXPECT(!fc_hal_refresh_note_every(&c, FcHalUpdateSoft, 7));
    FC_EXPECT(fc_hal_refresh_note_every(&c, FcHalUpdateSoft, 7));
    FC_EXPECT_EQ_INT(c.soft_count, 0);
    for (int i = 0; i < 1000; i++) FC_EXPECT(!fc_hal_refresh_note_every(&c, FcHalUpdateSoft, 0));
    // While off nothing is counted; turning it back on starts from zero.
    FC_EXPECT_EQ_INT(c.soft_count, 0);
    for (int i = 0; i < 29; i++) FC_EXPECT(!fc_hal_refresh_note_every(&c, FcHalUpdateSoft, 30));
    FC_EXPECT(fc_hal_refresh_note_every(&c, FcHalUpdateSoft, 30));
    FC_EXPECT(!fc_hal_refresh_note_every(&c, FcHalUpdateGc16, 30));
    FC_EXPECT_EQ_INT(c.soft_count, 0);
}

FC_TEST(reset_and_null_are_safe) {
    FcHalRefreshCounter c = { 9 };
    fc_hal_refresh_reset(&c);
    FC_EXPECT_EQ_INT(c.soft_count, 0);
    fc_hal_refresh_reset(NULL);
    FC_EXPECT(!fc_hal_refresh_note(NULL, FcHalUpdateSoft));
}

FC_TEST(rails_disarmed_never_expires) {
    FcHalRailsTimer t;
    fc_hal_rails_disarm(&t);
    FC_EXPECT(!fc_hal_rails_expired(&t, 0));
    FC_EXPECT(!fc_hal_rails_expired(&t, 1000000));
    FC_EXPECT_EQ_INT(fc_hal_rails_wait_ms(&t, 0), -1);
    FC_EXPECT(!fc_hal_rails_expired(NULL, 5));
    FC_EXPECT_EQ_INT(fc_hal_rails_wait_ms(NULL, 5), -1);
}

FC_TEST(rails_expire_after_timeout) {
    FcHalRailsTimer t;
    fc_hal_rails_disarm(&t);
    fc_hal_rails_keepalive(&t, 1000);
    FC_EXPECT(!fc_hal_rails_expired(&t, 1000));
    FC_EXPECT(!fc_hal_rails_expired(&t, 1000 + FC_HAL_RAILS_IDLE_TIMEOUT_MS - 1));
    FC_EXPECT(fc_hal_rails_expired(&t, 1000 + FC_HAL_RAILS_IDLE_TIMEOUT_MS));
    FC_EXPECT(fc_hal_rails_expired(&t, 1000 + FC_HAL_RAILS_IDLE_TIMEOUT_MS + 50000));
    const int64_t full = FC_HAL_RAILS_IDLE_TIMEOUT_MS;
    int64_t w = fc_hal_rails_wait_ms(&t, 1000);
    FC_EXPECT_EQ_INT(w, full);
    w = fc_hal_rails_wait_ms(&t, 3000);
    FC_EXPECT_EQ_INT(w, full - 2000);
    w = fc_hal_rails_wait_ms(&t, 1000 + full + 5);
    FC_EXPECT_EQ_INT(w, 0);
}

FC_TEST(rails_keepalive_extends) {
    FcHalRailsTimer t;
    fc_hal_rails_disarm(&t);
    fc_hal_rails_keepalive(&t, 0);
    fc_hal_rails_keepalive(&t, 7000);  // a present 1 s before the deadline
    FC_EXPECT(!fc_hal_rails_expired(&t, 8000));
    FC_EXPECT(!fc_hal_rails_expired(&t, 14999));
    FC_EXPECT(fc_hal_rails_expired(&t, 15000));
    FC_EXPECT_EQ_INT(fc_hal_rails_wait_ms(&t, 8000), 7000);
}

FC_TEST(rails_disarm_after_power_down) {
    FcHalRailsTimer t;
    fc_hal_rails_disarm(&t);
    fc_hal_rails_keepalive(&t, 0);
    FC_EXPECT(fc_hal_rails_expired(&t, FC_HAL_RAILS_IDLE_TIMEOUT_MS));
    fc_hal_rails_disarm(&t);
    FC_EXPECT(!fc_hal_rails_expired(&t, FC_HAL_RAILS_IDLE_TIMEOUT_MS * 4));
    FC_EXPECT_EQ_INT(fc_hal_rails_wait_ms(&t, 0), -1);
}

FC_TEST(rails_large_uptime) {
    // 64-bit milliseconds: no wrap at 2^32 ms (about 49 days).
    FcHalRailsTimer t;
    fc_hal_rails_disarm(&t);
    const int64_t now = (int64_t)0xFFFFFFFFLL - 100;
    fc_hal_rails_keepalive(&t, now);
    FC_EXPECT(!fc_hal_rails_expired(&t, now + 200));
    FC_EXPECT(fc_hal_rails_expired(&t, now + FC_HAL_RAILS_IDLE_TIMEOUT_MS));
}

static const FcTestCase k_cases[] = {
    FC_CASE(promote_on_14th_soft),
    FC_CASE(promote_count_over_long_run),
    FC_CASE(gc16_resets_count),
    FC_CASE(follow_du_does_not_count),
    FC_CASE(runtime_interval_and_off),
    FC_CASE(reset_and_null_are_safe),
    FC_CASE(rails_disarmed_never_expires),
    FC_CASE(rails_expire_after_timeout),
    FC_CASE(rails_keepalive_extends),
    FC_CASE(rails_disarm_after_power_down),
    FC_CASE(rails_large_uptime),
};

const FcTestSuite fc_hal_suite_refresh = FC_SUITE("refresh", k_cases);
