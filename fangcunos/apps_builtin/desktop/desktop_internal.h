/*
 * Desktop internals shared by the desktop's .c files ("FangCunOS Ink UI" redesign).
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "desktop_logic.h"
#include "dl_format.h"
#include "dl_keyboard.h"
#include "dl_time.h"
#include "fc_link_sys.h"
#include "fc_services.h"

#define DESKTOP_TAG "desktop"
#define DESKTOP_SYS_PAGES 3

typedef enum {
    ScanRunning = 0,
    ScanDone,
    ScanFailed,
} ScanState;

typedef enum {
    PassInput = 0,
    PassConnecting,     ///< "正在连接 …"
} PassStage;

typedef enum {
    NetWaitNone = 0,
    NetWaitScan,
    NetWaitConnect,
    NetWaitSync,
} NetWait;

typedef enum {
    NoticeActNone = 0,
    NoticeActForget,
    NoticeActUnpair,     ///< M4: "取消全部配对" confirmed
    NoticeActEnable,     ///< M5: "重新启用" a disabled app (Desktop.enable_id)
} NoticeAction;

typedef enum {
    FrameBtnPrimary = 0,     ///< solid black fill, white bold text
    FrameBtnSecondary,       ///< white fill, 3 px black outline, black bold text
    FrameBtnDestructive,     ///< white fill, 2 px gray-6 outline, gray-3 bold text
} FrameBtnStyle;

typedef struct {
    DlView view;
    DlView net_parent;           ///< back target from DlViewNet (Home vs Settings)
    int page;                    ///< menu / scan list / settings page, or system status tab (0..2)
    int set_group;               ///< DlViewSettings: the group page shown (DlTopNet..), -1 = top menu
    int set_top_row;             ///< top menu row last opened (a group page returns to it)
    int set_row;                 ///< group page row last opened (a child page returns to it)
    int opt_item;                ///< DlViewOption: the settings item (DlSetSleep..DlSetNtpAuto)
    bool imu_known;              ///< imu_ok was read (once; it does not change after boot)
    bool imu_ok;
    DlPress press;
    bool fb_down;                ///< 0.6.4: press feedback shown on touch down (fb_rect inverted)
    DlRect fb_rect;
    uint32_t tap_ms;             ///< 0.6.4: fc_app_millis() of the touch up being handled (0 = none)
    bool app_running;
    bool notice_pending;

    bool notice_open;
    bool notice_cancel;
    NoticeAction notice_action;
    char enable_id[FC_APP_ID_MAX + 1];   ///< M5: the app NoticeActEnable enables again
    char notice_title[FC_APP_NAME_MAX + 1];
    char notice_body[192];

    // What is on screen, to skip refreshes that change nothing.
    bool clock_valid;
    char clock_time[16];         ///< "HH:MM", or "FangCunOS" while the time is unset
    char clock_date[64];
    char home_sub_sig[96];
    char bar_sig[48];
    char tiles_sig[160];
    char net_sig[400];           ///< network page: status, wifi_auto and the saved list
    char settings_sig[320];      ///< settings rows on screen, or the value on a radio page
    uint8_t drawn_mask;
    DlCardState drawn_card;

    // System status / card pages.
    FcSysInfo sys;
    FcCardDetail card;
    bool speed_running;

    // Network.
    NetWait net_wait;
    ScanState scan;
    FcNetAp aps[FC_NET_SCAN_MAX];
    int ap_count;
    char pass_ssid[FC_NET_SSID_MAX + 1];
    bool pass_open;
    PassStage pass_stage;
    DlKbInput kb;
    int kb_down;
    char pass_error[64];
    bool pass_saved;             ///< connecting a saved network (no password page unless it fails auth)
    char forget_ssid[FC_NET_SSID_MAX + 1];   ///< saved network the "忘记" confirmation is about
    char saved[FC_NET_SAVED_MAX][FC_NET_SSID_MAX + 1];   ///< network page: saved list as drawn
    int saved_count;

    // Manual time.
    DlTimeEdit tedit;
    char tnow[32];

    // M4 FCLink: the prompt on screen (over any page and over a notice).
    bool link_open;
    FcLinkPrompt link;
} Desktop;

/* desktop.c */
void desktop_go(Desktop* d, DlView view);
void desktop_show(Desktop* d, DlView view);
void desktop_switch(Desktop* d, DlView view);
void desktop_go_home(Desktop* d);
void desktop_back(Desktop* d);
void desktop_notice_show(Desktop* d, const char* title, const char* body);
void desktop_confirm_show(Desktop* d, const char* title, const char* body, NoticeAction action);
/// M5: "重新启用" confirmed: clear the crash count of Desktop.enable_id (not started).
void desktop_menu_enable(Desktop* d);
void desktop_redraw_page(Desktop* d);
DlHitState desktop_hit_state(const Desktop* d);

/* desktop_draw.c */
FcRect desktop_rect(DlRect r);
void desktop_present(FcRefresh mode, const DlRect* area);
/// 0.6.4: press feedback (pure black / white area) with the fast follow refresh.
void desktop_present_feedback(const DlRect* area);
void desktop_text_box(FcCanvas* c, DlRect r, int size, FcFontStyle style, uint8_t gray, FcAlign align,
                      const char* s);
void desktop_fill(FcCanvas* c, DlRect r, uint8_t gray);
DlRect desktop_union(DlRect a, DlRect b);
bool desktop_clock_texts(char* time_text, size_t time_size, char* date_text, size_t date_size);
DlCardState desktop_card_state(void);
void desktop_bar_signature(char* out, size_t size);
void desktop_home_sub_signature(char* out, size_t size);
void desktop_tiles_signature(char* out, size_t size);
void desktop_draw_all(Desktop* d);
void desktop_draw_bar(Desktop* d);
void desktop_draw_clock(Desktop* d);
void desktop_draw_home_sub(Desktop* d);
void desktop_draw_tiles(Desktop* d);
void desktop_draw_signal(FcCanvas* c, DlRect area, bool small, int filled);
void desktop_draw_wifi_icon(FcCanvas* c, DlRect area, bool connected, int active_arcs);

/* desktop_frame.c */
void frame_draw(FcCanvas* c, const char* title, const char* button2, bool button2_on, const char* close_label);
void frame_footer(FcCanvas* c, int page, int pages);
void frame_button(FcCanvas* c, DlRect r, const char* label, bool enabled);
void frame_button_styled(FcCanvas* c, DlRect r, const char* label, FrameBtnStyle style, bool enabled);
void frame_big_button(FcCanvas* c, DlRect r, const char* label, bool enabled);
void frame_big_button_styled(FcCanvas* c, DlRect r, const char* label, FrameBtnStyle style, bool enabled);
void frame_info_row_rect(FcCanvas* c, DlRect r, const char* label, const char* value);
void frame_info_group_rect(FcCanvas* c, DlRect r, const char* title);
void frame_info_row(FcCanvas* c, int row, const char* label, const char* value);
void frame_info_group(FcCanvas* c, int row, const char* title);
void frame_message(FcCanvas* c, int y, const char* msg, const char* hint);
void frame_card_empty(DlCardState card, const char** msg, const char** hint);
void frame_triangle(FcCanvas* c, DlRect r, bool up);
void frame_chevron(FcCanvas* c, int x, int y, uint8_t gray);
void frame_feedback(DlRect r);

/* desktop_settings.c */
/// What the settings menu, lock page or an option page shows ("" on other views).
void desktop_settings_signature(Desktop* d, char* out, size_t size);
void desktop_settings_draw(Desktop* d, FcCanvas* c);
void desktop_settings_tap_row(Desktop* d, int slot);
/// Switch (no drawing) to the settings page the last child page was opened from.
void desktop_settings_return(Desktop* d);
int desktop_settings_rows(const Desktop* d);
void desktop_lock_draw(Desktop* d, FcCanvas* c);
void desktop_lock_tap_row(Desktop* d, int slot);
void desktop_option_draw(Desktop* d, FcCanvas* c);
int desktop_option_rows(const Desktop* d);
void desktop_option_tap_row(Desktop* d, int slot);
void desktop_draw_switch(FcCanvas* c, DlRect row, bool on);
void desktop_sound_draw(Desktop* d, FcCanvas* c);
void desktop_sound_tap_row(Desktop* d, int slot);

/* desktop_menu.c */
void desktop_menu_draw(Desktop* d, FcCanvas* c);
void desktop_menu_tap_row(Desktop* d, int slot);

/* desktop_sys.c */
void desktop_sys_load(Desktop* d);
void desktop_sys_draw(Desktop* d, FcCanvas* c);
void desktop_card_load(Desktop* d);
void desktop_card_draw(Desktop* d, FcCanvas* c);
uint8_t desktop_card_buttons(const Desktop* d);
void desktop_card_speed(Desktop* d);
void desktop_card_test_done(Desktop* d);

/* desktop_net.c */
void desktop_net_draw(Desktop* d, FcCanvas* c);
uint8_t desktop_net_buttons(void);
void desktop_net_tap_button(Desktop* d, int i);
/// Saved networks shown on the network page (refreshed from the service).
int desktop_net_saved_rows(Desktop* d);
void desktop_net_tap_row(Desktop* d, int slot);
void desktop_net_signature(char* out, size_t size);
void desktop_net_forget(Desktop* d);
void desktop_scan_start(Desktop* d);
void desktop_scan_draw(Desktop* d, FcCanvas* c);
int desktop_scan_rows(const Desktop* d);
void desktop_scan_tap_row(Desktop* d, int slot);
void desktop_pass_draw(Desktop* d, FcCanvas* c);
void desktop_pass_key_down(Desktop* d, int key);
void desktop_pass_key_up(Desktop* d, int key);
void desktop_pass_toggle_hidden(Desktop* d);
void desktop_pass_cancel(Desktop* d);
void desktop_pass_wipe(Desktop* d);
bool desktop_net_wait_event(Desktop* d);
esp_err_t desktop_net_sync(Desktop* d);

/* desktop_link.c (M4 FCLink) */
void desktop_link_draw(Desktop* d, FcCanvas* c);
void desktop_link_signature(char* out, size_t size);
uint8_t desktop_link_buttons(void);
void desktop_link_tap_row(Desktop* d, int slot);
void desktop_link_tap_button(Desktop* d, int i);
/// The "取消全部配对" confirmation was accepted.
void desktop_link_unpair(Desktop* d);
/// FcSysEventLink: open, replace or close the prompt box.
void desktop_link_event(Desktop* d);
/// The prompt to show now, without drawing (boot, back from an app).
void desktop_link_sync(Desktop* d);
/// The prompt box itself, drawn over everything.
void desktop_link_prompt_draw(const Desktop* d, FcCanvas* c);
/// A button of the prompt box (or the left / middle key): accept only for updates.
void desktop_link_answer(Desktop* d, bool accept);

/* desktop_time.c */
void desktop_time_enter(Desktop* d);
void desktop_time_draw(Desktop* d, FcCanvas* c);
uint8_t desktop_time_buttons(void);
void desktop_time_step(Desktop* d, int col, int delta);
void desktop_time_tap_button(Desktop* d, int i);
void desktop_time_minute(Desktop* d);
