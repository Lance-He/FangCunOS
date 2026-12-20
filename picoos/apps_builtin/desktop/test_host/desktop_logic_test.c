/*
 * Host tests for logic/desktop_logic.c (M2 spec §8.5, M2.2 §3): hit testing (every
 * button, every row, boundary pixels), icon geometry, paging (0, 1, 6, 7, 64 apps),
 * date, capacity and tile texts. M2.2 sub-pages, keyboard, time and value texts:
 * desktop_m22_logic_test.c.
 */
#include <string.h>

#include "desktop_logic.h"
#include "pos_test.h"

#define EXPECT_STR(got, want) POS_EXPECT(strcmp((got), (want)) == 0)

static bool same(DlRect a, DlRect b) {
    return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h;
}

static bool line_is(DlLine l, int x0, int y0, int x1, int y1) {
    return l.x0 == x0 && l.y0 == y0 && l.x1 == x1 && l.y1 == y1;
}

static DlHitState home(void) {
    return (DlHitState){ .view = DlViewHome };
}

static DlHitState menu(int rows, bool prev, bool next) {
    return (DlHitState){ .view = DlViewMenu, .rows_on_page = rows, .has_prev = prev, .has_next = next };
}

/* Each corner pixel of `r` hits `kind` / `index`; the pixel just outside each edge does not. */
static int edge_check(const DlHitState* st, DlRect r, DlHitKind kind, int index) {
    int bad = 0;
    const int in[4][2] = { { r.x, r.y }, { r.x + r.w - 1, r.y }, { r.x, r.y + r.h - 1 },
                           { r.x + r.w - 1, r.y + r.h - 1 } };
    for (int i = 0; i < 4; i++) {
        const DlHit h = dl_hit_test(st, in[i][0], in[i][1]);
        if (h.kind != kind || h.index != index) bad++;
    }
    const int out[4][2] = { { r.x - 1, r.y + r.h / 2 }, { r.x + r.w, r.y + r.h / 2 },
                            { r.x + r.w / 2, r.y - 1 }, { r.x + r.w / 2, r.y + r.h } };
    for (int i = 0; i < 4; i++) {
        const DlHit h = dl_hit_test(st, out[i][0], out[i][1]);
        if (h.kind == kind && h.index == index) bad++;
    }
    return bad;
}

static bool inside(DlRect inner, DlRect outer) {
    return inner.x >= outer.x && inner.y >= outer.y && inner.x + inner.w <= outer.x + outer.w &&
           inner.y + inner.h <= outer.y + outer.h;
}

/* ---- hit ---- */

POS_TEST(hit_home_tiles_edges) {
    const DlHitState st = home();
    for (int i = 0; i < DL_TILES; i++) POS_EXPECT_EQ_INT(edge_check(&st, dl_tile_rect(i), DlHitTile, i), 0);
    POS_EXPECT_EQ_INT(dl_hit_test(&st, 36, 984).kind, DlHitTile);
    POS_EXPECT_EQ_INT(dl_hit_test(&st, 647, 1171).index, 3);
    POS_EXPECT_EQ_INT(dl_hit_test(&st, 185, 1050).kind, DlHitNone);       // gap between tiles
    POS_EXPECT_EQ_INT(dl_hit_test(&st, 300, 1172).kind, DlHitNone);
}

POS_TEST(hit_home_clock_and_elsewhere) {
    const DlHitState st = home();
    POS_EXPECT_EQ_INT(dl_hit_test(&st, 342, 300).kind, DlHitNone);         // clock is no longer clickable
    POS_EXPECT_EQ_INT(dl_hit_test(&st, 342, 480).kind, DlHitNone);
    POS_EXPECT_EQ_INT(dl_hit_test(&st, 10, 10).kind, DlHitNone);          // status bar on home
    POS_EXPECT_EQ_INT(dl_hit_test(&st, 342, 800).kind, DlHitNone);
    POS_EXPECT_EQ_INT(dl_hit_test(&st, 300, 1080).kind, DlHitTile);
    POS_EXPECT_EQ_INT(dl_hit_test(&st, -1, -1).kind, DlHitNone);
    POS_EXPECT_EQ_INT(dl_hit_test(&st, 684, 1216).kind, DlHitNone);
    POS_EXPECT_EQ_INT(dl_hit_test(NULL, 100, 950).kind, DlHitNone);
}

POS_TEST(hit_menu_status_bar) {
    const DlHitState st = menu(6, true, true);
    POS_EXPECT_EQ_INT(dl_hit_test(&st, 0, 0).kind, DlHitStatusBar);
    const DlHit edge = dl_hit_test(&st, DL_BAR_HOME_TAP_W - 1, DL_BAR_H + DL_BAR_LINE - 1);
    POS_EXPECT_EQ_INT(edge.kind, DlHitStatusBar);
    POS_EXPECT_EQ_INT(dl_hit_test(&st, DL_BAR_HOME_TAP_W, 30).kind, DlHitNone);
    POS_EXPECT_EQ_INT(dl_hit_test(&st, 683, 73).kind, DlHitNone);          // right side of bar does not jump home
    POS_EXPECT_EQ_INT(dl_hit_test(&st, 20, 74).kind, DlHitNone);           // below bar
    POS_EXPECT_EQ_INT(dl_hit_test(&st, 684, 10).kind, DlHitNone);
    POS_EXPECT_EQ_INT(dl_hit_test(&st, -1, 10).kind, DlHitNone);
}

POS_TEST(hit_menu_close_button) {
    const DlHitState st = menu(0, false, false);
    POS_EXPECT_EQ_INT(edge_check(&st, DL_CLOSE_BUTTON, DlHitClose, 0), 0);
    POS_EXPECT_EQ_INT(dl_hit_test(&st, 508, 106).kind, DlHitClose);
    POS_EXPECT_EQ_INT(dl_hit_test(&st, 647, 173).kind, DlHitClose);
    POS_EXPECT_EQ_INT(dl_hit_test(&st, 100, 140).kind, DlHitNone);        // title text
    const DlRect b2 = DL_BUTTON2;
    POS_EXPECT_EQ_INT(dl_hit_test(&st, b2.x + 10, b2.y + 10).kind, DlHitNone);   // no second button
}

POS_TEST(hit_menu_every_row) {
    const DlHitState st = menu(6, false, false);
    for (int i = 0; i < DL_ROWS_PER_PAGE; i++) {
        const DlRect r = dl_menu_row(i);
        POS_EXPECT_EQ_INT(r.y, 200 + 136 * i);
        POS_EXPECT_EQ_INT(r.h, 136);
        const DlHit top = dl_hit_test(&st, 0, r.y);
        const DlHit bottom = dl_hit_test(&st, 683, r.y + r.h - 1);
        POS_EXPECT_EQ_INT(top.kind, DlHitRow);
        POS_EXPECT_EQ_INT(top.index, i);
        POS_EXPECT_EQ_INT(bottom.kind, DlHitRow);
        POS_EXPECT_EQ_INT(bottom.index, i);
    }
    POS_EXPECT_EQ_INT(dl_hit_test(&st, 300, 199).kind, DlHitNone);
    POS_EXPECT_EQ_INT(dl_hit_test(&st, 300, 1016).kind, DlHitNone);       // after row 5
    POS_EXPECT_EQ_INT(dl_hit_test(&st, 300, 1015).index, 5);
    POS_EXPECT_EQ_INT(dl_menu_row(6).h, 0);
    POS_EXPECT_EQ_INT(dl_menu_row(-1).h, 0);
}

POS_TEST(hit_menu_rows_limited_by_count) {
    const DlHitState st = menu(2, false, false);
    POS_EXPECT_EQ_INT(dl_hit_test(&st, 300, dl_menu_row(1).y).kind, DlHitRow);
    POS_EXPECT_EQ_INT(dl_hit_test(&st, 300, dl_menu_row(2).y).kind, DlHitNone);
    const DlHitState empty = menu(0, false, false);
    POS_EXPECT_EQ_INT(dl_hit_test(&empty, 300, 300).kind, DlHitNone);
}

POS_TEST(hit_menu_prev_next) {
    const DlHitState both = menu(6, true, true);
    POS_EXPECT_EQ_INT(edge_check(&both, DL_PREV_BUTTON, DlHitPrev, 0), 0);
    POS_EXPECT_EQ_INT(edge_check(&both, DL_NEXT_BUTTON, DlHitNext, 0), 0);
    POS_EXPECT_EQ_INT(dl_hit_test(&both, 342, 1120).kind, DlHitNone);     // page number
    const DlHitState none = menu(6, false, false);
    POS_EXPECT_EQ_INT(dl_hit_test(&none, 100, 1120).kind, DlHitNone);     // disabled
    POS_EXPECT_EQ_INT(dl_hit_test(&none, 550, 1120).kind, DlHitNone);
    const DlHitState first = menu(6, false, true);
    POS_EXPECT_EQ_INT(dl_hit_test(&first, 100, 1120).kind, DlHitNone);
    POS_EXPECT_EQ_INT(dl_hit_test(&first, 550, 1120).kind, DlHitNext);
}

POS_TEST(hit_notice_only_ok) {
    DlHitState st = menu(6, true, true);
    st.notice_open = true;
    POS_EXPECT_EQ_INT(edge_check(&st, DL_NOTICE_OK, DlHitNoticeOk, 0), 0);
    POS_EXPECT_EQ_INT(dl_hit_test(&st, 10, 10).kind, DlHitNone);
    POS_EXPECT_EQ_INT(dl_hit_test(&st, 550, 1120).kind, DlHitNone);
    POS_EXPECT_EQ_INT(dl_hit_test(&st, 300, 300).kind, DlHitNone);
    DlHitState h = home();
    h.notice_open = true;
    POS_EXPECT_EQ_INT(dl_hit_test(&h, 100, 1050).kind, DlHitNone);
    POS_EXPECT_EQ_INT(dl_hit_test(&h, 342, 300).kind, DlHitNone);
    const DlRect ok = DL_NOTICE_OK;
    POS_EXPECT_EQ_INT(dl_hit_test(&h, ok.x, ok.y).kind, DlHitNoticeOk);
}

POS_TEST(hit_notice_with_cancel) {
    DlHitState st = home();
    st.notice_open = true;
    st.notice_cancel = true;
    POS_EXPECT_EQ_INT(edge_check(&st, DL_NOTICE_CANCEL, DlHitNoticeCancel, 0), 0);
    POS_EXPECT_EQ_INT(edge_check(&st, DL_NOTICE_OK2, DlHitNoticeOk, 0), 0);
    POS_EXPECT_EQ_INT(dl_hit_test(&st, 342, 750).kind, DlHitNone);        // between the two
    const DlRect box = DL_NOTICE_BOX;
    const DlRect c = DL_NOTICE_CANCEL;
    const DlRect o = DL_NOTICE_OK2;
    POS_EXPECT(inside(c, box) && inside(o, box));
    POS_EXPECT_EQ_INT((c.x + o.x + o.w) / 2, DL_SCREEN_W / 2);            // the pair is centred
}

POS_TEST(layout_inside_screen_and_disjoint) {
    const DlRect box = DL_NOTICE_BOX;
    const DlRect ok = DL_NOTICE_OK;
    const DlRect body = DL_NOTICE_BODY;
    POS_EXPECT(ok.x >= box.x && ok.x + ok.w <= box.x + box.w);
    POS_EXPECT(ok.y >= body.y + body.h && ok.y + ok.h <= box.y + box.h);
    POS_EXPECT_EQ_INT(box.x + box.w / 2, DL_SCREEN_W / 2);
    POS_EXPECT_EQ_INT(ok.x + ok.w / 2, DL_SCREEN_W / 2);
    const DlRect last = dl_menu_row(5);
    POS_EXPECT(last.y + last.h <= DL_FOOTER_RULE_Y);
    const DlRect close = DL_CLOSE_BUTTON;
    POS_EXPECT(close.y + close.h <= DL_FRAME_RULE_Y);
    POS_EXPECT_EQ_INT(close.x + close.w, DL_SCREEN_W - DL_MARGIN);
    const DlRect b2 = DL_BUTTON2;
    POS_EXPECT_EQ_INT(close.x - (b2.x + b2.w), 16);
    POS_EXPECT_EQ_INT(b2.y, close.y);
    const DlRect clock = DL_CLOCK_AREA;
    POS_EXPECT(clock.y <= DL_TIME_Y && clock.y + clock.h >= DL_DATE_Y + DL_DATE_SIZE);
    POS_EXPECT(clock.y + clock.h <= DL_TILE_Y);
    POS_EXPECT(clock.y >= DL_BAR_H + DL_BAR_LINE);
    const DlRect row = DL_TILE_ROW_AREA;
    POS_EXPECT_EQ_INT(row.y + row.h, 1172);
    POS_EXPECT_EQ_INT(DL_SCREEN_H - (row.y + row.h), 44);
    POS_EXPECT(DL_SIDE_NOTCH_ECHO_X > DL_RIGHT);
    POS_EXPECT(DL_SIDE_NOTCH_X + DL_SIDE_NOTCH_W == DL_SCREEN_W);
    POS_EXPECT(DL_SIDE_NOTCH_Y + DL_SIDE_NOTCH_H / 2 < DL_SCREEN_H / 2);
    const DlRect prev = DL_PREV_BUTTON;
    POS_EXPECT(prev.y > DL_FOOTER_RULE_Y && prev.y + prev.h <= DL_SCREEN_H);
}

POS_TEST(tile_layout) {
    const int xs[DL_TILES] = { 36, 192, 348, 504 };
    const DlRect row = DL_TILE_ROW_AREA;
    POS_EXPECT_EQ_INT(row.y, 984);
    for (int i = 0; i < DL_TILES; i++) {
        const DlRect t = dl_tile_rect(i);
        POS_EXPECT_EQ_INT(t.x, xs[i]);
        POS_EXPECT_EQ_INT(t.y, 984);
        POS_EXPECT_EQ_INT(t.w, 144);
        POS_EXPECT_EQ_INT(t.h, 188);
        POS_EXPECT(inside(t, row));
        const DlRect icon = dl_tile_icon(i);
        POS_EXPECT_EQ_INT(icon.x, xs[i] + 44);              // (144 - 56) / 2
        POS_EXPECT_EQ_INT(icon.y, 1008);                    // +24
        POS_EXPECT_EQ_INT(icon.w, 56);
        const DlRect v = dl_tile_value_box(i);
        const DlRect l = dl_tile_label_box(i);
        POS_EXPECT_EQ_INT(v.y, 1082);                       // +98
        POS_EXPECT_EQ_INT(v.h, 26);
        POS_EXPECT_EQ_INT(v.x, xs[i] + 6);
        POS_EXPECT_EQ_INT(v.w, 132);
        POS_EXPECT_EQ_INT(l.y, 1128);                       // +144
        POS_EXPECT_EQ_INT(l.h, 22);
        POS_EXPECT(l.y + l.h <= t.y + t.h - DL_TILE_LINE);
        POS_EXPECT(icon.y + icon.h <= v.y);
    }
    POS_EXPECT_EQ_INT(dl_tile_rect(3).x + 144, DL_SCREEN_W - DL_MARGIN);
    POS_EXPECT_EQ_INT(dl_tile_rect(1).x - (dl_tile_rect(0).x + 144), 12);
    POS_EXPECT_EQ_INT(dl_tile_rect(4).w, 0);
    POS_EXPECT_EQ_INT(dl_tile_icon(-1).w, 0);
    POS_EXPECT_EQ_INT(dl_tile_value_box(4).w, 0);
}

POS_TEST(bar_battery_geometry) {
    const DlBarBattery b = dl_bar_battery(39, true, 87);
    POS_EXPECT(same(b.text, (DlRect){ 609, 0, 39, 72 }));    // right-aligned at 648
    POS_EXPECT(same(b.body, (DlRect){ 555, 26, 40, 20 }));   // 10 px left of the text, tip included
    POS_EXPECT(same(b.tip, (DlRect){ 595, 32, 4, 8 }));
    POS_EXPECT_EQ_INT(b.tip.x + b.tip.w + DL_BAR_BATT_TEXT_GAP, b.text.x);
    // 3 px outline + 3 px gap: inner 28 x 8.
    POS_EXPECT(same(b.fill, (DlRect){ 561, 32, 24, 8 }));    // 87 % of 28, rounded
    POS_EXPECT_EQ_INT(dl_bar_battery(39, true, 100).fill.w, 28);
    POS_EXPECT_EQ_INT(dl_bar_battery(39, true, 0).fill.w, 0);
    POS_EXPECT_EQ_INT(dl_bar_battery(39, false, 87).fill.w, 0);
    POS_EXPECT(inside(b.body, DL_BAR_AREA));
    POS_EXPECT_EQ_INT(dl_wifi_arcs(0), 3);
    POS_EXPECT_EQ_INT(dl_wifi_arcs(-55), 3);
    POS_EXPECT_EQ_INT(dl_wifi_arcs(-68), 2);
    POS_EXPECT_EQ_INT(dl_wifi_arcs(-85), 1);
    char t[16];
    dl_bar_battery_text(t, sizeof t, true, 87, false);
    EXPECT_STR(t, "87%");
    dl_bar_battery_text(t, sizeof t, true, 87, true);
    EXPECT_STR(t, "87%+");
    dl_bar_battery_text(t, sizeof t, true, 130, false);
    EXPECT_STR(t, "100%");
    dl_bar_battery_text(t, sizeof t, false, 50, true);
    EXPECT_STR(t, "—%");
}

POS_TEST(signal_icon_geometry) {
    const DlRect sm = dl_scan_row_signal(0);                  // { 612, 250, 36, 36 }
    POS_EXPECT(same(sm, (DlRect){ 612, 250, 36, 36 }));
    const DlSignalIcon t = dl_signal_icon(sm, true);
    POS_EXPECT(same(t.bars[0], (DlRect){ 615, 272, 5, 9 }));
    POS_EXPECT(same(t.bars[3], (DlRect){ 639, 254, 5, 27 }));
    for (int i = 0; i < 4; i++) POS_EXPECT(inside(t.bars[i], sm));
}

POS_TEST(sd_icon_geometry) {
    const DlRect area = dl_tile_icon(DlTileTf);               // { 392, 1008, 56, 56 }
    const DlSdIcon s = dl_sd_icon(area);
    POS_EXPECT(same(s.box, (DlRect){ 399, 1010, 42, 51 }));
    for (int i = 0; i < 5; i++) {
        const DlLine a = s.edges[i];
        const DlLine b = s.edges[(i + 1) % 5];
        POS_EXPECT(a.x1 == b.x0 && a.y1 == b.y0);
    }
    for (int i = 0; i < 4; i++) {
        POS_EXPECT(same(s.fingers[i], (DlRect){ 405 + 6 * i, 1018, 3, 10 }));
        POS_EXPECT(s.fingers[i].x + s.fingers[i].w <= 441 - 13);
    }
    POS_EXPECT(line_is(s.slash, 394, 1062, 446, 1010));
}

POS_TEST(apps_icon_geometry) {
    const DlRect area = dl_tile_icon(DlTileApps);             // { 548, 1008, 56, 56 }
    POS_EXPECT(same(dl_apps_icon_cell(area, 0), (DlRect){ 550, 1010, 22, 22 }));
    POS_EXPECT(same(dl_apps_icon_cell(area, 1), (DlRect){ 580, 1010, 22, 22 }));
    POS_EXPECT(same(dl_apps_icon_cell(area, 2), (DlRect){ 550, 1040, 22, 22 }));
    const DlRect last = dl_apps_icon_cell(area, 3);
    POS_EXPECT(same(last, (DlRect){ 580, 1040, 22, 22 }));
    POS_EXPECT(inside(last, area));
    POS_EXPECT_EQ_INT(dl_apps_icon_cell(area, 4).w, 0);
    POS_EXPECT_EQ_INT(dl_apps_icon_cell(area, -1).w, 0);
}

POS_TEST(boot_progress_bar) {
    const DlRect r1 = dl_boot_bar_fill(1);
    const DlRect r5 = dl_boot_bar_fill(5);
    POS_EXPECT_EQ_INT(r1.x, DL_BOOT_BAR_X + DL_BOOT_BAR_INSET);
    POS_EXPECT_EQ_INT(r1.y, DL_BOOT_BAR_Y + DL_BOOT_BAR_INSET);
    POS_EXPECT_EQ_INT(r1.h, DL_BOOT_BAR_H - 2 * DL_BOOT_BAR_INSET);
    POS_EXPECT(r1.w > 0 && r5.w == DL_BOOT_BAR_W - 2 * DL_BOOT_BAR_INSET);
    for (int st = 1; st < 5; st++) {
        POS_EXPECT(dl_boot_bar_fill(st + 1).w > dl_boot_bar_fill(st).w);
    }
    POS_EXPECT_EQ_INT(dl_boot_bar_fill(0).w, 0);
    POS_EXPECT_EQ_INT(dl_boot_bar_fill(6).w, 0);
    const DlRect wbox = dl_bar_wifi(90);
    POS_EXPECT(inside(wbox, DL_BAR_AREA));
    POS_EXPECT_EQ_INT(wbox.x, DL_BAR_SIDE + 90 + DL_BAR_WIFI_GAP);
}

POS_TEST(row_icon) {
    const DlRect icon = dl_menu_row_icon(0);
    POS_EXPECT_EQ_INT(icon.x, 36);
    POS_EXPECT_EQ_INT(icon.y, 220);
    POS_EXPECT_EQ_INT(icon.w, 96);
    POS_EXPECT_EQ_INT(dl_menu_row_icon(7).w, 0);
}

/* ---- press ---- */

POS_TEST(press_same_target_is_tap) {
    DlPress p;
    dl_press_reset(&p);
    DlHit out = { DlHitNone, 0 };
    dl_press_down(&p, (DlHit){ DlHitRow, 3 });
    POS_EXPECT(dl_press_up(&p, (DlHit){ DlHitRow, 3 }, &out));
    POS_EXPECT_EQ_INT(out.kind, DlHitRow);
    POS_EXPECT_EQ_INT(out.index, 3);
    POS_EXPECT(!dl_press_up(&p, (DlHit){ DlHitRow, 3 }, &out));   // no second up
}

POS_TEST(press_moved_off_is_cancelled) {
    DlPress p;
    dl_press_reset(&p);
    DlHit out;
    dl_press_down(&p, (DlHit){ DlHitRow, 3 });
    POS_EXPECT(!dl_press_up(&p, (DlHit){ DlHitRow, 4 }, &out));
    dl_press_down(&p, (DlHit){ DlHitClose, 0 });
    POS_EXPECT(!dl_press_up(&p, (DlHit){ DlHitNone, 0 }, &out));
    dl_press_down(&p, (DlHit){ DlHitNone, 0 });
    POS_EXPECT(!dl_press_up(&p, (DlHit){ DlHitNone, 0 }, &out));
    POS_EXPECT(!dl_press_up(&p, (DlHit){ DlHitNext, 0 }, &out));  // up without down
}

/* ---- paging ---- */

POS_TEST(paging_zero) {
    POS_EXPECT_EQ_INT(dl_page_count(0), 1);
    POS_EXPECT_EQ_INT(dl_page_rows(0, 0), 0);
    POS_EXPECT(!dl_page_has_prev(0, 0));
    POS_EXPECT(!dl_page_has_next(0, 0));
    POS_EXPECT_EQ_INT(dl_page_clamp(3, 0), 0);
    char b[16];
    dl_format_page(b, sizeof b, 0, 0);
    EXPECT_STR(b, "1 / 1");
}

POS_TEST(paging_one) {
    POS_EXPECT_EQ_INT(dl_page_count(1), 1);
    POS_EXPECT_EQ_INT(dl_page_rows(0, 1), 1);
    POS_EXPECT_EQ_INT(dl_page_rows(1, 1), 0);
    POS_EXPECT(!dl_page_has_prev(0, 1));
    POS_EXPECT(!dl_page_has_next(0, 1));
}

POS_TEST(paging_six) {
    POS_EXPECT_EQ_INT(dl_page_count(6), 1);
    POS_EXPECT_EQ_INT(dl_page_rows(0, 6), 6);
    POS_EXPECT(!dl_page_has_next(0, 6));
    POS_EXPECT_EQ_INT(dl_page_clamp(1, 6), 0);
}

POS_TEST(paging_seven) {
    POS_EXPECT_EQ_INT(dl_page_count(7), 2);
    POS_EXPECT_EQ_INT(dl_page_rows(0, 7), 6);
    POS_EXPECT_EQ_INT(dl_page_rows(1, 7), 1);
    POS_EXPECT_EQ_INT(dl_page_first(1), 6);
    POS_EXPECT(dl_page_has_next(0, 7));
    POS_EXPECT(!dl_page_has_prev(0, 7));
    POS_EXPECT(dl_page_has_prev(1, 7));
    POS_EXPECT(!dl_page_has_next(1, 7));
    char b[16];
    dl_format_page(b, sizeof b, 1, 7);
    EXPECT_STR(b, "2 / 2");
}

POS_TEST(paging_sixty_four) {
    POS_EXPECT_EQ_INT(dl_page_count(64), 11);
    POS_EXPECT_EQ_INT(dl_page_rows(10, 64), 4);
    POS_EXPECT_EQ_INT(dl_page_first(10), 60);
    POS_EXPECT_EQ_INT(dl_page_rows(9, 64), 6);
    POS_EXPECT(dl_page_has_next(9, 64));
    POS_EXPECT(!dl_page_has_next(10, 64));
    POS_EXPECT_EQ_INT(dl_page_clamp(11, 64), 10);
    POS_EXPECT_EQ_INT(dl_page_clamp(-1, 64), 0);
    int total = 0;
    for (int p = 0; p < dl_page_count(64); p++) total += dl_page_rows(p, 64);
    POS_EXPECT_EQ_INT(total, 64);
    char b[16];
    dl_format_page(b, sizeof b, 10, 64);
    EXPECT_STR(b, "11 / 11");
}

POS_TEST(paging_list_shrinks) {
    // Card swapped while on page 3: clamp to the last page of the new list.
    POS_EXPECT_EQ_INT(dl_page_clamp(3, 7), 1);
    POS_EXPECT_EQ_INT(dl_page_rows(3, 7), 0);
    POS_EXPECT(dl_page_has_prev(3, 7));
    POS_EXPECT(!dl_page_has_next(3, 7));
}

/* ---- date and time ---- */

POS_TEST(date_spec_example) {
    DlDateTime dt;
    dl_datetime_from_unix(1797343500u, &dt);   // 2026-12-15 14:05, a Tuesday
    POS_EXPECT_EQ_INT(dt.year, 2026);
    POS_EXPECT_EQ_INT(dt.month, 12);
    POS_EXPECT_EQ_INT(dt.day, 15);
    POS_EXPECT_EQ_INT(dt.hour, 14);
    POS_EXPECT_EQ_INT(dt.minute, 5);
    POS_EXPECT_EQ_INT(dt.weekday, 2);
    char b[48];
    dl_format_date(b, sizeof b, &dt);
    EXPECT_STR(b, "12月15日 星期二");
    dl_format_time(b, sizeof b, &dt);
    EXPECT_STR(b, "14:05");
}

POS_TEST(date_leap_and_edges) {
    DlDateTime dt;
    char b[48];
    dl_datetime_from_unix(951868740u, &dt);    // 2000-02-29 23:59 Tue
    dl_format_date(b, sizeof b, &dt);
    EXPECT_STR(b, "2月29日 星期二");
    dl_format_time(b, sizeof b, &dt);
    EXPECT_STR(b, "23:59");
    dl_datetime_from_unix(1709251200u, &dt);   // 2024-03-01 00:00 Fri
    dl_format_date(b, sizeof b, &dt);
    EXPECT_STR(b, "3月1日 星期五");
    dl_format_time(b, sizeof b, &dt);
    EXPECT_STR(b, "00:00");
    dl_datetime_from_unix(0u, &dt);            // 1970-01-01 Thu
    POS_EXPECT_EQ_INT(dt.year, 1970);
    dl_format_date(b, sizeof b, &dt);
    EXPECT_STR(b, "1月1日 星期四");
    dl_datetime_from_unix(4294967280u, &dt);   // 2106-02-07 06:28 Sun
    POS_EXPECT_EQ_INT(dt.year, 2106);
    dl_format_date(b, sizeof b, &dt);
    EXPECT_STR(b, "2月7日 星期日");
    dl_format_time(b, sizeof b, &dt);
    EXPECT_STR(b, "06:28");
}

POS_TEST(date_every_day_of_2024_is_consistent) {
    // Walk a leap year day by day: day increments, month rolls over, weekday cycles.
    DlDateTime prev;
    dl_datetime_from_unix(1704067200u, &prev);  // 2024-01-01 Mon
    POS_EXPECT_EQ_INT(prev.weekday, 1);
    int days = 1;
    for (uint32_t t = 1704067200u + 86400u; ; t += 86400u) {
        DlDateTime dt;
        dl_datetime_from_unix(t, &dt);
        if (dt.year != 2024) break;
        days++;
        POS_EXPECT_EQ_INT(dt.weekday, (prev.weekday + 1) % 7);
        if (dt.month == prev.month) {
            POS_EXPECT_EQ_INT(dt.day, prev.day + 1);
        } else {
            POS_EXPECT_EQ_INT(dt.month, prev.month + 1);
            POS_EXPECT_EQ_INT(dt.day, 1);
        }
        prev = dt;
    }
    POS_EXPECT_EQ_INT(days, 366);
}

/* ---- capacity and status ---- */

POS_TEST(capacity_format) {
    char b[32];
    dl_format_free(b, sizeof b, 0);
    EXPECT_STR(b, "0 MB");
    dl_format_free(b, sizeof b, 850ull << 20);
    EXPECT_STR(b, "850 MB");
    dl_format_free(b, sizeof b, (1023ull << 20) + (1ull << 19) - 1);  // rounds to 1023 MB
    EXPECT_STR(b, "1023 MB");
    dl_format_free(b, sizeof b, (1023ull << 20) + (1ull << 19));      // rounds to 1024 MB: GB
    EXPECT_STR(b, "1.0 GB");
    dl_format_free(b, sizeof b, (1ull << 30) - 1);
    EXPECT_STR(b, "1.0 GB");
    dl_format_free(b, sizeof b, 1ull << 30);
    EXPECT_STR(b, "1.0 GB");
    dl_format_free(b, sizeof b, 64000000000ull);       // a "64 GB" card
    EXPECT_STR(b, "59.6 GB");
    dl_format_free(b, sizeof b, (2ull << 30) - (1ull << 20));   // 1.999 GiB rounds up
    EXPECT_STR(b, "2.0 GB");
    dl_format_free(b, sizeof b, 1000ull << 30);
    EXPECT_STR(b, "1000.0 GB");
    char tiny[6];
    dl_format_free(tiny, sizeof tiny, 64000000000ull); // truncated, still terminated
    POS_EXPECT_EQ_INT(strlen(tiny), 5);
}

POS_TEST(card_state) {
    POS_EXPECT_EQ_INT(dl_card_state(false, false, false), DlCardNone);
    POS_EXPECT_EQ_INT(dl_card_state(true, false, true), DlCardBadFormat);
    POS_EXPECT_EQ_INT(dl_card_state(true, false, false), DlCardError);
    POS_EXPECT_EQ_INT(dl_card_state(true, true, false), DlCardOk);
}

POS_TEST(tile_tf_texts) {
    DlTileText t;
    dl_tile_tf(&t, DlCardOk, 64000000000ull);
    EXPECT_STR(t.value, "59.6 GB");
    EXPECT_STR(t.label, "TF 卡");
    POS_EXPECT(!t.slash);
    dl_tile_tf(&t, DlCardOk, 850ull << 20);
    EXPECT_STR(t.value, "850 MB");
    dl_tile_tf(&t, DlCardNone, 0);
    EXPECT_STR(t.value, "无卡");
    EXPECT_STR(t.label, "TF 卡");
    POS_EXPECT(t.slash);
    dl_tile_tf(&t, DlCardBadFormat, 0);
    EXPECT_STR(t.value, "格式不符");
    EXPECT_STR(t.label, "TF 卡");
    POS_EXPECT(!t.slash);
    dl_tile_tf(&t, DlCardError, 0);
    EXPECT_STR(t.value, "无法读取");
    POS_EXPECT(!t.slash);
}

POS_TEST(tile_settings_texts) {
    DlTileText t;
    dl_tile_settings(&t, true);
    EXPECT_STR(t.value, "设置");
    EXPECT_STR(t.label, "系统正常");
    dl_tile_settings(&t, false);
    EXPECT_STR(t.value, "设置");
    EXPECT_STR(t.label, "系统异常");
    dl_tile_net(&t, false, false);
    EXPECT_STR(t.value, "不可用");
    EXPECT_STR(t.label, "网络");
    // Settled state only: a background scan / connect / sync never changes the tile.
    dl_tile_net(&t, true, true);
    EXPECT_STR(t.value, "已连接");
    dl_tile_net(&t, true, false);
    EXPECT_STR(t.value, "未连接");
    POS_EXPECT_EQ_INT(dl_battery_fill(0, 32), 0);
    POS_EXPECT_EQ_INT(dl_battery_fill(100, 32), 32);
    POS_EXPECT_EQ_INT(dl_battery_fill(50, 32), 16);
    POS_EXPECT_EQ_INT(dl_battery_fill(87, 32), 28);
    POS_EXPECT_EQ_INT(dl_battery_fill(1, 32), 0);
    POS_EXPECT_EQ_INT(dl_battery_fill(-5, 32), 0);
    POS_EXPECT_EQ_INT(dl_battery_fill(150, 32), 32);
}

POS_TEST(tile_apps_texts_and_title) {
    DlTileText t;
    dl_tile_apps(&t, true, 5);
    EXPECT_STR(t.value, "5");
    EXPECT_STR(t.label, "应用");
    dl_tile_apps(&t, true, 0);
    EXPECT_STR(t.value, "0");
    dl_tile_apps(&t, false, 5);
    EXPECT_STR(t.value, "—");
    EXPECT_STR(t.label, "应用");
    char b[32];
    dl_format_menu_title(b, sizeof b, 3);
    EXPECT_STR(b, "应用 (3)");
}

POS_TEST(default_icon_geometry) {
    const DlRect area = dl_menu_row_icon(0);                 // { 36, 220, 96, 96 }
    const DlDefaultIcon d = dl_default_icon(area);
    POS_EXPECT(same(d.outer, (DlRect){ 44, 228, 80, 80 }));  // +8, 80 x 80
    POS_EXPECT(same(d.window, (DlRect){ 58, 250, 52, 40 })); // +22, +30
    POS_EXPECT(same(d.title, (DlRect){ 58, 250, 52, 10 }));
    POS_EXPECT(same(d.lines[0], (DlRect){ 66, 268, 32, 4 })); // 8 in, 8 below the bar
    POS_EXPECT(same(d.lines[1], (DlRect){ 66, 278, 22, 4 })); // 10 further down
    POS_EXPECT_EQ_INT(DL_DEFAULT_ICON_RADIUS, 18);
    POS_EXPECT_EQ_INT(DL_DEFAULT_ICON_LINE, 4);
    // Window centred across the icon area, inside the outer square's outline.
    POS_EXPECT_EQ_INT(d.window.x + d.window.w / 2, area.x + area.w / 2);
    const DlRect outer_in = { d.outer.x + 4, d.outer.y + 4, d.outer.w - 8, d.outer.h - 8 };
    POS_EXPECT(inside(d.window, outer_in));
    // Both lines inside the window's outline, below the title bar.
    const DlRect win_in = { d.window.x + 4, d.title.y + d.title.h, d.window.w - 8, d.window.h - 4 - d.title.h };
    POS_EXPECT(inside(d.lines[0], win_in));
    POS_EXPECT(inside(d.lines[1], win_in));
    POS_EXPECT(inside(d.outer, area));
    // Same shape anywhere: only offsets move.
    const DlDefaultIcon e = dl_default_icon((DlRect){ 0, 0, 96, 96 });
    POS_EXPECT(same(e.lines[1], (DlRect){ 30, 58, 22, 4 }));
}

static const PosTestCase k_hit[] = {
    POS_CASE(hit_home_tiles_edges),       POS_CASE(hit_home_clock_and_elsewhere),
    POS_CASE(hit_menu_status_bar),        POS_CASE(hit_menu_close_button),
    POS_CASE(hit_menu_every_row),         POS_CASE(hit_menu_rows_limited_by_count),
    POS_CASE(hit_menu_prev_next),         POS_CASE(hit_notice_only_ok),
    POS_CASE(hit_notice_with_cancel),     POS_CASE(layout_inside_screen_and_disjoint),
    POS_CASE(boot_progress_bar),          POS_CASE(row_icon),
    POS_CASE(tile_layout),                POS_CASE(bar_battery_geometry),
    POS_CASE(signal_icon_geometry),
    POS_CASE(sd_icon_geometry),           POS_CASE(apps_icon_geometry),
    POS_CASE(press_same_target_is_tap),   POS_CASE(press_moved_off_is_cancelled),
};
static const PosTestCase k_paging[] = {
    POS_CASE(paging_zero),  POS_CASE(paging_one),        POS_CASE(paging_six),
    POS_CASE(paging_seven), POS_CASE(paging_sixty_four), POS_CASE(paging_list_shrinks),
};
static const PosTestCase k_format[] = {
    POS_CASE(date_spec_example), POS_CASE(date_leap_and_edges),
    POS_CASE(date_every_day_of_2024_is_consistent), POS_CASE(capacity_format),
    POS_CASE(card_state),        POS_CASE(tile_tf_texts),
    POS_CASE(tile_settings_texts), POS_CASE(tile_apps_texts_and_title), POS_CASE(default_icon_geometry),
};

const PosTestSuite desktop_suite_hit = POS_SUITE("hit", k_hit);
const PosTestSuite desktop_suite_paging = POS_SUITE("paging", k_paging);
const PosTestSuite desktop_suite_format = POS_SUITE("format", k_format);
