/*
 * Host tests for logic/pos_input_logic.c (M2 spec §6.2).
 */
#include "pos_input_logic.h"
#include "pos_test.h"

#define SCREEN POS_INPUT_KEY_NONE
#define KY 1500  // a y inside the key strip

POS_TEST(screen_down_move_up) {
    PosInputLogic s;
    pos_input_logic_init(&s);
    PosInputOut o[2];
    POS_EXPECT_EQ_INT(pos_input_logic_step(&s, 1000, false, 0, 0, SCREEN, o), 0);
    POS_REQUIRE(pos_input_logic_step(&s, 1000, true, 100, 200, SCREEN, o) == 1);
    POS_EXPECT_EQ_INT(o[0].kind, PosInputOutTouchDown);
    POS_EXPECT_EQ_INT(o[0].x, 100);
    POS_EXPECT_EQ_INT(o[0].y, 200);
    POS_EXPECT(pos_input_logic_active(&s));
    // 3 px: below the threshold.
    POS_EXPECT_EQ_INT(pos_input_logic_step(&s, 1100, true, 103, 200, SCREEN, o), 0);
    // 4 px from the last reported point: a move.
    POS_REQUIRE(pos_input_logic_step(&s, 1110, true, 104, 200, SCREEN, o) == 1);
    POS_EXPECT_EQ_INT(o[0].kind, PosInputOutTouchMove);
    POS_EXPECT_EQ_INT(o[0].x, 104);
    // Far enough but too soon (< 33 ms): no move.
    POS_EXPECT_EQ_INT(pos_input_logic_step(&s, 1130, true, 150, 250, SCREEN, o), 0);
    POS_REQUIRE(pos_input_logic_step(&s, 1143, true, 151, 251, SCREEN, o) == 1);
    POS_EXPECT_EQ_INT(o[0].x, 151);
    // Up at the last sampled position, even if it was not reported.
    POS_EXPECT_EQ_INT(pos_input_logic_step(&s, 1150, true, 152, 251, SCREEN, o), 0);
    POS_REQUIRE(pos_input_logic_step(&s, 1160, false, 0, 0, SCREEN, o) == 1);
    POS_EXPECT_EQ_INT(o[0].kind, PosInputOutTouchUp);
    POS_EXPECT_EQ_INT(o[0].x, 152);
    POS_EXPECT_EQ_INT(o[0].y, 251);
    POS_EXPECT(!pos_input_logic_active(&s));
}

POS_TEST(move_rate_at_most_30_per_second) {
    PosInputLogic s;
    pos_input_logic_init(&s);
    PosInputOut o[2];
    pos_input_logic_step(&s, 0, true, 0, 0, SCREEN, o);
    int moves = 0;
    for (uint32_t t = 5; t <= 1000; t += 5) {
        moves += pos_input_logic_step(&s, t, true, (int)(t / 5) * 10 % 600, 300, SCREEN, o);
    }
    POS_EXPECT(moves >= 25 && moves <= 30);
}

POS_TEST(key_short_and_long) {
    PosInputLogic s;
    pos_input_logic_init(&s);
    PosInputOut o[2];
    POS_EXPECT_EQ_INT(pos_input_logic_step(&s, 0, true, 80, KY, 0, o), 0);
    POS_EXPECT_EQ_INT(pos_input_logic_step(&s, 599, true, 80, KY, 0, o), 0);
    POS_REQUIRE(pos_input_logic_step(&s, 599, false, 0, 0, SCREEN, o) == 1);
    POS_EXPECT_EQ_INT(o[0].kind, PosInputOutKeyShort);
    POS_EXPECT_EQ_INT(o[0].key, 0);

    POS_EXPECT_EQ_INT(pos_input_logic_step(&s, 1000, true, 400, KY, 2, o), 0);
    POS_REQUIRE(pos_input_logic_step(&s, 1600, true, 400, KY, 2, o) == 1);
    POS_EXPECT_EQ_INT(o[0].kind, PosInputOutKeyLong);
    POS_EXPECT_EQ_INT(o[0].key, 2);
    // Sent once only, and no short on release.
    POS_EXPECT_EQ_INT(pos_input_logic_step(&s, 2500, true, 400, KY, 2, o), 0);
    POS_EXPECT_EQ_INT(pos_input_logic_step(&s, 2600, false, 0, 0, SCREEN, o), 0);
    POS_EXPECT(!pos_input_logic_active(&s));
}

POS_TEST(key_long_on_release_after_600_without_tick) {
    PosInputLogic s;
    pos_input_logic_init(&s);
    PosInputOut o[2];
    pos_input_logic_step(&s, 0, true, 240, KY, 1, o);
    POS_REQUIRE(pos_input_logic_step(&s, 700, false, 0, 0, SCREEN, o) == 1);
    POS_EXPECT_EQ_INT(o[0].kind, PosInputOutKeyLong);
    POS_EXPECT_EQ_INT(o[0].key, 1);
}

POS_TEST(key_slide_cancels) {
    PosInputLogic s;
    pos_input_logic_init(&s);
    PosInputOut o[2];
    // Onto another key.
    pos_input_logic_step(&s, 0, true, 80, KY, 0, o);
    POS_EXPECT_EQ_INT(pos_input_logic_step(&s, 100, true, 240, KY, 1, o), 0);
    POS_EXPECT_EQ_INT(pos_input_logic_step(&s, 200, true, 80, KY, 0, o), 0);  // back: still cancelled
    POS_EXPECT_EQ_INT(pos_input_logic_step(&s, 900, true, 80, KY, 0, o), 0);  // no long either
    POS_EXPECT_EQ_INT(pos_input_logic_step(&s, 950, false, 0, 0, SCREEN, o), 0);
    // Onto the screen.
    pos_input_logic_step(&s, 2000, true, 400, KY, 2, o);
    POS_EXPECT_EQ_INT(pos_input_logic_step(&s, 2100, true, 400, 1000, SCREEN, o), 0);
    POS_EXPECT_EQ_INT(pos_input_logic_step(&s, 2200, false, 0, 0, SCREEN, o), 0);
    POS_EXPECT(!pos_input_logic_active(&s));
}

POS_TEST(screen_touch_into_key_strip_stays_screen) {
    PosInputLogic s;
    pos_input_logic_init(&s);
    PosInputOut o[2];
    POS_REQUIRE(pos_input_logic_step(&s, 0, true, 300, 1200, SCREEN, o) == 1);
    POS_REQUIRE(pos_input_logic_step(&s, 100, true, 300, 1350, 1, o) == 1);
    POS_EXPECT_EQ_INT(o[0].kind, PosInputOutTouchMove);
    POS_EXPECT_EQ_INT(o[0].y, 1215);
    POS_REQUIRE(pos_input_logic_step(&s, 200, false, 0, 0, SCREEN, o) == 1);
    POS_EXPECT_EQ_INT(o[0].kind, PosInputOutTouchUp);
}

POS_TEST(clock_wrap) {
    PosInputLogic s;
    pos_input_logic_init(&s);
    PosInputOut o[2];
    pos_input_logic_step(&s, 0xFFFFFF00u, true, 80, KY, 0, o);
    POS_REQUIRE(pos_input_logic_step(&s, 0x00000200u, true, 80, KY, 0, o) == 1);  // 768 ms later
    POS_EXPECT_EQ_INT(o[0].kind, PosInputOutKeyLong);
}

static PosKeyRoute route(int kind, int key, bool app) {
    const PosInputOut o = { (uint8_t)kind, (int8_t)key, 0, 0 };
    return pos_input_route_key(&o, app);
}

POS_TEST(key_routing_m23) {
    for (int app = 0; app <= 1; app++) {
        // Left short: Back to whoever is in front.
        PosKeyRoute r = route(PosInputOutKeyShort, POS_INPUT_KEY_LEFT, app);
        POS_EXPECT(r.kind == PosKeyRouteFront && r.type == PosEventBack && r.key == PosKeyLeft);
        // Left long: a key event for the app's own use.
        r = route(PosInputOutKeyLong, POS_INPUT_KEY_LEFT, app);
        POS_EXPECT(r.kind == PosKeyRouteFront && r.type == PosEventKeyLong && r.key == PosKeyLeft);
        // Right: short and long are the app's.
        r = route(PosInputOutKeyShort, POS_INPUT_KEY_RIGHT, app);
        POS_EXPECT(r.kind == PosKeyRouteFront && r.type == PosEventKeyShort && r.key == PosKeyRight);
        r = route(PosInputOutKeyLong, POS_INPUT_KEY_RIGHT, app);
        POS_EXPECT(r.kind == PosKeyRouteFront && r.type == PosEventKeyLong && r.key == PosKeyRight);
        // Middle: short and long the same.
        const PosKeyRouteKind want = app ? PosKeyRouteAppExit : PosKeyRouteDesktopHome;
        POS_EXPECT(route(PosInputOutKeyShort, POS_INPUT_KEY_MIDDLE, app).kind == want);
        POS_EXPECT(route(PosInputOutKeyLong, POS_INPUT_KEY_MIDDLE, app).kind == want);
    }
    // Not keys.
    POS_EXPECT(route(PosInputOutTouchDown, POS_INPUT_KEY_LEFT, true).kind == PosKeyRouteNone);
    POS_EXPECT(route(PosInputOutKeyShort, POS_INPUT_KEY_NONE, true).kind == PosKeyRouteNone);
    POS_EXPECT(pos_input_route_key(NULL, false).kind == PosKeyRouteNone);
}

static const PosTestCase k_cases[] = {
    POS_CASE(key_routing_m23),
    POS_CASE(screen_down_move_up),
    POS_CASE(move_rate_at_most_30_per_second),
    POS_CASE(key_short_and_long),
    POS_CASE(key_long_on_release_after_600_without_tick),
    POS_CASE(key_slide_cancels),
    POS_CASE(screen_touch_into_key_strip_stays_screen),
    POS_CASE(clock_wrap),
};

const PosTestSuite pos_svc_suite_input = POS_SUITE("input", k_cases);
