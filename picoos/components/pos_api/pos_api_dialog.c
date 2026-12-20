/*
 * pos_app_dialog(): the system's modal box for apps (pos_api.h, M3 spec §3).
 *
 * Runs on the app thread and reads the app's own event queue. The pixels under
 * the box are saved in PSRAM outside the app heap and put back before returning.
 * Opening and closing refresh the whole screen (Page, so grays are right); a
 * pressed button is inverted and refreshed alone (Fast). Layout and the event
 * mapping are in logic/pos_dialog_logic.c (host-tested).
 */
#include <stdint.h>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "pos_api.h"
#include "pos_dialog_logic.h"
#include "pos_ui.h"
#include "pos_ui_sys.h"

static const char* TAG = "picoos";

typedef struct {
    const char* title;
    const char* body;
    char ok[POS_DLG_LABEL_BYTES];
    char cancel[POS_DLG_LABEL_BYTES];
    PosDialogLayout layout;
} Dialog;

static void draw_button(PosCanvas* c, PosRect r, const char* label, bool primary) {
    if (primary) {
        pos_canvas_round_rect(c, r.x, r.y, r.w, r.h, POS_DLG_BTN_RADIUS, 0, POS_GRAY_BLACK);
    } else {
        pos_canvas_round_rect(c, r.x, r.y, r.w, r.h, POS_DLG_BTN_RADIUS, 0, POS_GRAY_WHITE);
        pos_canvas_round_rect(c, r.x, r.y, r.w, r.h, POS_DLG_BTN_RADIUS, POS_DLG_BTN_BORDER, POS_DLG_CANCEL_EDGE);
    }
    pos_text_draw_box(c, r, POS_DLG_BTN_PX, PosFontBold, primary ? POS_GRAY_WHITE : POS_GRAY_BLACK, PosAlignCenter,
                      label);
}

static void draw_dialog(PosCanvas* c, const Dialog* d) {
    const PosDialogLayout* l = &d->layout;
    const PosRect f = l->frame;
    pos_canvas_round_rect(c, f.x, f.y, f.w, f.h, POS_DLG_RADIUS, 0, POS_GRAY_WHITE);
    pos_canvas_round_rect(c, f.x, f.y, f.w, f.h, POS_DLG_RADIUS, POS_DLG_BORDER, POS_GRAY_BLACK);
    if (l->title.w > 0) {
        pos_text_draw_box(c, l->title, POS_DLG_TITLE_PX, PosFontBold, POS_GRAY_BLACK, PosAlignCenter, d->title);
    }
    if (l->body_lines > 0) {
        pos_text_draw_wrapped(c, l->body, POS_DLG_BODY_PX, PosFontRegular, POS_GRAY_BLACK, PosAlignCenter,
                              POS_DLG_BODY_LINES, d->body);
    }
    if (l->cancel.w > 0) draw_button(c, l->cancel, d->cancel, false);
    draw_button(c, l->ok, d->ok, true);
}

static void flash_button(PosCanvas* c, const PosDialogLayout* l, PosDialogHit which) {
    const PosRect r = which == PosDialogHitOk ? l->ok : l->cancel;
    pos_canvas_invert_rect(c, r.x, r.y, r.w, r.h);
    pos_app_update(PosRefreshFast, &r);
}

int pos_app_dialog(const char* title, const char* body, const char* ok_label, const char* cancel_label) {
    PosCanvas* c = pos_app_canvas();
    if (c == NULL || ok_label == NULL) return PosDialogCancel;
    if (pos_app_exit_requested()) return PosDialogCancel;

    Dialog d;
    d.title = title;
    d.body = body;
    pos_dialog_short_label(ok_label, d.ok);
    pos_dialog_short_label(cancel_label, d.cancel);
    const bool has_title = title != NULL && title[0] != '\0';
    const int inner_w = POS_DLG_W - 2 * POS_DLG_PAD;
    const int lines = body != NULL
                          ? pos_text_count_wrapped(inner_w, POS_DLG_BODY_PX, PosFontRegular, POS_DLG_BODY_LINES, body)
                          : 0;
    pos_dialog_layout(has_title, lines, cancel_label != NULL, &d.layout);

    const PosRect f = d.layout.frame;
    uint8_t* saved = (uint8_t*)heap_caps_malloc(pos_canvas_rect_bytes(f.w, f.h), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (saved == NULL) {
        ESP_LOGE(TAG, "app %s: dialog: no memory to save the screen", pos_app_id());
        return PosDialogCancel;
    }
    pos_canvas_copy_rect(c, f, saved);
    draw_dialog(c, &d);
    pos_app_update(PosRefreshPage, NULL);

    PosDialogState st;
    pos_dialog_state_init(&st);
    int result = PosDialogCancel;
    for (;;) {
        PosEvent ev;
        if (!pos_app_next_event(&ev, POS_APP_FOREVER)) {
            if (pos_app_exit_requested()) break;
            pos_app_sleep_ms(20);
            continue;
        }
        const PosDialogAction a = pos_dialog_on_event(&st, &d.layout, &ev);
        if (a.kind == PosDialogActPress || a.kind == PosDialogActUnpress) {
            flash_button(c, &d.layout, a.button);
        } else if (a.kind == PosDialogActRedraw) {
            draw_dialog(c, &d);
            pos_app_update(PosRefreshPage, NULL);
        } else if (a.kind == PosDialogActClose) {
            result = a.result;
            break;
        }
    }
    pos_canvas_paste_rect(c, f, saved);
    heap_caps_free(saved);
    pos_app_update(PosRefreshPage, NULL);
    return result;
}
