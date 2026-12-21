/*
 * Desktop pure logic: layout constants, icon geometry, hit testing, paging, date
 * texts, tile texts ("FangCunOS Ink UI" redesign). No ESP-IDF, no fc_ui:
 * host-tested by test_host/ (tools/run_host_tests.py).
 *
 * Coordinates are logical portrait pixels (684 x 1216). A rectangle contains the
 * points x <= px < x + w, y <= py < y + h.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    int x;
    int y;
    int w;
    int h;
} DlRect;

typedef struct {
    int x0;
    int y0;
    int x1;
    int y1;
} DlLine;

/* ---- Screen ---- */
#define DL_SCREEN_W 684
#define DL_SCREEN_H 1216
#define DL_MARGIN 36
#define DL_RIGHT (DL_SCREEN_W - DL_MARGIN)   ///< 648: right edge of right-aligned content

/* ---- Boot screen (progress bar) ---- */
#define DL_BOOT_TITLE_Y 400
#define DL_BOOT_TITLE_SIZE 96
#define DL_BOOT_RULE_W 120
#define DL_BOOT_RULE_H 4
#define DL_BOOT_RULE_Y 530
#define DL_BOOT_SUB_Y 560
#define DL_BOOT_SUB_SIZE 32
#define DL_BOOT_SUB_GRAY 4
#define DL_BOOT_STAGES 5
#define DL_BOOT_BAR_W 400
#define DL_BOOT_BAR_H 24
#define DL_BOOT_BAR_X ((DL_SCREEN_W - DL_BOOT_BAR_W) / 2)
#define DL_BOOT_BAR_Y 800
#define DL_BOOT_BAR_RADIUS 12
#define DL_BOOT_BAR_LINE 3
#define DL_BOOT_BAR_INSET 5
#define DL_BOOT_BAR_FILL_RADIUS 7
#define DL_BOOT_BAR_PAD 4
#define DL_BOOT_BAR_RECT ((DlRect){ DL_BOOT_BAR_X, DL_BOOT_BAR_Y, DL_BOOT_BAR_W, DL_BOOT_BAR_H })
#define DL_BOOT_BAR_AREA \
    ((DlRect){ DL_BOOT_BAR_X - DL_BOOT_BAR_PAD, DL_BOOT_BAR_Y - DL_BOOT_BAR_PAD, \
               DL_BOOT_BAR_W + 2 * DL_BOOT_BAR_PAD, DL_BOOT_BAR_H + 2 * DL_BOOT_BAR_PAD })
#define DL_BOOT_VER_Y 1150
#define DL_BOOT_VER_SIZE 22
#define DL_BOOT_VER_GRAY 6

/// Inner progress fill rectangle for `stage` (1..5). Out-of-range gives a zero rectangle.
DlRect dl_boot_bar_fill(int stage);

/* ---- Status bar (every page): "FangCunOS" + Wi-Fi icon left, battery + percentage right ---- */
#define DL_BAR_H 72
#define DL_BAR_LINE 2                       ///< sleek black rule at y = DL_BAR_H
#define DL_BAR_AREA ((DlRect){ 0, 0, DL_SCREEN_W, DL_BAR_H + DL_BAR_LINE })
#define DL_BAR_HOME_TAP_W 180               ///< only the left brand area jumps home on sub-pages
#define DL_BAR_TITLE_SIZE 28
#define DL_BAR_SIDE 24
#define DL_BAR_WIFI_W 34
#define DL_BAR_WIFI_H 28
#define DL_BAR_WIFI_GAP 16
#define DL_BAR_TEXT_SIZE 26
#define DL_BAR_BATT_W 40
#define DL_BAR_BATT_H 20
#define DL_BAR_BATT_LINE 3
#define DL_BAR_BATT_RADIUS 4
#define DL_BAR_BATT_TIP_W 4
#define DL_BAR_BATT_TIP_H 8
#define DL_BAR_BATT_GAP 3                   ///< space between the outline and the fill
#define DL_BAR_BATT_TEXT_GAP 10             ///< battery tip to the percentage

typedef struct {
    DlRect text;    ///< percentage, right-aligned at DL_RIGHT
    DlRect body;    ///< outline, DL_BAR_BATT_LINE
    DlRect tip;
    DlRect fill;    ///< w = 0 when unknown or empty
} DlBarBattery;

/// Status bar Wi-Fi icon box immediately right of the "FangCunOS" title of width `title_w`.
DlRect dl_bar_wifi(int title_w);
/// M4: PC connection mark (a small monitor) right of the Wi-Fi icon.
#define DL_BAR_PC_W 34
#define DL_BAR_PC_H 30
#define DL_BAR_PC_GAP 14
DlRect dl_bar_pc(int title_w);
/// Active Wi-Fi arcs (1..3) for a connected RSSI (0 when unknown -> 3).
int dl_wifi_arcs(int rssi);
/// Status bar battery for a percentage text `text_w` pixels wide.
DlBarBattery dl_bar_battery(int text_w, bool valid, int percent);
/// "87%", "87%+" while charging, "—%" when unknown.
void dl_bar_battery_text(char* out, size_t size, bool valid, int percent, bool charging);
/// Filled width inside a battery of inner width `inner_w`, rounded to nearest, 0..inner_w.
int dl_battery_fill(int percent, int inner_w);

/* ---- Home ---- */
#define DL_TIME_Y 286
#define DL_TIME_SIZE 168
#define DL_TIME_INVALID_SIZE 116
#define DL_DATE_Y 492
#define DL_DATE_SIZE 38
#define DL_DATE_INVALID_SIZE 32
#define DL_DATE_INVALID_GRAY 4
/// What a Minute event refreshes (Fast): time and date only.
#define DL_CLOCK_AREA ((DlRect){ DL_MARGIN, 276, DL_SCREEN_W - 2 * DL_MARGIN, 268 })
#define DL_HOME_RULE_Y 564
#define DL_HOME_RULE_W 72
#define DL_HOME_RULE_H 3
#define DL_HOME_SUB_Y 592
#define DL_HOME_SUB_SIZE 26
#define DL_HOME_SUB_GRAY 4
#define DL_HOME_SUB_AREA ((DlRect){ DL_MARGIN, 586, DL_SCREEN_W - 2 * DL_MARGIN, 44 })

#define DL_TILES 4
#define DL_TILE_Y 984
#define DL_TILE_W 144
#define DL_TILE_H 188
#define DL_TILE_GAP 12
#define DL_TILE_RADIUS 16
#define DL_TILE_LINE 3
#define DL_TILE_ICON 56                     ///< icon area, centred, top at +24
#define DL_TILE_ICON_DY 24
#define DL_TILE_VALUE_DY 98
#define DL_TILE_VALUE_SIZE 26
#define DL_TILE_LABEL_DY 144
#define DL_TILE_LABEL_SIZE 22
#define DL_TILE_LABEL_GRAY 4
#define DL_TILE_TEXT_PAD 6                  ///< text boxes are the tile width minus this on each side
#define DL_ICON_LINE 3
/// What Status / AppsChanged / Net refresh on the home page: the tile row.
#define DL_TILE_ROW_AREA ((DlRect){ DL_MARGIN, DL_TILE_Y, DL_SCREEN_W - 2 * DL_MARGIN, DL_TILE_H })

/* Right-edge tactile key notch ("贴边黑胶囊键帽侧影", pure graphic, zero text). */
#define DL_SIDE_NOTCH_W 12
#define DL_SIDE_NOTCH_H 92
#define DL_SIDE_NOTCH_X (DL_SCREEN_W - DL_SIDE_NOTCH_W)
#define DL_SIDE_NOTCH_Y 514
#define DL_SIDE_NOTCH_RADIUS 10
#define DL_SIDE_NOTCH_RIDGE_X 677
#define DL_SIDE_NOTCH_RIDGE_Y 541
#define DL_SIDE_NOTCH_RIDGE_W 2
#define DL_SIDE_NOTCH_RIDGE_H 38
#define DL_SIDE_NOTCH_ECHO_X 667
#define DL_SIDE_NOTCH_ECHO_Y 534
#define DL_SIDE_NOTCH_ECHO_W 2
#define DL_SIDE_NOTCH_ECHO_H 52
#define DL_SIDE_NOTCH_ECHO_GRAY 11

typedef enum {
    DlTileSettings = 0,
    DlTileNet = 1,
    DlTileTf = 2,
    DlTileApps = 3,
} DlTile;

/// Tile `i` (0..3); a zero rectangle out of range.
DlRect dl_tile_rect(int i);
/// The 56 x 56 icon area of tile `i`.
DlRect dl_tile_icon(int i);
/// Value and label text boxes of tile `i` (one line each, height = font size).
DlRect dl_tile_value_box(int i);
DlRect dl_tile_label_box(int i);

/// Signal bars, bottom-aligned and centred in `area`. Large: width 8, gap 5,
/// heights 14/24/34/44. Small (scan list, 36 x 36): width 5, gap 3, heights 9/15/21/27.
typedef struct {
    DlRect bars[4];
} DlSignalIcon;
DlSignalIcon dl_signal_icon(DlRect area, bool small);

/// TF card icon in a 56 x 56 area: an upright 42 x 51 outline with the top-right
/// corner cut by 13 px.
typedef struct {
    DlRect box;
    DlLine edges[5];
    DlRect fingers[4];
    DlLine slash;
} DlSdIcon;
DlSdIcon dl_sd_icon(DlRect area);

/// Cell `i` (0..3) of the 2 x 2 apps grid icon: 22 x 22 squares, 8 apart.
DlRect dl_apps_icon_cell(DlRect area, int i);

/* ---- Sub-page frame (the app menu uses it too) ---- */
#define DL_TITLE_SIZE 40
#define DL_CLOSE_BUTTON ((DlRect){ 508, 106, 140, 68 })
#define DL_BUTTON2 ((DlRect){ 352, 106, 140, 68 })      ///< optional second title button
#define DL_BUTTON_LINE 3
#define DL_BUTTON_RADIUS 14
#define DL_BUTTON_TEXT_SIZE 32
#define DL_BUTTON_OFF_GRAY 11
#define DL_FRAME_RULE_Y 190
#define DL_FRAME_RULE_H 2
#define DL_CONTENT_Y0 200
#define DL_CONTENT_Y1 1030
#define DL_FOOTER_RULE_Y 1036
#define DL_FOOTER_RULE_H 2
#define DL_PREV_BUTTON ((DlRect){ 36, 1080, 180, 80 })
#define DL_NEXT_BUTTON ((DlRect){ 468, 1080, 180, 80 })
#define DL_PAGE_TEXT_SIZE 30

/// Title text box: from the margin to just before the first title button.
DlRect dl_title_box(bool button2);

/* Information rows (system status, card pages). */
#define DL_INFO_ROW_H 62
#define DL_INFO_ROWS 13
#define DL_INFO_TEXT_SIZE 28
#define DL_INFO_LABEL_GRAY 4
#define DL_INFO_GROUP_SIZE 30
#define DL_INFO_GROUP_RULE_H 2
#define DL_INFO_GROUP_RULE_GRAY 11
#define DL_INFO_VALUE_GAP 24                ///< label to value, at least
#define DL_USAGE_BAR_H 24                   ///< card usage bar: one info row
#define DL_USAGE_BAR_LINE 3

/// Info row `i` (0..12): x = 36, w = 612, 62 high from y = 200.
DlRect dl_info_row(int i);

/* System status bottom segmented pill control (no paging). */
#define DL_SYS_TABS 3
#define DL_SYS_TAB_Y 1072
#define DL_SYS_TAB_H 88
#define DL_SYS_TAB_W 204                    ///< 3 * 204 = 612 = DL_SCREEN_W - 2 * DL_MARGIN
#define DL_SYS_TAB_TEXT_SIZE 32
#define DL_SYS_SEG_RECT ((DlRect){ DL_MARGIN, DL_SYS_TAB_Y, DL_SYS_TABS * DL_SYS_TAB_W, DL_SYS_TAB_H })
#define DL_SYS_SEG_RADIUS 20
#define DL_SYS_SEG_INSET 6
#define DL_SYS_SEG_INNER_RADIUS 14
#define DL_SYS_CONTENT_Y0 DL_CONTENT_Y0

/// System status tab `tab` (0..2); zero rectangle out of range.
DlRect dl_sys_tab(int tab);
/// System status info row `i` (0..12).
DlRect dl_sys_info_row(int i);

/* Settings menu (2026-12-20, docs/03_design/设置菜单整理.md): one page of 5 entries;
 * three of them open a group page (a second-level menu, same rows) whose rows open
 * the settings pages. Also the lock timeout options. */
#define DL_SETTINGS_ROWS 6              ///< rows on the settings menu and on a group page (0.6.5: 6, was 5)
#define DL_SET_ROW_Y0 212
#define DL_SET_ROW_H 128                ///< 0.6.5: 148 -> 128 so the 显示 entry fits
#define DL_SET_NAME_DY 22               ///< title line, from the row top
#define DL_SET_SUB_DY 72                ///< summary line
#define DL_SET_ICON 56
#define DL_SET_TEXT_X 116
#define DL_SET_VERSION_Y 994            ///< "FangCunOS <version> · Read Pico", settings menu only
/// Settings items (what a row opens). Their place in the menu is dl_settings_group_item().
enum {
    DlSetSys = 0,
    DlSetNet = 1,
    DlSetLock = 2,
    DlSetSleepAfter = 3, ///< 自动睡眠 (M4 2026-12-20, radio page: FcSettingSleepAfterSec)
    DlSetTime = 4,
    DlSetSleep = 5,      ///< 睡眠方式 (radio page)
    DlSetPickup = 6,     ///< 拿起唤醒 (radio page)
    DlSetAutoOff = 7,    ///< 自动关机 (radio page)
    DlSetWifiAuto = 8,   ///< Wi-Fi 自动连接 (radio page)
    DlSetNtpAuto = 9,    ///< 自动对时 (radio page)
    DlSetSound = 10,     ///< 声音 (M3.4: its own page, DlViewSound)
    DlSetLink = 11,      ///< 电脑连接 (M4 FCLink: its own page, DlViewLink)
    // Radio pages opened from the sound page, not menu items:
    DlSetBootTune = 12,  ///< 开机音乐
    DlSetOffTune = 13,   ///< 关机音乐
    // 0.6.5 显示 group (radio pages):
    DlSetPageStyle = 14, ///< 换页画质 (FcSettingPageStyle)
    DlSetClearEvery = 15,///< 清除残影 (FcSettingClearEvery)
};
#define DL_SETTINGS_TITLES 16
DlRect dl_settings_row(int slot);
DlRect dl_settings_row_icon(int slot);
/// Settings menu entries, one per row in this order.
enum {
    DlTopSys = 0,       ///< 系统信息 -> system status page
    DlTopNet = 1,       ///< 网络与连接 -> group: Wi-Fi, Wi-Fi 自动连接, 电脑连接
    DlTopTime = 2,      ///< 时间 -> group: 时间设置, 自动对时
    DlTopLock = 3,      ///< 锁屏与睡眠 -> group: 自动锁屏, 自动睡眠, 睡眠方式, 拿起唤醒, 自动关机
    DlTopSound = 4,     ///< 声音 -> sound page
    DlTopDisplay = 5,   ///< 0.6.5 显示 -> group: 换页画质, 清除残影
};
#define DL_SETTINGS_TOP 6
/// Title of a settings menu entry ("" out of range).
const char* dl_settings_top_title(int top);
/// True for the entries that open a group page.
bool dl_settings_top_is_group(int top);
/// Rows on group `top`'s page (0 for an entry that is not a group).
int dl_settings_group_rows(int top);
/// Item at `slot` of group `top`, -1 if none. For Sys / Sound, slot 0 is their item.
int dl_settings_group_item(int top, int slot);
/// Where an item sits: its entry (DlTop*) and *slot (row in the group, 0 for Sys /
/// Sound). -1 for an item that is not in the menu (tunes).
int dl_settings_item_top(int item, int* slot);
/// "16 级灰度 · 每 14 次换页清残影" for the 显示 row (0.6.5).
void dl_display_group_summary(char* out, size_t size, uint32_t page_style, uint32_t clear_every);
/// "1 分钟锁屏 · 5 分钟睡眠" for the 锁屏与睡眠 row.
void dl_lock_group_summary(char* out, size_t size, uint32_t lock_sec, uint32_t sleep_after_sec);
/// Menu title of an item ("" out of range).
const char* dl_settings_title(int item);
/// True for the items that open a radio-list page (DlSetSleepAfter,
/// DlSetSleep..DlSetNtpAuto, DlSetBootTune, DlSetOffTune, DlSetPageStyle, DlSetClearEvery).
bool dl_settings_is_option(int item);

/* M3 radio-list pages: same geometry as the lock options (dl_lock_row). */
#define DL_OPTION_MAX 6
#define DL_OPTION_NAME_DY 16            ///< name line, from the row top, when there is a description
#define DL_OPTION_DESC_DY 66            ///< description line
#define DL_OPTION_DESC_SIZE 26
#define DL_OPTION_DESC_GRAY 4
/// The hint line under the title. `light_tier`: the sleep tier is light (自动关机 only).
const char* dl_option_hint(int item, bool light_tier);
/// Name of a value ("浅睡", "开", "2 小时"); NULL for an unknown value.
const char* dl_option_label(int item, uint32_t value);
/// Description line under the name (睡眠方式, 换页画质, 清除残影); NULL when none.
/// Tunes (DlSetBootTune / DlSetOffTune) use FcTune values: 0 无, 1 原创, 2 欢乐颂,
/// 3 致爱丽丝, 4 大华尔兹.
const char* dl_option_desc(int item, uint32_t value);
/// Value text on the settings row: "不可用" for 拿起唤醒 without an IMU, "仅浅睡时有效"
/// for 自动关机 when the tier is not light, else the label (the number if unknown).
void dl_option_summary(char* out, size_t size, int item, uint32_t value, bool imu_ok, bool light_tier);

#define DL_LOCK_OPTIONS 6
#define DL_LOCK_HINT_Y 212
#define DL_LOCK_HINT_SIZE 26
#define DL_LOCK_ROW_Y0 266
#define DL_LOCK_ROW_H 116
DlRect dl_lock_row(int slot);
uint32_t dl_lock_option_sec(int index);
const char* dl_lock_option_label(uint32_t sec);
int dl_lock_option_index(uint32_t sec);

/* M3.4 sound page: 4 rows with the settings row geometry (dl_settings_row). */
#define DL_SOUND_ROWS 4
enum {
    DlSoundMain = 0,     ///< 总开关 (switch)
    DlSoundKey = 1,      ///< 按键音 (switch)
    DlSoundBoot = 2,     ///< 开机音乐 -> radio page
    DlSoundOff = 3,      ///< 关机音乐 -> radio page
};
#define DL_SOUND_HINT_Y 818

/* M4 "电脑连接" page: switch, address and paired rows (settings row geometry),
 * then the "取消全部配对" big button. */
#define DL_LINK_ROWS 3
enum {
    DlLinkSwitch = 0,    ///< 电脑连接 on / off (the only row that reacts)
    DlLinkAddress = 1,   ///< 本机地址
    DlLinkPaired = 2,    ///< 已配对的电脑
};
#define DL_LINK_UNPAIR_Y 700
#define DL_LINK_HINT_Y 830
/// Address row text: "192.168.1.23:7880" while the server runs, "未开启" when
/// switched off, "未连接 Wi-Fi" without Wi-Fi, "正在启动" in between.
void dl_link_address(char* out, size_t size, bool enabled, bool running, bool wifi_connected, const char* ip,
                     unsigned port);
/// "3 台" / "没有".
void dl_link_paired(char* out, size_t size, int count);

/* M4 FCLink prompt box (pairing code / update confirmation), over any page. */
#define DL_LINK_BOX ((DlRect){ 60, 330, 564, 560 })
#define DL_LINK_TITLE_Y (330 + 34)
#define DL_LINK_TITLE_SIZE 36
#define DL_LINK_RULE_Y (330 + 92)
#define DL_LINK_BODY ((DlRect){ 60 + 36, 330 + 116, 564 - 72, 76 })
#define DL_LINK_BODY_SIZE 28
#define DL_LINK_CODE_Y (330 + 214)
#define DL_LINK_CODE_SIZE 104
#define DL_LINK_NOTE_Y (330 + 350)
#define DL_LINK_NOTE_SIZE 24
#define DL_LINK_CANCEL ((DlRect){ 242, 330 + 560 - 80 - 32, 200, 80 })    ///< pairing: the only button
#define DL_LINK_NO ((DlRect){ 112, 330 + 560 - 80 - 32, 216, 80 })        ///< update: "取消"
#define DL_LINK_YES ((DlRect){ 356, 330 + 560 - 80 - 32, 216, 80 })       ///< update: "升级"

/* On / off switch drawn at the right end of a row. */
#define DL_SWITCH_W 96
#define DL_SWITCH_H 48
/// The switch inside `row`, right-aligned at DL_RIGHT, vertically centred.
DlRect dl_switch_rect(DlRect row);

/* Network settings page (M3.5): auto-connect switch row, status card, two buttons,
 * then the saved networks, each with its own "忘记" button. */
#define DL_NET_AUTO_ROW ((DlRect){ 0, 204, DL_SCREEN_W, 88 })
#define DL_NET_CARD ((DlRect){ DL_MARGIN, 304, 612, 144 })
#define DL_NET_CARD_RADIUS 18
#define DL_NET_SAVED_TITLE_Y 568
#define DL_NET_SAVED_ROW_Y0 628
#define DL_NET_SAVED_ROW_H 78
#define DL_NET_SAVED_ROWS 5                 ///< FC_NET_SAVED_MAX
#define DL_NET_FORGET_W 120
#define DL_NET_FORGET_H 56
/// Saved network row `i` (0..4).
DlRect dl_net_saved_row(int i);
/// Its "忘记" button.
DlRect dl_net_forget_button(int i);

/* Big buttons: x = 36, w = 612, h = 96, radius 16, outline 3. */
#define DL_BIG_W 612
#define DL_BIG_H 96
#define DL_BIG_RADIUS 16
#define DL_BIG_TEXT_SIZE 38
#define DL_NET_BUTTONS 3                    ///< 0 选择网络, 1 断开连接/连接网络, 2 the auto-connect row
#define DL_NET_BUTTON_Y 464
#define DL_NET_BUTTON_H 88
#define DL_NET_BUTTON_W 296                 ///< two side by side: 296 + 20 + 296 = 612
#define DL_CARD_SPEED_Y 900
#define DL_TIME_HINT_Y 810
#define DL_TIME_HINT_SIZE 26
#define DL_TIME_SAVE_Y 880
#define DL_TIME_NTP_Y 1000

/* App list rows & network scan list. */
#define DL_ROW_Y0 200
#define DL_ROW_H 136
#define DL_ROWS_PER_PAGE 6
#define DL_ROW_ICON 96
#define DL_ROW_TEXT_X 156
#define DL_ROW_NAME_SIZE 34
#define DL_ROW_NAME_GRAY_OFF 7              ///< name of an app that cannot run
#define DL_ROW_SUB_SIZE 26
#define DL_ROW_SUB_GRAY 4
#define DL_ROW_RULE_H 2
#define DL_ROW_RULE_GRAY 12
#define DL_ROW_SIGNAL 36                    ///< scan list: signal icon, right-aligned
#define DL_EMPTY_SIZE 34
#define DL_EMPTY_HINT_SIZE 28
#define DL_EMPTY_HINT_GRAY 4
#define DL_MENU_TITLE_SIZE DL_TITLE_SIZE

/// Row `slot` (0..5) of a list, full screen width.
DlRect dl_menu_row(int slot);
/// The icon square of app-menu row `slot`.
DlRect dl_menu_row_icon(int slot);
/// The signal icon area of scan-list row `slot`.
DlRect dl_scan_row_signal(int slot);

/// Default app icon, drawn in the 96 x 96 icon area when an app has no icon.
#define DL_DEFAULT_ICON_RADIUS 18
#define DL_DEFAULT_ICON_LINE 4
typedef struct {
    DlRect outer;      ///< rounded square, radius DL_DEFAULT_ICON_RADIUS, outline DL_DEFAULT_ICON_LINE
    DlRect window;     ///< "program window", outline DL_DEFAULT_ICON_LINE
    DlRect title;      ///< solid title bar across the top of the window
    DlRect lines[2];   ///< two solid 4 px text lines under the title bar (32 and 22 long)
} DlDefaultIcon;
DlDefaultIcon dl_default_icon(DlRect area);

/* ---- Password page; the keyboard itself is in dl_keyboard.h ---- */
#define DL_PASS_SSID_Y 200
#define DL_PASS_SSID_SIZE 28
#define DL_PASS_SSID_GRAY 4
#define DL_PASS_BOX ((DlRect){ 36, 250, 612, 96 })
#define DL_PASS_BOX_LINE 3
#define DL_PASS_TEXT_SIZE 34
#define DL_PASS_TEXT_PAD 16
#define DL_PASS_CURSOR_W 3
#define DL_PASS_CURSOR_H 40
#define DL_PASS_SHOW ((DlRect){ 36, 370, 140, 60 })
#define DL_PASS_ERROR_Y 440
#define DL_PASS_ERROR_SIZE 26

/* ---- Time page ---- */
#define DL_TNOW_Y 230
#define DL_TNOW_SIZE 56
#define DL_TCOLS 5
#define DL_TCOL_X0 36
#define DL_TCOL_W 112
#define DL_TCOL_STEP 125                    ///< 112 + 13
#define DL_TUP_Y 420
#define DL_TARROW_H 88
#define DL_TNUM_Y 508
#define DL_TNUM_H 100
#define DL_TNUM_SIZE 48
#define DL_TDOWN_Y 608
#define DL_TLABEL_Y 708
#define DL_TLABEL_SIZE 26
#define DL_TLABEL_GRAY 4

DlRect dl_time_up(int col);
DlRect dl_time_num(int col);
DlRect dl_time_down(int col);
DlRect dl_time_label(int col);
/// The row of five number boxes (Fast area when more than one column changes).
#define DL_TNUM_ROW ((DlRect){ DL_TCOL_X0, DL_TNUM_Y, DL_SCREEN_W - 2 * DL_MARGIN, DL_TNUM_H })
#define DL_TNOW_AREA ((DlRect){ DL_MARGIN, DL_TNOW_Y, DL_SCREEN_W - 2 * DL_MARGIN, DL_TNOW_SIZE })

/* ---- Notice box; with "取消" it is a confirmation ---- */
#define DL_NOTICE_BOX ((DlRect){ 72, 418, 540, 380 })
#define DL_NOTICE_RADIUS 18
#define DL_NOTICE_LINE 4
#define DL_NOTICE_TITLE_SIZE 36
#define DL_NOTICE_TITLE_Y (418 + 30)
#define DL_NOTICE_RULE_Y (418 + 86)
#define DL_NOTICE_BODY ((DlRect){ 72 + 36, 418 + 104, 540 - 72, 164 })
#define DL_NOTICE_BODY_SIZE 28
#define DL_NOTICE_BODY_LINES 4
#define DL_NOTICE_OK ((DlRect){ 242, 418 + 380 - 80 - 28, 200, 80 })
#define DL_NOTICE_CANCEL ((DlRect){ 122, 418 + 380 - 80 - 28, 200, 80 })
#define DL_NOTICE_OK2 ((DlRect){ 362, 418 + 380 - 80 - 28, 200, 80 })   ///< "确定" next to "取消"

/* ---- Views and big buttons ---- */

typedef enum {
    DlViewHome = 0,
    DlViewMenu,      ///< app list
    DlViewSettings,  ///< settings: top menu (5 groups, 1 page) or a group page (Desktop.set_group)
    DlViewSys,       ///< system status, 3 tabs
    DlViewCard,      ///< TF card details
    DlViewNet,       ///< network settings
    DlViewScan,      ///< network scan list
    DlViewPass,      ///< password keyboard (and "connecting")
    DlViewLock,      ///< lock screen timeout options
    DlViewTime,      ///< manual time + network sync
    DlViewOption,    ///< M3 radio list of one setting (Desktop.opt_item)
    DlViewSound,     ///< M3.4 sound settings
    DlViewLink,      ///< M4 "电脑连接" (FCLink)
} DlView;

/// Big button `i` of `view` (card: 0 speed test; network: 0..2; time: 0 save,
/// 1 network sync; link: 0 取消全部配对). Zero rectangle when the view has no such button.
DlRect dl_big_button(DlView view, int i);

/* ---- Hit testing ---- */

typedef enum {
    DlHitNone = 0,
    DlHitTile,         ///< home: tile, index 0..3
    DlHitStatusBar,    ///< sub-page: the left brand area, same as the middle key
    DlHitClose,        ///< sub-page: "返回" / "取消"
    DlHitButton2,      ///< sub-page: second title button ("刷新", "重新扫描")
    DlHitPrev,         ///< "上一页" (only when there is a previous page)
    DlHitNext,         ///< "下一页" (only when there is a next page)
    DlHitTab,          ///< system status tab bar, index 0..2
    DlHitRow,          ///< list row, index = slot 0..5
    DlHitBig,          ///< big button, index (see dl_big_button)
    DlHitKey,          ///< keyboard key, index into dl_kb_layout()
    DlHitShowHide,     ///< password: "显示" / "隐藏"
    DlHitTimeUp,       ///< time: ▲, index = column
    DlHitTimeDown,     ///< time: ▼, index = column
    DlHitNoticeOk,     ///< notice box: "确定"
    DlHitNoticeCancel, ///< confirmation box: "取消"
    DlHitLinkCancel,   ///< M4 FCLink prompt: "取消"
    DlHitLinkAccept,   ///< M4 FCLink update prompt: "升级"
} DlHitKind;

typedef struct {
    DlHitKind kind;
    int index;
} DlHit;

/// M4: which FCLink prompt is shown (same numbers as FcLinkPromptKind).
typedef enum {
    DlLinkPromptNone = 0,
    DlLinkPromptPair = 1,
    DlLinkPromptOta = 2,
} DlLinkPromptKind;

typedef struct {
    DlView view;
    int link_prompt;    ///< DlLinkPromptKind: a FCLink prompt is shown, only its buttons react (before a notice)
    bool notice_open;   ///< a notice box is shown: only its buttons react
    bool notice_cancel; ///< ... and it has "取消"
    bool button2;       ///< sub-page: second title button shown and enabled
    bool has_prev;      ///< footer buttons enabled
    bool has_next;
    int rows_on_page;   ///< list views: rows shown on this page (0..6)
    uint8_t big_mask;   ///< enabled big buttons, bit i = dl_big_button(view, i)
    bool keyboard;      ///< password page: keyboard and show/hide react
    int kb_layout;      ///< DlKbLayout while `keyboard`
} DlHitState;

bool dl_rect_contains(DlRect r, int x, int y);
DlHit dl_hit_test(const DlHitState* state, int x, int y);
bool dl_hit_equal(DlHit a, DlHit b);
/// True for hits that are buttons and get the inverted press feedback (tiles, big
/// buttons, the second title button).
bool dl_hit_has_feedback(DlHit hit);

/// A tap is a down and an up on the same target.
typedef struct {
    bool down;
    DlHit hit;
} DlPress;

void dl_press_reset(DlPress* press);
void dl_press_down(DlPress* press, DlHit hit);
/// True (and *out = the target) if the finger went up on the target it went down on.
bool dl_press_up(DlPress* press, DlHit hit, DlHit* out);

/* ---- Paging ---- */

int dl_page_count(int count);
int dl_page_clamp(int page, int count);
int dl_page_first(int page);
int dl_page_rows(int page, int count);
bool dl_page_has_prev(int page, int count);
bool dl_page_has_next(int page, int count);
/// "1 / 2" for a list of `count` items.
void dl_format_page(char* out, size_t size, int page, int count);
/// "2 / 3" for a fixed number of pages.
void dl_format_pages(char* out, size_t size, int page, int pages);

/* ---- Date and time ---- */

typedef struct {
    int year;
    int month;     ///< 1..12
    int day;       ///< 1..31
    int hour;
    int minute;
    int weekday;   ///< 0 = Sunday
} DlDateTime;

void dl_datetime_from_unix(uint32_t unix_sec, DlDateTime* out);
void dl_format_time(char* out, size_t size, const DlDateTime* dt);
void dl_format_date(char* out, size_t size, const DlDateTime* dt);

/* ---- Tile texts ---- */

typedef enum {
    DlCardNone = 0,       ///< no card
    DlCardBadFormat,      ///< present, not FAT32
    DlCardError,          ///< present, FAT32 or unknown, but not mounted
    DlCardOk,             ///< mounted
} DlCardState;

DlCardState dl_card_state(bool present, bool mounted, bool needs_format);
void dl_format_free(char* out, size_t size, uint64_t free_bytes);

/// Network activity, same order as FcNetActivity.
typedef enum {
    DlNetIdle = 0,
    DlNetScanning,
    DlNetConnecting,
    DlNetSyncing,
} DlNetActivity;

/// What one status tile shows under its icon.
typedef struct {
    char value[24];
    char label[16];
    bool slash;         ///< TF tile: cross the icon out (no card)
} DlTileText;

/// "设置" / ("系统正常" or "系统异常").
void dl_tile_settings(DlTileText* out, bool healthy);
/// "网络" / ("已连接", "未连接", "不可用", or active state).
/// Home tile: only the settled state (2026-12-16). Background scans / connects /
/// syncs (auto-connect runs every minute while offline) must not repaint the home page.
void dl_tile_net(DlTileText* out, bool available, bool connected);
/// "59.6 GB" / "无卡" (+ slash) / "格式不符" / "无法读取".
void dl_tile_tf(DlTileText* out, DlCardState state, uint64_t free_bytes);
/// Runnable app count "5", or "—" without a mounted card.
void dl_tile_apps(DlTileText* out, bool mounted, int runnable);
/// "应用 (3)"
void dl_format_menu_title(char* out, size_t size, int count);

#ifdef __cplusplus
}
#endif
