/*
 * M4 PicoLink on the desktop (docs/03_design/M4_PicoLink_设计.md §4.4):
 *   - settings -> "电脑连接": on / off switch (PosSettingLink), this device's
 *     address, the number of paired computers and "取消全部配对" (confirmed first);
 *   - the prompt box asked for by pos_link (pos_link_prompt_*): the pairing code
 *     with "取消", or the update confirmation with "取消" / "升级". It is drawn over
 *     any page and any notice; the left key and the middle key cancel it.
 * The update progress page itself is the system's (pos_services/pos_ota.c).
 */
#include <stdio.h>
#include <string.h>

#include "desktop_internal.h"
#include "pos_link.h"
#include "pos_log.h"

/* ---- "电脑连接" page ---- */

static void address_text(char* out, size_t size) {
    PosLinkStatus st;
    pos_link_status(&st);
    PosNetStatus net;
    pos_net_status(&net);
    dl_link_address(out, size, pos_setting_get(PosSettingLink) != 0u, st.running, net.connected, st.ip,
                    (unsigned)st.port);
}

static int paired_count(void) {
    PosLinkStatus st;
    pos_link_status(&st);
    return st.paired_hosts;
}

void desktop_link_signature(char* out, size_t size) {
    char addr[48];
    address_text(addr, sizeof addr);
    snprintf(out, size, "link=%u|%s|%d", (unsigned)pos_setting_get(PosSettingLink), addr, paired_count());
}

uint8_t desktop_link_buttons(void) { return paired_count() > 0 ? 1u : 0u; }

static void row_texts(PosCanvas* c, DlRect row, const char* title, const char* sub, int text_w) {
    desktop_text_box(c, (DlRect){ DL_MARGIN, row.y + 32, text_w, DL_ROW_NAME_SIZE }, DL_ROW_NAME_SIZE, PosFontBold,
                     POS_GRAY_BLACK, PosAlignLeft, title);
    desktop_text_box(c, (DlRect){ DL_MARGIN, row.y + 84, text_w, DL_ROW_SUB_SIZE }, DL_ROW_SUB_SIZE, PosFontRegular,
                     DL_ROW_SUB_GRAY, PosAlignLeft, sub);
}

void desktop_link_draw(Desktop* d, PosCanvas* c) {
    (void)d;
    frame_draw(c, "电脑连接", NULL, false, "返回");
    const bool on = pos_setting_get(PosSettingLink) != 0u;
    char addr[48];
    address_text(addr, sizeof addr);
    const int paired = paired_count();
    char paired_text[24];
    dl_link_paired(paired_text, sizeof paired_text, paired);

    const int full_w = DL_SCREEN_W - 2 * DL_MARGIN;
    const DlRect r0 = dl_settings_row(DlLinkSwitch);
    row_texts(c, r0, "电脑连接", on ? "同一网络里的电脑可以连接本机" : "已关闭", DL_RIGHT - DL_SWITCH_W - 24 - DL_MARGIN);
    desktop_draw_switch(c, r0, on);
    const DlRect r1 = dl_settings_row(DlLinkAddress);
    row_texts(c, r1, "本机地址", addr, full_w);
    const DlRect r2 = dl_settings_row(DlLinkPaired);
    row_texts(c, r2, "已配对的电脑", paired_text, full_w);
    for (int i = 0; i < DL_LINK_ROWS - 1; i++) {
        const DlRect row = dl_settings_row(i);
        pos_canvas_fill_rect(c, DL_MARGIN, row.y + row.h - DL_ROW_RULE_H, full_w, DL_ROW_RULE_H, DL_ROW_RULE_GRAY);
    }
    frame_big_button_styled(c, dl_big_button(DlViewLink, 0), "取消全部配对", FrameBtnDestructive, paired > 0);
    desktop_text_box(c, (DlRect){ DL_MARGIN, DL_LINK_HINT_Y, full_w, DL_LOCK_HINT_SIZE + 8 }, DL_LOCK_HINT_SIZE,
                     PosFontRegular, 4, PosAlignLeft, "配对和升级都要在本机上确认");
}

void desktop_link_tap_row(Desktop* d, int slot) {
    if (slot != DlLinkSwitch) return;  // the other rows only show
    const DlRect row = dl_settings_row(slot);
    frame_feedback((DlRect){ row.x, row.y, row.w, row.h - DL_ROW_RULE_H });
    const esp_err_t err = pos_setting_set(PosSettingLink, pos_setting_get(PosSettingLink) != 0u ? 0u : 1u);
    if (err != ESP_OK) {
        POS_LOGW(DESKTOP_TAG, "link setting save failed: %d", (int)err);
        desktop_notice_show(d, "提示", "保存失败，重启后可能恢复原值");
        return;
    }
    desktop_redraw_page(d);
}

void desktop_link_tap_button(Desktop* d, int i) {
    if (i != 0 || paired_count() <= 0) return;
    desktop_confirm_show(d, "取消全部配对", "所有电脑都要重新配对才能连接本机", NoticeActUnpair);
}

void desktop_link_unpair(Desktop* d) {
    const esp_err_t err = pos_link_unpair_all();
    if (err != ESP_OK) {
        POS_LOGW(DESKTOP_TAG, "unpair all failed: %d", (int)err);
        desktop_notice_show(d, "提示", "操作失败，请稍后再试");
        return;
    }
    POS_LOGI(DESKTOP_TAG, "all computers unpaired");
    desktop_redraw_page(d);
}

/* ---- Prompt box ---- */

void desktop_link_sync(Desktop* d) {
    d->link_open = !d->app_running && pos_link_prompt_current(&d->link);
}

void desktop_link_event(Desktop* d) {
    if (d->app_running) {
        d->link_open = false;  // the system closed it when the app started
        return;
    }
    PosLinkPrompt p;
    const bool shown = pos_link_prompt_current(&p);
    if (shown) {
        if (d->link_open && d->link.id == p.id) return;
        d->link = p;
        d->link_open = true;
        dl_press_reset(&d->press);
        desktop_redraw_page(d);
        return;
    }
    if (d->link_open) {
        d->link_open = false;
        dl_press_reset(&d->press);
        desktop_redraw_page(d);
    }
}

void desktop_link_answer(Desktop* d, bool accept) {
    if (!d->link_open) return;
    const bool ota = d->link.kind == PosLinkPromptOta;
    pos_link_prompt_reply(d->link.id, accept && ota ? PosLinkAnswerAccept : PosLinkAnswerCancel);
    d->link_open = false;
    dl_press_reset(&d->press);
    desktop_redraw_page(d);
}

void desktop_link_prompt_draw(const Desktop* d, PosCanvas* c) {
    const DlRect box = DL_LINK_BOX;
    pos_canvas_round_rect(c, box.x, box.y, box.w, box.h, DL_NOTICE_RADIUS, 0, POS_GRAY_WHITE);
    pos_canvas_round_rect(c, box.x, box.y, box.w, box.h, DL_NOTICE_RADIUS, DL_NOTICE_LINE, POS_GRAY_BLACK);
    const bool ota = d->link.kind == PosLinkPromptOta;
    desktop_text_box(c, (DlRect){ box.x + 24, DL_LINK_TITLE_Y, box.w - 48, DL_LINK_TITLE_SIZE }, DL_LINK_TITLE_SIZE,
                     PosFontBold, POS_GRAY_BLACK, PosAlignCenter, ota ? "系统升级" : "配对请求");
    pos_canvas_fill_rect(c, box.x + 28, DL_LINK_RULE_Y, box.w - 56, 2, 11);
    char body[96];
    if (ota) {
        snprintf(body, sizeof body, "电脑请求升级到 %s，确认？", d->link.version);
    } else {
        snprintf(body, sizeof body, "电脑 %s 请求连接", d->link.host);
    }
    pos_text_draw_wrapped(c, desktop_rect(DL_LINK_BODY), DL_LINK_BODY_SIZE, PosFontRegular, POS_GRAY_BLACK,
                          PosAlignCenter, 2, body);
    if (ota) {
        desktop_text_box(c, (DlRect){ box.x + 24, DL_LINK_CODE_Y + 20, box.w - 48, 48 }, 40, PosFontBold,
                         POS_GRAY_BLACK, PosAlignCenter, d->link.version);
        desktop_text_box(c, (DlRect){ box.x + 24, DL_LINK_NOTE_Y, box.w - 48, DL_LINK_NOTE_SIZE + 6 },
                         DL_LINK_NOTE_SIZE, PosFontRegular, 4, PosAlignCenter, "升级时请勿关机，完成后自动重启");
        frame_button_styled(c, DL_LINK_NO, "取消", FrameBtnSecondary, true);
        frame_button_styled(c, DL_LINK_YES, "升级", FrameBtnPrimary, true);
    } else {
        desktop_text_box(c, (DlRect){ box.x + 24, DL_LINK_CODE_Y, box.w - 48, DL_LINK_CODE_SIZE + 8 },
                         DL_LINK_CODE_SIZE, PosFontBold, POS_GRAY_BLACK, PosAlignCenter, d->link.code);
        desktop_text_box(c, (DlRect){ box.x + 24, DL_LINK_NOTE_Y, box.w - 48, DL_LINK_NOTE_SIZE + 6 },
                         DL_LINK_NOTE_SIZE, PosFontRegular, 4, PosAlignCenter, "在电脑上输入这 6 位数字");
        frame_button_styled(c, DL_LINK_CANCEL, "取消", FrameBtnSecondary, true);
    }
}
