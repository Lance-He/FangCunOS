/*
 * Host tests for the pure parts of fc_app_dialog() (M3 spec §3): labels, layout,
 * button hit test, event -> action / result. Wrapping with "…" is fc_ui's
 * fc_text_draw_wrapped() / fc_text_count_wrapped(), tested in fc_ui
 * (text.dialog_body_wrap and friends).
 */
#include <string.h>

#include "fc_dialog_logic.h"
#include "fc_test.h"

#define EQ(got, want) \
    do { \
        const long g_ = (long)(got); \
        const long w_ = (long)(want); \
        FC_EXPECT_EQ_INT(g_, w_); \
    } while (0)
#define OK(cond) \
    do { \
        const bool ok_ = (cond); \
        FC_EXPECT(ok_); \
    } while (0)

static FcEvent ev(FcEventType type, int x, int y) {
    FcEvent e;
    memset(&e, 0, sizeof(e));
    e.type = (uint8_t)type;
    e.x = (int16_t)x;
    e.y = (int16_t)y;
    return e;
}

static FcEvent key(FcEventType type, FcKey k) {
    FcEvent e = ev(type, 0, 0);
    e.key = (uint8_t)k;
    return e;
}

FC_TEST(short_label) {
    char out[FC_DLG_LABEL_BYTES];
    fc_dialog_short_label("OK", out);
    OK(strcmp(out, "OK") == 0);
    fc_dialog_short_label("Cancel now", out);
    OK(strcmp(out, "Cancel") == 0);
    // 确定清空全部内容 -> six characters, never a broken one
    fc_dialog_short_label("\xE7\xA1\xAE\xE5\xAE\x9A\xE6\xB8\x85\xE7\xA9\xBA\xE5\x85\xA8\xE9\x83\xA8\xE5\x86\x85\xE5\xAE\xB9", out);
    EQ(strlen(out), 18);
    fc_dialog_short_label("\xF0\x9F\x98\x80\xF0\x9F\x98\x80\xF0\x9F\x98\x80\xF0\x9F\x98\x80\xF0\x9F\x98\x80\xF0\x9F\x98\x80"
                           "\xF0\x9F\x98\x80", out);
    EQ(strlen(out), 24);
    fc_dialog_short_label(NULL, out);
    EQ(out[0], 0);
    fc_dialog_short_label("", out);
    EQ(out[0], 0);
}

FC_TEST(layout_two_buttons) {
    FcDialogLayout l;
    fc_dialog_layout(true, 2, true, &l);
    // 560 wide, centred; height = 32 + 32 + 20 + 2 * 28 + 28 + 72 + 28 = 268, centred.
    EQ(l.frame.w, 560);
    EQ(l.frame.x, 62);
    EQ(l.frame.h, 268);
    EQ(l.frame.y, (1216 - 268) / 2);
    EQ(l.title.x, 62 + 32);
    EQ(l.title.y, l.frame.y + 32);
    EQ(l.title.w, 496);
    EQ(l.body.y, l.title.y + 32 + 20);
    EQ(l.body.h, 56);
    EQ(l.body_lines, 2);
    EQ(l.ok.h, 72);
    EQ(l.cancel.h, 72);
    EQ(l.ok.y, l.body.y + 56 + 28);
    EQ(l.cancel.y, l.ok.y);
    // Cancel left, OK right, equal widths, both inside the padding.
    EQ(l.cancel.x, 94);
    EQ(l.cancel.w, (496 - 24) / 2);
    EQ(l.ok.w, l.cancel.w);
    EQ(l.ok.x + l.ok.w, 62 + 560 - 32);
    OK(l.cancel.x + l.cancel.w + 24 <= l.ok.x);
    EQ(l.ok.y + l.ok.h + 28, l.frame.y + l.frame.h);
}

FC_TEST(layout_variants) {
    FcDialogLayout l;
    fc_dialog_layout(false, 0, false, &l);  // OK button only
    EQ(l.title.w, 0);
    EQ(l.body.w, 0);
    EQ(l.cancel.w, 0);
    EQ(l.ok.x, 94);
    EQ(l.ok.w, 496);  // full row
    EQ(l.frame.h, 32 + 72 + 28);
    fc_dialog_layout(true, 9, false, &l);  // body lines clamp to 4
    EQ(l.body_lines, 4);
    EQ(l.body.h, 4 * 28);
    EQ(l.frame.h, 32 + 32 + 20 + 4 * 28 + 28 + 72 + 28);
    fc_dialog_layout(false, -3, true, &l);
    EQ(l.body_lines, 0);
    EQ(l.body.w, 0);
    // Every size fits the screen.
    for (int t = 0; t < 2; t++) {
        for (int n = 0; n <= 4; n++) {
            fc_dialog_layout(t == 1, n, true, &l);
            OK(l.frame.y >= 0 && l.frame.y + l.frame.h <= 1216);
        }
    }
}

FC_TEST(hit_test_edges) {
    FcDialogLayout l;
    fc_dialog_layout(true, 1, true, &l);
    const FcRect ok = l.ok;
    const FcRect ca = l.cancel;
    const FcRect f = l.frame;
    EQ(fc_dialog_hit(&l, ok.x, ok.y), FcDialogHitOk);
    EQ(fc_dialog_hit(&l, ok.x + ok.w - 1, ok.y + ok.h - 1), FcDialogHitOk);
    EQ(fc_dialog_hit(&l, ok.x + ok.w, ok.y), FcDialogHitInside);  // right of OK: padding
    EQ(fc_dialog_hit(&l, ok.x - 1, ok.y), FcDialogHitInside);     // the gap
    EQ(fc_dialog_hit(&l, ca.x, ca.y + ca.h - 1), FcDialogHitCancel);
    EQ(fc_dialog_hit(&l, ca.x + ca.w - 1, ca.y), FcDialogHitCancel);
    EQ(fc_dialog_hit(&l, ca.x, ca.y + ca.h), FcDialogHitInside);
    EQ(fc_dialog_hit(&l, f.x, f.y), FcDialogHitInside);
    EQ(fc_dialog_hit(&l, f.x - 1, f.y), FcDialogHitOutside);
    EQ(fc_dialog_hit(&l, f.x, f.y + f.h), FcDialogHitOutside);
    EQ(fc_dialog_hit(&l, 0, 0), FcDialogHitOutside);
    fc_dialog_layout(true, 1, false, &l);  // no cancel: its old place is the OK button
    EQ(fc_dialog_hit(&l, ca.x, ca.y), FcDialogHitOk);
}

FC_TEST(tap_buttons) {
    FcDialogLayout l;
    fc_dialog_layout(true, 1, true, &l);
    FcDialogState st;
    fc_dialog_state_init(&st);
    const int ox = l.ok.x + 10;
    const int oy = l.ok.y + 10;
    FcEvent e = ev(FcEventTouchDown, ox, oy);
    FcDialogAction a = fc_dialog_on_event(&st, &l, &e);
    EQ(a.kind, FcDialogActPress);
    EQ(a.button, FcDialogHitOk);
    e = ev(FcEventTouchMove, ox + 20, oy);  // still on the button
    EQ(fc_dialog_on_event(&st, &l, &e).kind, FcDialogActNone);
    e = ev(FcEventTouchUp, ox + 20, oy);
    a = fc_dialog_on_event(&st, &l, &e);
    EQ(a.kind, FcDialogActClose);
    EQ(a.result, FcDialogOk);

    fc_dialog_state_init(&st);
    e = ev(FcEventTouchDown, l.cancel.x + 5, l.cancel.y + 5);
    EQ(fc_dialog_on_event(&st, &l, &e).button, FcDialogHitCancel);
    e = ev(FcEventTouchUp, l.cancel.x + 5, l.cancel.y + 5);
    a = fc_dialog_on_event(&st, &l, &e);
    EQ(a.kind, FcDialogActClose);
    EQ(a.result, FcDialogCancel);
}

FC_TEST(slide_off_and_outside) {
    FcDialogLayout l;
    fc_dialog_layout(false, 2, true, &l);
    FcDialogState st;
    fc_dialog_state_init(&st);
    // Down on OK, slide off: un-press; the release then does nothing.
    FcEvent e = ev(FcEventTouchDown, l.ok.x + 3, l.ok.y + 3);
    EQ(fc_dialog_on_event(&st, &l, &e).kind, FcDialogActPress);
    e = ev(FcEventTouchMove, l.ok.x - 30, l.ok.y + 3);
    FcDialogAction a = fc_dialog_on_event(&st, &l, &e);
    EQ(a.kind, FcDialogActUnpress);
    EQ(a.button, FcDialogHitOk);
    e = ev(FcEventTouchUp, l.ok.x + 3, l.ok.y + 3);
    EQ(fc_dialog_on_event(&st, &l, &e).kind, FcDialogActNone);
    // Down on OK, released over Cancel: un-press, no result.
    e = ev(FcEventTouchDown, l.ok.x + 3, l.ok.y + 3);
    EQ(fc_dialog_on_event(&st, &l, &e).kind, FcDialogActPress);
    e = ev(FcEventTouchUp, l.cancel.x + 3, l.cancel.y + 3);
    EQ(fc_dialog_on_event(&st, &l, &e).kind, FcDialogActUnpress);
    // Touches outside the box and inside it off the buttons are ignored.
    static const int k_pts[][2] = {{5, 5}, {680, 1210}, {100, 100}};
    for (int i = 0; i < 3; i++) {
        e = ev(FcEventTouchDown, k_pts[i][0], k_pts[i][1]);
        EQ(fc_dialog_on_event(&st, &l, &e).kind, FcDialogActNone);
        e = ev(FcEventTouchUp, k_pts[i][0], k_pts[i][1]);
        EQ(fc_dialog_on_event(&st, &l, &e).kind, FcDialogActNone);
    }
    e = ev(FcEventTouchDown, l.frame.x + 5, l.frame.y + 5);
    EQ(fc_dialog_on_event(&st, &l, &e).kind, FcDialogActNone);
}

FC_TEST(keys_and_system_events) {
    FcDialogLayout two;
    FcDialogLayout one;
    fc_dialog_layout(true, 1, true, &two);
    fc_dialog_layout(true, 1, false, &one);
    FcDialogState st;
    fc_dialog_state_init(&st);
    FcEvent e = key(FcEventBack, FcKeyLeft);
    FcDialogAction a = fc_dialog_on_event(&st, &two, &e);
    EQ(a.kind, FcDialogActClose);
    EQ(a.result, FcDialogCancel);
    a = fc_dialog_on_event(&st, &one, &e);  // a notice: Back acknowledges
    EQ(a.kind, FcDialogActClose);
    EQ(a.result, FcDialogOk);
    e = key(FcEventExit, FcKeyNone);
    a = fc_dialog_on_event(&st, &one, &e);
    EQ(a.kind, FcDialogActClose);
    EQ(a.result, FcDialogCancel);
    e = key(FcEventResume, FcKeyNone);
    EQ(fc_dialog_on_event(&st, &two, &e).kind, FcDialogActRedraw);
    // Right key (short, long), left long press, None: ignored.
    e = key(FcEventKeyShort, FcKeyRight);
    EQ(fc_dialog_on_event(&st, &two, &e).kind, FcDialogActNone);
    e = key(FcEventKeyLong, FcKeyRight);
    EQ(fc_dialog_on_event(&st, &two, &e).kind, FcDialogActNone);
    e = key(FcEventKeyLong, FcKeyLeft);
    EQ(fc_dialog_on_event(&st, &two, &e).kind, FcDialogActNone);
    e = key(FcEventNone, FcKeyNone);
    EQ(fc_dialog_on_event(&st, &two, &e).kind, FcDialogActNone);
    // Exit or Resume while a button is held: the press is forgotten, the next
    // release does nothing.
    e = ev(FcEventTouchDown, two.ok.x + 2, two.ok.y + 2);
    EQ(fc_dialog_on_event(&st, &two, &e).kind, FcDialogActPress);
    e = key(FcEventResume, FcKeyNone);
    EQ(fc_dialog_on_event(&st, &two, &e).kind, FcDialogActRedraw);
    e = ev(FcEventTouchUp, two.ok.x + 2, two.ok.y + 2);
    EQ(fc_dialog_on_event(&st, &two, &e).kind, FcDialogActNone);
    // A second finger-down while one button is held is ignored.
    e = ev(FcEventTouchDown, two.ok.x + 2, two.ok.y + 2);
    EQ(fc_dialog_on_event(&st, &two, &e).kind, FcDialogActPress);
    e = ev(FcEventTouchDown, two.cancel.x + 2, two.cancel.y + 2);
    EQ(fc_dialog_on_event(&st, &two, &e).kind, FcDialogActNone);
}

static const FcTestCase k_cases[] = {
    FC_CASE(short_label),    FC_CASE(layout_two_buttons),    FC_CASE(layout_variants),
    FC_CASE(hit_test_edges), FC_CASE(tap_buttons),           FC_CASE(slide_off_and_outside),
    FC_CASE(keys_and_system_events),
};
const FcTestSuite fc_api_suite_dialog = FC_SUITE("dialog", k_cases);
