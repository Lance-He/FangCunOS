/*
 * Host tests for the pure parts of pos_app_dialog() (M3 spec §3): labels, layout,
 * button hit test, event -> action / result. Wrapping with "…" is pos_ui's
 * pos_text_draw_wrapped() / pos_text_count_wrapped(), tested in pos_ui
 * (text.dialog_body_wrap and friends).
 */
#include <string.h>

#include "pos_dialog_logic.h"
#include "pos_test.h"

#define EQ(got, want) \
    do { \
        const long g_ = (long)(got); \
        const long w_ = (long)(want); \
        POS_EXPECT_EQ_INT(g_, w_); \
    } while (0)
#define OK(cond) \
    do { \
        const bool ok_ = (cond); \
        POS_EXPECT(ok_); \
    } while (0)

static PosEvent ev(PosEventType type, int x, int y) {
    PosEvent e;
    memset(&e, 0, sizeof(e));
    e.type = (uint8_t)type;
    e.x = (int16_t)x;
    e.y = (int16_t)y;
    return e;
}

static PosEvent key(PosEventType type, PosKey k) {
    PosEvent e = ev(type, 0, 0);
    e.key = (uint8_t)k;
    return e;
}

POS_TEST(short_label) {
    char out[POS_DLG_LABEL_BYTES];
    pos_dialog_short_label("OK", out);
    OK(strcmp(out, "OK") == 0);
    pos_dialog_short_label("Cancel now", out);
    OK(strcmp(out, "Cancel") == 0);
    // 确定清空全部内容 -> six characters, never a broken one
    pos_dialog_short_label("\xE7\xA1\xAE\xE5\xAE\x9A\xE6\xB8\x85\xE7\xA9\xBA\xE5\x85\xA8\xE9\x83\xA8\xE5\x86\x85\xE5\xAE\xB9", out);
    EQ(strlen(out), 18);
    pos_dialog_short_label("\xF0\x9F\x98\x80\xF0\x9F\x98\x80\xF0\x9F\x98\x80\xF0\x9F\x98\x80\xF0\x9F\x98\x80\xF0\x9F\x98\x80"
                           "\xF0\x9F\x98\x80", out);
    EQ(strlen(out), 24);
    pos_dialog_short_label(NULL, out);
    EQ(out[0], 0);
    pos_dialog_short_label("", out);
    EQ(out[0], 0);
}

POS_TEST(layout_two_buttons) {
    PosDialogLayout l;
    pos_dialog_layout(true, 2, true, &l);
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

POS_TEST(layout_variants) {
    PosDialogLayout l;
    pos_dialog_layout(false, 0, false, &l);  // OK button only
    EQ(l.title.w, 0);
    EQ(l.body.w, 0);
    EQ(l.cancel.w, 0);
    EQ(l.ok.x, 94);
    EQ(l.ok.w, 496);  // full row
    EQ(l.frame.h, 32 + 72 + 28);
    pos_dialog_layout(true, 9, false, &l);  // body lines clamp to 4
    EQ(l.body_lines, 4);
    EQ(l.body.h, 4 * 28);
    EQ(l.frame.h, 32 + 32 + 20 + 4 * 28 + 28 + 72 + 28);
    pos_dialog_layout(false, -3, true, &l);
    EQ(l.body_lines, 0);
    EQ(l.body.w, 0);
    // Every size fits the screen.
    for (int t = 0; t < 2; t++) {
        for (int n = 0; n <= 4; n++) {
            pos_dialog_layout(t == 1, n, true, &l);
            OK(l.frame.y >= 0 && l.frame.y + l.frame.h <= 1216);
        }
    }
}

POS_TEST(hit_test_edges) {
    PosDialogLayout l;
    pos_dialog_layout(true, 1, true, &l);
    const PosRect ok = l.ok;
    const PosRect ca = l.cancel;
    const PosRect f = l.frame;
    EQ(pos_dialog_hit(&l, ok.x, ok.y), PosDialogHitOk);
    EQ(pos_dialog_hit(&l, ok.x + ok.w - 1, ok.y + ok.h - 1), PosDialogHitOk);
    EQ(pos_dialog_hit(&l, ok.x + ok.w, ok.y), PosDialogHitInside);  // right of OK: padding
    EQ(pos_dialog_hit(&l, ok.x - 1, ok.y), PosDialogHitInside);     // the gap
    EQ(pos_dialog_hit(&l, ca.x, ca.y + ca.h - 1), PosDialogHitCancel);
    EQ(pos_dialog_hit(&l, ca.x + ca.w - 1, ca.y), PosDialogHitCancel);
    EQ(pos_dialog_hit(&l, ca.x, ca.y + ca.h), PosDialogHitInside);
    EQ(pos_dialog_hit(&l, f.x, f.y), PosDialogHitInside);
    EQ(pos_dialog_hit(&l, f.x - 1, f.y), PosDialogHitOutside);
    EQ(pos_dialog_hit(&l, f.x, f.y + f.h), PosDialogHitOutside);
    EQ(pos_dialog_hit(&l, 0, 0), PosDialogHitOutside);
    pos_dialog_layout(true, 1, false, &l);  // no cancel: its old place is the OK button
    EQ(pos_dialog_hit(&l, ca.x, ca.y), PosDialogHitOk);
}

POS_TEST(tap_buttons) {
    PosDialogLayout l;
    pos_dialog_layout(true, 1, true, &l);
    PosDialogState st;
    pos_dialog_state_init(&st);
    const int ox = l.ok.x + 10;
    const int oy = l.ok.y + 10;
    PosEvent e = ev(PosEventTouchDown, ox, oy);
    PosDialogAction a = pos_dialog_on_event(&st, &l, &e);
    EQ(a.kind, PosDialogActPress);
    EQ(a.button, PosDialogHitOk);
    e = ev(PosEventTouchMove, ox + 20, oy);  // still on the button
    EQ(pos_dialog_on_event(&st, &l, &e).kind, PosDialogActNone);
    e = ev(PosEventTouchUp, ox + 20, oy);
    a = pos_dialog_on_event(&st, &l, &e);
    EQ(a.kind, PosDialogActClose);
    EQ(a.result, PosDialogOk);

    pos_dialog_state_init(&st);
    e = ev(PosEventTouchDown, l.cancel.x + 5, l.cancel.y + 5);
    EQ(pos_dialog_on_event(&st, &l, &e).button, PosDialogHitCancel);
    e = ev(PosEventTouchUp, l.cancel.x + 5, l.cancel.y + 5);
    a = pos_dialog_on_event(&st, &l, &e);
    EQ(a.kind, PosDialogActClose);
    EQ(a.result, PosDialogCancel);
}

POS_TEST(slide_off_and_outside) {
    PosDialogLayout l;
    pos_dialog_layout(false, 2, true, &l);
    PosDialogState st;
    pos_dialog_state_init(&st);
    // Down on OK, slide off: un-press; the release then does nothing.
    PosEvent e = ev(PosEventTouchDown, l.ok.x + 3, l.ok.y + 3);
    EQ(pos_dialog_on_event(&st, &l, &e).kind, PosDialogActPress);
    e = ev(PosEventTouchMove, l.ok.x - 30, l.ok.y + 3);
    PosDialogAction a = pos_dialog_on_event(&st, &l, &e);
    EQ(a.kind, PosDialogActUnpress);
    EQ(a.button, PosDialogHitOk);
    e = ev(PosEventTouchUp, l.ok.x + 3, l.ok.y + 3);
    EQ(pos_dialog_on_event(&st, &l, &e).kind, PosDialogActNone);
    // Down on OK, released over Cancel: un-press, no result.
    e = ev(PosEventTouchDown, l.ok.x + 3, l.ok.y + 3);
    EQ(pos_dialog_on_event(&st, &l, &e).kind, PosDialogActPress);
    e = ev(PosEventTouchUp, l.cancel.x + 3, l.cancel.y + 3);
    EQ(pos_dialog_on_event(&st, &l, &e).kind, PosDialogActUnpress);
    // Touches outside the box and inside it off the buttons are ignored.
    static const int k_pts[][2] = {{5, 5}, {680, 1210}, {100, 100}};
    for (int i = 0; i < 3; i++) {
        e = ev(PosEventTouchDown, k_pts[i][0], k_pts[i][1]);
        EQ(pos_dialog_on_event(&st, &l, &e).kind, PosDialogActNone);
        e = ev(PosEventTouchUp, k_pts[i][0], k_pts[i][1]);
        EQ(pos_dialog_on_event(&st, &l, &e).kind, PosDialogActNone);
    }
    e = ev(PosEventTouchDown, l.frame.x + 5, l.frame.y + 5);
    EQ(pos_dialog_on_event(&st, &l, &e).kind, PosDialogActNone);
}

POS_TEST(keys_and_system_events) {
    PosDialogLayout two;
    PosDialogLayout one;
    pos_dialog_layout(true, 1, true, &two);
    pos_dialog_layout(true, 1, false, &one);
    PosDialogState st;
    pos_dialog_state_init(&st);
    PosEvent e = key(PosEventBack, PosKeyLeft);
    PosDialogAction a = pos_dialog_on_event(&st, &two, &e);
    EQ(a.kind, PosDialogActClose);
    EQ(a.result, PosDialogCancel);
    a = pos_dialog_on_event(&st, &one, &e);  // a notice: Back acknowledges
    EQ(a.kind, PosDialogActClose);
    EQ(a.result, PosDialogOk);
    e = key(PosEventExit, PosKeyNone);
    a = pos_dialog_on_event(&st, &one, &e);
    EQ(a.kind, PosDialogActClose);
    EQ(a.result, PosDialogCancel);
    e = key(PosEventResume, PosKeyNone);
    EQ(pos_dialog_on_event(&st, &two, &e).kind, PosDialogActRedraw);
    // Right key (short, long), left long press, None: ignored.
    e = key(PosEventKeyShort, PosKeyRight);
    EQ(pos_dialog_on_event(&st, &two, &e).kind, PosDialogActNone);
    e = key(PosEventKeyLong, PosKeyRight);
    EQ(pos_dialog_on_event(&st, &two, &e).kind, PosDialogActNone);
    e = key(PosEventKeyLong, PosKeyLeft);
    EQ(pos_dialog_on_event(&st, &two, &e).kind, PosDialogActNone);
    e = key(PosEventNone, PosKeyNone);
    EQ(pos_dialog_on_event(&st, &two, &e).kind, PosDialogActNone);
    // Exit or Resume while a button is held: the press is forgotten, the next
    // release does nothing.
    e = ev(PosEventTouchDown, two.ok.x + 2, two.ok.y + 2);
    EQ(pos_dialog_on_event(&st, &two, &e).kind, PosDialogActPress);
    e = key(PosEventResume, PosKeyNone);
    EQ(pos_dialog_on_event(&st, &two, &e).kind, PosDialogActRedraw);
    e = ev(PosEventTouchUp, two.ok.x + 2, two.ok.y + 2);
    EQ(pos_dialog_on_event(&st, &two, &e).kind, PosDialogActNone);
    // A second finger-down while one button is held is ignored.
    e = ev(PosEventTouchDown, two.ok.x + 2, two.ok.y + 2);
    EQ(pos_dialog_on_event(&st, &two, &e).kind, PosDialogActPress);
    e = ev(PosEventTouchDown, two.cancel.x + 2, two.cancel.y + 2);
    EQ(pos_dialog_on_event(&st, &two, &e).kind, PosDialogActNone);
}

static const PosTestCase k_cases[] = {
    POS_CASE(short_label),    POS_CASE(layout_two_buttons),    POS_CASE(layout_variants),
    POS_CASE(hit_test_edges), POS_CASE(tap_buttons),           POS_CASE(slide_off_and_outside),
    POS_CASE(keys_and_system_events),
};
const PosTestSuite pos_api_suite_dialog = POS_SUITE("dialog", k_cases);
