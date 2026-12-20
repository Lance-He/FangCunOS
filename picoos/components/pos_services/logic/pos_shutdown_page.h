/*
 * Shutdown screen layout and texts (M2.1 §2.3 + spinning shutdown animation +
 * word-cloud freeze frame). Pure logic, host-tested.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    PosShutdownKey = 0,   ///< power key long press (PMU KeyLong)
    PosShutdownPmu = 1,   ///< the PMU asked for it (battery very low)
    PosShutdownIdle = 2,  ///< M3: locked in light sleep longer than PosSettingAutoOffMin
    PosShutdownBattery = 3, ///< M3: BatteryCritical, or the empty-battery fallback
} PosShutdownReason;

#define POS_SD_TITLE_Y 400
#define POS_SD_TITLE_SIZE 96
#define POS_SD_RULE_W 120
#define POS_SD_RULE_H 4
#define POS_SD_RULE_Y 530

// Frame 1, "正在关机" with spinning circle.
#define POS_SD_BUSY_Y 560
#define POS_SD_BUSY_SIZE 32
#define POS_SD_BUSY_GRAY 4
#define POS_SD_SPIN_CY 800
#define POS_SD_SPIN_R 36
#define POS_SD_SPIN_THICK 8
#define POS_SD_SPIN_TRACK_R 32
#define POS_SD_SPIN_TRACK_THICK 2
#define POS_SD_SPIN_STEPS 6
#define POS_SD_SPIN_PAD 10        ///< Fast area half-margin beyond POS_SD_SPIN_R

// Frame 2, word-cloud freeze frame (stays on the unpowered panel after clear + full).
#define POS_SD_CLOUD_TOP_Y 54
#define POS_SD_CLOUD_TOP_SIZE 22
#define POS_SD_CLOUD_TOP_GRAY 7
#define POS_SD_CLOUD_RULE_X 64
#define POS_SD_CLOUD_RULE_W 556
#define POS_SD_CLOUD_TOP_RULE_Y 90
#define POS_SD_CLOUD_BOT_RULE_Y 1104
#define POS_SD_CLOUD_PILL_PAD_X 22
#define POS_SD_CLOUD_PILL_PAD_Y 10
#define POS_SD_CLOUD_PILL_RAD 22

#define POS_SD_DONE_Y 1120
#define POS_SD_DONE_SIZE 24
#define POS_SD_DONE_GRAY 5
#define POS_SD_HINT_Y 1154
#define POS_SD_HINT_SIZE 22
#define POS_SD_HINT_GRAY 7

#define POS_SD_TEXT_BUSY "正在关机"
#define POS_SD_TEXT_DONE "已关机"
#define POS_SD_TEXT_HINT_KEY "长按电源键开机"
#define POS_SD_TEXT_HINT_PMU "电量过低，请充电后开机"
#define POS_SD_TEXT_HINT_BATTERY "电量耗尽，请充电后开机"
/// Desktop notice when the PMU did not cut power.
#define POS_SD_TEXT_FAILED "关机失败，请长按电源键 10 秒强制关机"

// Right-edge tactile key notch ("贴边黑胶囊键帽侧影", pure graphic, zero text).
#define POS_SIDE_NOTCH_W 12
#define POS_SIDE_NOTCH_H 92
#define POS_SIDE_NOTCH_X (684 - POS_SIDE_NOTCH_W)
#define POS_SIDE_NOTCH_Y 514
#define POS_SIDE_NOTCH_RADIUS 10
#define POS_SIDE_NOTCH_RIDGE_X 677
#define POS_SIDE_NOTCH_RIDGE_Y 541
#define POS_SIDE_NOTCH_RIDGE_W 2
#define POS_SIDE_NOTCH_RIDGE_H 38
#define POS_SIDE_NOTCH_ECHO_X 667
#define POS_SIDE_NOTCH_ECHO_Y 534
#define POS_SIDE_NOTCH_ECHO_W 2
#define POS_SIDE_NOTCH_ECHO_H 52
#define POS_SIDE_NOTCH_ECHO_GRAY 11

typedef struct {
    int x, y, w, h;
} PosSdRect;

typedef struct {
    const char* text;
    int16_t x;       ///< box left (ignored when `centered`)
    int16_t y;       ///< box top
    uint8_t size;    ///< font size px
    bool bold;
    uint8_t gray;    ///< 0..15 (pill draws white text on black pill)
    bool pill;       ///< true: rounded black pill badge
    bool centered;   ///< true: horizontally centered on screen_w
} PosSdWord;

typedef struct {
    int16_t cx, cy, r;
    uint8_t gray;
} PosSdDot;

/// Fast refresh bounding box for the shutdown spinner, centred on `screen_w`.
PosSdRect pos_shutdown_spinner_area(int screen_w);
/// True if offset `(dx, dy)` from spinner centre lies on the active rotating arc for `step` (0..5).
bool pos_shutdown_spinner_arc_pixel(int dx, int dy, int step);

/// Annual keyword cloud items for the cleared shutdown freeze frame.
const PosSdWord* pos_shutdown_words(int* count);
/// Subtle decorative accent dots in the word cloud margins.
const PosSdDot* pos_shutdown_dots(int* count);

/// Second line of frame 2.
const char* pos_shutdown_hint(PosShutdownReason reason);
/// True when the hint is a battery warning (drawn bold black).
bool pos_shutdown_hint_strong(PosShutdownReason reason);
/// Event log word: "key", "pmu", "idle" or "battery".
const char* pos_shutdown_reason_tag(PosShutdownReason reason);
/// "电量 87%" into `buf`; false (and an empty string) when the battery reading is not valid.
bool pos_shutdown_battery_text(bool valid, uint8_t percent, char* buf, size_t size);

#ifdef __cplusplus
}
#endif
