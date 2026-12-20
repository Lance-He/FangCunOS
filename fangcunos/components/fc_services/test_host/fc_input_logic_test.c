/*
 * Host tests for logic/fc_input_logic.c (M2 spec §6.2).
 */
#include "fc_input_logic.h"
#include "fc_test.h"

#define SCREEN FC_INPUT_KEY_NONE
#define KY 1500  // a y inside the key strip

FC_TEST(screen_down_move_up) {
    FcInputLogic s;
    fc_input_logic_init(&s);
    FcInputOut o[2];
    FC_EXPECT_EQ_INT(fc_input_logic_step(&s, 1000, false, 0, 0, SCREEN, o), 0);
    FC_REQUIRE(fc_input_logic_step(&s, 1000, true, 100, 200, SCREEN, o) == 1);
    FC_EXPECT_EQ_INT(o[0].kind, FcInputOutTouchDown);
    FC_EXPECT_EQ_INT(o[0].x, 100);
    FC_EXPECT_EQ_INT(o[0].y, 200);
    FC_EXPECT(fc_input_logic_active(&s));
    // 3 px: below the threshold.
    FC_EXPECT_EQ_INT(fc_input_logic_step(&s, 1100, true, 103, 200, SCREEN, o), 0);
    // 4 px from the last reported point: a move.
    FC_REQUIRE(fc_input_logic_step(&s, 1110, true, 104, 200, SCREEN, o) == 1);
    FC_EXPECT_EQ_INT(o[0].kind, FcInputOutTouchMove);
    FC_EXPECT_EQ_INT(o[0].x, 104);
    // Far enough but too soon (< 33 ms): no move.
    FC_EXPECT_EQ_INT(fc_input_logic_step(&s, 1130, true, 150, 250, SCREEN, o), 0);
    FC_REQUIRE(fc_input_logic_step(&s, 1143, true, 151, 251, SCREEN, o) == 1);
    FC_EXPECT_EQ_INT(o[0].x, 151);
    // Up at the last sampled position, even if it was not reported.
    FC_EXPECT_EQ_INT(fc_input_logic_step(&s, 1150, true, 152, 251, SCREEN, o), 0);
    FC_REQUIRE(fc_input_logic_step(&s, 1160, false, 0, 0, SCREEN, o) == 1);
    FC_EXPECT_EQ_INT(o[0].kind, FcInputOutTouchUp);
    FC_EXPECT_EQ_INT(o[0].x, 152);
    FC_EXPECT_EQ_INT(o[0].y, 251);
    FC_EXPECT(!fc_input_logic_active(&s));
}

FC_TEST(move_rate_at_most_30_per_second) {
    FcInputLogic s;
    fc_input_logic_init(&s);
    FcInputOut o[2];
    fc_input_logic_step(&s, 0, true, 0, 0, SCREEN, o);
    int moves = 0;
    for (uint32_t t = 5; t <= 1000; t += 5) {
        moves += fc_input_logic_step(&s, t, true, (int)(t / 5) * 10 % 600, 300, SCREEN, o);
    }
    FC_EXPECT(moves >= 25 && moves <= 30);
}

FC_TEST(key_short_and_long) {
    FcInputLogic s;
    fc_input_logic_init(&s);
    FcInputOut o[2];
    FC_EXPECT_EQ_INT(fc_input_logic_step(&s, 0, true, 80, KY, 0, o), 0);
    FC_EXPECT_EQ_INT(fc_input_logic_step(&s, 599, true, 80, KY, 0, o), 0);
    FC_REQUIRE(fc_input_logic_step(&s, 599, false, 0, 0, SCREEN, o) == 1);
    FC_EXPECT_EQ_INT(o[0].kind, FcInputOutKeyShort);
    FC_EXPECT_EQ_INT(o[0].key, 0);

    FC_EXPECT_EQ_INT(fc_input_logic_step(&s, 1000, true, 400, KY, 2, o), 0);
    FC_REQUIRE(fc_input_logic_step(&s, 1600, true, 400, KY, 2, o) == 1);
    FC_EXPECT_EQ_INT(o[0].kind, FcInputOutKeyLong);
    FC_EXPECT_EQ_INT(o[0].key, 2);
    // Sent once only, and no short on release.
    FC_EXPECT_EQ_INT(fc_input_logic_step(&s, 2500, true, 400, KY, 2, o), 0);
    FC_EXPECT_EQ_INT(fc_input_logic_step(&s, 2600, false, 0, 0, SCREEN, o), 0);
    FC_EXPECT(!fc_input_logic_active(&s));
}

FC_TEST(key_long_on_release_after_600_without_tick) {
    FcInputLogic s;
    fc_input_logic_init(&s);
    FcInputOut o[2];
    fc_input_logic_step(&s, 0, true, 240, KY, 1, o);
    FC_REQUIRE(fc_input_logic_step(&s, 700, false, 0, 0, SCREEN, o) == 1);
    FC_EXPECT_EQ_INT(o[0].kind, FcInputOutKeyLong);
    FC_EXPECT_EQ_INT(o[0].key, 1);
}

FC_TEST(key_slide_cancels) {
    FcInputLogic s;
    fc_input_logic_init(&s);
    FcInputOut o[2];
    // Onto another key.
    fc_input_logic_step(&s, 0, true, 80, KY, 0, o);
    FC_EXPECT_EQ_INT(fc_input_logic_step(&s, 100, true, 240, KY, 1, o), 0);
    FC_EXPECT_EQ_INT(fc_input_logic_step(&s, 200, true, 80, KY, 0, o), 0);  // back: still cancelled
    FC_EXPECT_EQ_INT(fc_input_logic_step(&s, 900, true, 80, KY, 0, o), 0);  // no long either
    FC_EXPECT_EQ_INT(fc_input_logic_step(&s, 950, false, 0, 0, SCREEN, o), 0);
    // Onto the screen.
    fc_input_logic_step(&s, 2000, true, 400, KY, 2, o);
    FC_EXPECT_EQ_INT(fc_input_logic_step(&s, 2100, true, 400, 1000, SCREEN, o), 0);
    FC_EXPECT_EQ_INT(fc_input_logic_step(&s, 2200, false, 0, 0, SCREEN, o), 0);
    FC_EXPECT(!fc_input_logic_active(&s));
}

FC_TEST(screen_touch_into_key_strip_stays_screen) {
    FcInputLogic s;
    fc_input_logic_init(&s);
    FcInputOut o[2];
    FC_REQUIRE(fc_input_logic_step(&s, 0, true, 300, 1200, SCREEN, o) == 1);
    FC_REQUIRE(fc_input_logic_step(&s, 100, true, 300, 1350, 1, o) == 1);
    FC_EXPECT_EQ_INT(o[0].kind, FcInputOutTouchMove);
    FC_EXPECT_EQ_INT(o[0].y, 1215);
    FC_REQUIRE(fc_input_logic_step(&s, 200, false, 0, 0, SCREEN, o) == 1);
    FC_EXPECT_EQ_INT(o[0].kind, FcInputOutTouchUp);
}

FC_TEST(clock_wrap) {
    FcInputLogic s;
    fc_input_logic_init(&s);
    FcInputOut o[2];
    fc_input_logic_step(&s, 0xFFFFFF00u, true, 80, KY, 0, o);
    FC_REQUIRE(fc_input_logic_step(&s, 0x00000200u, true, 80, KY, 0, o) == 1);  // 768 ms later
    FC_EXPECT_EQ_INT(o[0].kind, FcInputOutKeyLong);
}

static FcKeyRoute route(int kind, int key, bool app) {
    const FcInputOut o = { (uint8_t)kind, (int8_t)key, 0, 0 };
    return fc_input_route_key(&o, app);
}

FC_TEST(key_routing_m23) {
    for (int app = 0; app <= 1; app++) {
        // Left short: Back to whoever is in front.
        FcKeyRoute r = route(FcInputOutKeyShort, FC_INPUT_KEY_LEFT, app);
        FC_EXPECT(r.kind == FcKeyRouteFront && r.type == FcEventBack && r.key == FcKeyLeft);
        // Left long: a key event for the app's own use.
        r = route(FcInputOutKeyLong, FC_INPUT_KEY_LEFT, app);
        FC_EXPECT(r.kind == FcKeyRouteFront && r.type == FcEventKeyLong && r.key == FcKeyLeft);
        // Right: short and long are the app's.
        r = route(FcInputOutKeyShort, FC_INPUT_KEY_RIGHT, app);
        FC_EXPECT(r.kind == FcKeyRouteFront && r.type == FcEventKeyShort && r.key == FcKeyRight);
        r = route(FcInputOutKeyLong, FC_INPUT_KEY_RIGHT, app);
        FC_EXPECT(r.kind == FcKeyRouteFront && r.type == FcEventKeyLong && r.key == FcKeyRight);
        // Middle: short and long the same.
        const FcKeyRouteKind want = app ? FcKeyRouteAppExit : FcKeyRouteDesktopHome;
        FC_EXPECT(route(FcInputOutKeyShort, FC_INPUT_KEY_MIDDLE, app).kind == want);
        FC_EXPECT(route(FcInputOutKeyLong, FC_INPUT_KEY_MIDDLE, app).kind == want);
    }
    // Not keys.
    FC_EXPECT(route(FcInputOutTouchDown, FC_INPUT_KEY_LEFT, true).kind == FcKeyRouteNone);
    FC_EXPECT(route(FcInputOutKeyShort, FC_INPUT_KEY_NONE, true).kind == FcKeyRouteNone);
    FC_EXPECT(fc_input_route_key(NULL, false).kind == FcKeyRouteNone);
}

static const FcTestCase k_cases[] = {
    FC_CASE(key_routing_m23),
    FC_CASE(screen_down_move_up),
    FC_CASE(move_rate_at_most_30_per_second),
    FC_CASE(key_short_and_long),
    FC_CASE(key_long_on_release_after_600_without_tick),
    FC_CASE(key_slide_cancels),
    FC_CASE(screen_touch_into_key_strip_stays_screen),
    FC_CASE(clock_wrap),
};

const FcTestSuite fc_svc_suite_input = FC_SUITE("input", k_cases);
