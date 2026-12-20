/*
 * fc_app_dialog(): the system's modal box for apps (fc_api.h, M3 spec §3).
 *
 * Runs on the app thread and reads the app's own event queue. The pixels under
 * the box are saved in PSRAM outside the app heap and put back before returning.
 * Opening and closing refresh the whole screen (Page, so grays are right); a
 * pressed button is inverted and refreshed alone (Fast). Layout and the event
 * mapping are in logic/fc_dialog_logic.c (host-tested).
 */
#include <stdint.h>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "fc_api.h"
#include "fc_dialog_logic.h"
#include "fc_ui.h"
#include "fc_ui_sys.h"

static const char* TAG = "fangcunos";

typedef struct {
    const char* title;
    const char* body;
    char ok[FC_DLG_LABEL_BYTES];
    char cancel[FC_DLG_LABEL_BYTES];
    FcDialogLayout layout;
} Dialog;

static void draw_button(FcCanvas* c, FcRect r, const char* label, bool primary) {
    if (primary) {
        fc_canvas_round_rect(c, r.x, r.y, r.w, r.h, FC_DLG_BTN_RADIUS, 0, FC_GRAY_BLACK);
    } else {
        fc_canvas_round_rect(c, r.x, r.y, r.w, r.h, FC_DLG_BTN_RADIUS, 0, FC_GRAY_WHITE);
        fc_canvas_round_rect(c, r.x, r.y, r.w, r.h, FC_DLG_BTN_RADIUS, FC_DLG_BTN_BORDER, FC_DLG_CANCEL_EDGE);
    }
    fc_text_draw_box(c, r, FC_DLG_BTN_PX, FcFontBold, primary ? FC_GRAY_WHITE : FC_GRAY_BLACK, FcAlignCenter,
                      label);
}

static void draw_dialog(FcCanvas* c, const Dialog* d) {
    const FcDialogLayout* l = &d->layout;
    const FcRect f = l->frame;
    fc_canvas_round_rect(c, f.x, f.y, f.w, f.h, FC_DLG_RADIUS, 0, FC_GRAY_WHITE);
    fc_canvas_round_rect(c, f.x, f.y, f.w, f.h, FC_DLG_RADIUS, FC_DLG_BORDER, FC_GRAY_BLACK);
    if (l->title.w > 0) {
        fc_text_draw_box(c, l->title, FC_DLG_TITLE_PX, FcFontBold, FC_GRAY_BLACK, FcAlignCenter, d->title);
    }
    if (l->body_lines > 0) {
        fc_text_draw_wrapped(c, l->body, FC_DLG_BODY_PX, FcFontRegular, FC_GRAY_BLACK, FcAlignCenter,
                              FC_DLG_BODY_LINES, d->body);
    }
    if (l->cancel.w > 0) draw_button(c, l->cancel, d->cancel, false);
    draw_button(c, l->ok, d->ok, true);
}

static void flash_button(FcCanvas* c, const FcDialogLayout* l, FcDialogHit which) {
    const FcRect r = which == FcDialogHitOk ? l->ok : l->cancel;
    fc_canvas_invert_rect(c, r.x, r.y, r.w, r.h);
    fc_app_update(FcRefreshFast, &r);
}

int fc_app_dialog(const char* title, const char* body, const char* ok_label, const char* cancel_label) {
    FcCanvas* c = fc_app_canvas();
    if (c == NULL || ok_label == NULL) return FcDialogCancel;
    if (fc_app_exit_requested()) return FcDialogCancel;

    Dialog d;
    d.title = title;
    d.body = body;
    fc_dialog_short_label(ok_label, d.ok);
    fc_dialog_short_label(cancel_label, d.cancel);
    const bool has_title = title != NULL && title[0] != '\0';
    const int inner_w = FC_DLG_W - 2 * FC_DLG_PAD;
    const int lines = body != NULL
                          ? fc_text_count_wrapped(inner_w, FC_DLG_BODY_PX, FcFontRegular, FC_DLG_BODY_LINES, body)
                          : 0;
    fc_dialog_layout(has_title, lines, cancel_label != NULL, &d.layout);

    const FcRect f = d.layout.frame;
    uint8_t* saved = (uint8_t*)heap_caps_malloc(fc_canvas_rect_bytes(f.w, f.h), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (saved == NULL) {
        ESP_LOGE(TAG, "app %s: dialog: no memory to save the screen", fc_app_id());
        return FcDialogCancel;
    }
    fc_canvas_copy_rect(c, f, saved);
    draw_dialog(c, &d);
    fc_app_update(FcRefreshPage, NULL);

    FcDialogState st;
    fc_dialog_state_init(&st);
    int result = FcDialogCancel;
    for (;;) {
        FcEvent ev;
        if (!fc_app_next_event(&ev, FC_APP_FOREVER)) {
            if (fc_app_exit_requested()) break;
            fc_app_sleep_ms(20);
            continue;
        }
        const FcDialogAction a = fc_dialog_on_event(&st, &d.layout, &ev);
        if (a.kind == FcDialogActPress || a.kind == FcDialogActUnpress) {
            flash_button(c, &d.layout, a.button);
        } else if (a.kind == FcDialogActRedraw) {
            draw_dialog(c, &d);
            fc_app_update(FcRefreshPage, NULL);
        } else if (a.kind == FcDialogActClose) {
            result = a.result;
            break;
        }
    }
    fc_canvas_paste_rect(c, f, saved);
    heap_caps_free(saved);
    fc_app_update(FcRefreshPage, NULL);
    return result;
}
