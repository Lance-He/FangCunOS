/*
 * The sub-page frame shared by all sub-pages: title, styled buttons, footer,
 * info rows with accent bars, vector chevron, and Fast pressed feedback.
 */
#include <stdio.h>

#include "desktop_internal.h"

static void draw_styled_rect_button(PosCanvas* c, DlRect r, int radius, int text_size, const char* label,
                                    FrameBtnStyle style, bool enabled) {
    if (!enabled) {
        pos_canvas_round_rect(c, r.x, r.y, r.w, r.h, radius, 2, DL_BUTTON_OFF_GRAY);
        desktop_text_box(c, r, text_size, PosFontBold, DL_BUTTON_OFF_GRAY, PosAlignCenter, label);
        return;
    }
    switch (style) {
    case FrameBtnPrimary:
        pos_canvas_round_rect(c, r.x, r.y, r.w, r.h, radius, 0, POS_GRAY_BLACK);
        desktop_text_box(c, r, text_size, PosFontBold, POS_GRAY_WHITE, PosAlignCenter, label);
        break;
    case FrameBtnDestructive:
        pos_canvas_round_rect(c, r.x, r.y, r.w, r.h, radius, 2, 6);
        desktop_text_box(c, r, text_size, PosFontBold, 3, PosAlignCenter, label);
        break;
    case FrameBtnSecondary:
    default:
        pos_canvas_round_rect(c, r.x, r.y, r.w, r.h, radius, DL_BUTTON_LINE, POS_GRAY_BLACK);
        desktop_text_box(c, r, text_size, PosFontBold, POS_GRAY_BLACK, PosAlignCenter, label);
        break;
    }
}

void frame_button_styled(PosCanvas* c, DlRect r, const char* label, FrameBtnStyle style, bool enabled) {
    draw_styled_rect_button(c, r, DL_BUTTON_RADIUS, DL_BUTTON_TEXT_SIZE, label, style, enabled);
}

void frame_button(PosCanvas* c, DlRect r, const char* label, bool enabled) {
    frame_button_styled(c, r, label, FrameBtnSecondary, enabled);
}

void frame_big_button_styled(PosCanvas* c, DlRect r, const char* label, FrameBtnStyle style, bool enabled) {
    draw_styled_rect_button(c, r, DL_BIG_RADIUS, DL_BIG_TEXT_SIZE, label, style, enabled);
}

void frame_big_button(PosCanvas* c, DlRect r, const char* label, bool enabled) {
    frame_big_button_styled(c, r, label, FrameBtnSecondary, enabled);
}

void frame_draw(PosCanvas* c, const char* title, const char* button2, bool button2_on, const char* close_label) {
    desktop_text_box(c, dl_title_box(button2 != NULL), DL_TITLE_SIZE, PosFontBold, POS_GRAY_BLACK, PosAlignLeft,
                     title);
    if (button2 != NULL) frame_button(c, DL_BUTTON2, button2, button2_on);
    frame_button(c, DL_CLOSE_BUTTON, close_label, true);
    pos_canvas_fill_rect(c, 0, DL_FRAME_RULE_Y, DL_SCREEN_W, DL_FRAME_RULE_H, POS_GRAY_BLACK);
}

void frame_footer(PosCanvas* c, int page, int pages) {
    if (pages <= 1) return;
    pos_canvas_fill_rect(c, 0, DL_FOOTER_RULE_Y, DL_SCREEN_W, DL_FOOTER_RULE_H, POS_GRAY_BLACK);
    const DlRect prev = DL_PREV_BUTTON;
    const DlRect next = DL_NEXT_BUTTON;
    frame_button(c, prev, "上一页", page > 0);
    frame_button(c, next, "下一页", page < pages - 1);
    char text[16];
    dl_format_pages(text, sizeof text, page, pages);
    desktop_text_box(c, (DlRect){ prev.x + prev.w, prev.y, next.x - prev.x - prev.w, prev.h }, DL_PAGE_TEXT_SIZE,
                     PosFontRegular, POS_GRAY_BLACK, PosAlignCenter, text);
}

void frame_info_row_rect(PosCanvas* c, DlRect r, const char* label, const char* value) {
    const int label_w = pos_text_width(DL_INFO_TEXT_SIZE, PosFontRegular, label);
    desktop_text_box(c, (DlRect){ r.x, r.y, label_w, r.h }, DL_INFO_TEXT_SIZE, PosFontRegular, DL_INFO_LABEL_GRAY,
                     PosAlignLeft, label);
    const int value_x = r.x + label_w + DL_INFO_VALUE_GAP;
    desktop_text_box(c, (DlRect){ value_x, r.y, r.x + r.w - value_x, r.h }, DL_INFO_TEXT_SIZE, PosFontRegular,
                     POS_GRAY_BLACK, PosAlignRight, value);
}

void frame_info_group_rect(PosCanvas* c, DlRect r, const char* title) {
    const int bar_h = 24;
    const int bar_y = r.y + (r.h - DL_INFO_GROUP_RULE_H - bar_h) / 2;
    pos_canvas_round_rect(c, r.x, bar_y, 5, bar_h, 2, 0, POS_GRAY_BLACK);
    desktop_text_box(c, (DlRect){ r.x + 14, r.y, r.w - 14, r.h - DL_INFO_GROUP_RULE_H }, DL_INFO_GROUP_SIZE,
                     PosFontBold, POS_GRAY_BLACK, PosAlignLeft, title);
    pos_canvas_fill_rect(c, r.x, r.y + r.h - DL_INFO_GROUP_RULE_H - 4, r.w, DL_INFO_GROUP_RULE_H,
                         DL_INFO_GROUP_RULE_GRAY);
}

void frame_info_row(PosCanvas* c, int row, const char* label, const char* value) {
    frame_info_row_rect(c, dl_info_row(row), label, value);
}

void frame_info_group(PosCanvas* c, int row, const char* title) {
    frame_info_group_rect(c, dl_info_row(row), title);
}

void frame_message(PosCanvas* c, int y, const char* msg, const char* hint) {
    const int msg_y = y - (hint != NULL ? 50 : DL_EMPTY_SIZE / 2);
    desktop_text_box(c, (DlRect){ DL_MARGIN, msg_y, DL_SCREEN_W - 2 * DL_MARGIN, DL_EMPTY_SIZE }, DL_EMPTY_SIZE,
                     PosFontRegular, POS_GRAY_BLACK, PosAlignCenter, msg);
    if (hint != NULL) {
        desktop_text_box(c, (DlRect){ DL_MARGIN, msg_y + 64, DL_SCREEN_W - 2 * DL_MARGIN, DL_EMPTY_HINT_SIZE },
                         DL_EMPTY_HINT_SIZE, PosFontRegular, DL_EMPTY_HINT_GRAY, PosAlignCenter, hint);
    }
}

void frame_card_empty(DlCardState card, const char** msg, const char** hint) {
    *msg = "没有找到应用";
    *hint = NULL;
    switch (card) {
    case DlCardNone: *msg = "未插入 TF 卡"; break;
    case DlCardBadFormat: *msg = "TF 卡需要 FAT32 格式"; break;
    case DlCardError: *msg = "无法读取 TF 卡"; break;
    case DlCardOk: *hint = "把应用放到 TF 卡的 /PicoOS/apps/ 目录"; break;
    }
}

void frame_feedback(DlRect r) {
    PosCanvas* c = pos_gui_desktop_canvas();
    pos_canvas_invert_rect(c, r.x, r.y, r.w, r.h);
    for (int y = r.y; y < r.y + r.h; y++) {
        for (int x = r.x; x < r.x + r.w; x++) {
            const uint8_t g = pos_canvas_get_pixel(c, x, y);
            if (g != POS_GRAY_BLACK && g != POS_GRAY_WHITE) {
                pos_canvas_pixel(c, x, y, g < 8 ? POS_GRAY_BLACK : POS_GRAY_WHITE);
            }
        }
    }
    desktop_present(PosRefreshFast, &r);
}

void frame_triangle(PosCanvas* c, DlRect r, bool up) {
    for (int i = 0; i < r.h; i++) {
        const int w = r.w * (i + 1) / r.h;
        const int y = up ? r.y + i : r.y + r.h - 1 - i;
        pos_canvas_fill_rect(c, r.x + (r.w - w) / 2, y, w, 1, POS_GRAY_BLACK);
    }
}

void frame_chevron(PosCanvas* c, int x, int y, uint8_t gray) {
    pos_canvas_line(c, x, y, x + 11, y + 11, 3, gray);
    pos_canvas_line(c, x + 11, y + 11, x, y + 22, 3, gray);
}
