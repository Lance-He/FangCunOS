/*
 * Shutdown screen layout, spinner geometry, and word-cloud freeze frame.
 */
#include "pos_shutdown_page.h"

#include <stdio.h>

PosSdRect pos_shutdown_spinner_area(int screen_w) {
    const int half = POS_SD_SPIN_R + POS_SD_SPIN_PAD;  // 46 -> width 92 (even)
    const int cx = screen_w / 2;
    int x = cx - half;
    if (x & 1) x--;
    return (PosSdRect){ x, POS_SD_SPIN_CY - half, half * 2, half * 2 };
}

bool pos_shutdown_spinner_arc_pixel(int dx, int dy, int step) {
    const int r_out = POS_SD_SPIN_R;
    const int r_in = POS_SD_SPIN_R - POS_SD_SPIN_THICK;
    const int d2 = dx * dx + dy * dy;
    if (d2 < r_in * r_in || d2 > r_out * r_out) return false;

    // 6 steps at 60 deg increments, clockwise in screen coordinates (+x right, +y down).
    // Each arc sweeps 110 deg from start vector S to end vector E (scaled by 256).
    static const int16_t k_s[POS_SD_SPIN_STEPS][2] = {
        { 0, -256 },    //   0 deg (12 o'clock)
        { 222, -128 },  //  60 deg
        { 222, 128 },   // 120 deg
        { 0, 256 },     // 180 deg
        { -222, 128 },  // 240 deg
        { -222, -128 }, // 300 deg
    };
    static const int16_t k_e[POS_SD_SPIN_STEPS][2] = {
        { 241, 88 },    // 110 deg
        { 44, 252 },    // 170 deg
        { -196, 165 },  // 230 deg
        { -241, -88 },  // 290 deg
        { -44, -252 },  // 350 deg
        { 196, -165 },  //  50 deg
    };
    const int idx = ((step % POS_SD_SPIN_STEPS) + POS_SD_SPIN_STEPS) % POS_SD_SPIN_STEPS;
    const int sx = k_s[idx][0], sy = k_s[idx][1];
    const int ex = k_e[idx][0], ey = k_e[idx][1];
    // Clockwise sweep < 180 deg: cross(S, P) >= 0 && cross(P, E) >= 0.
    return (sx * dy - sy * dx) >= 0 && (dx * ey - dy * ex) >= 0;
}

static const PosSdWord k_words[] = {
    { "专注", 62, 120, 36, false, 7, false, false },
    { "EXPLORE", 242, 124, 28, true, 9, false, false },
    { "微光", 500, 114, 44, true, 4, false, false },

    { "思考", 50, 186, 52, true, 3, false, false },
    { "纸感阅读", 232, 194, 30, true, 0, true, false },
    { "自由", 504, 188, 48, true, 2, false, false },

    { "安静", 66, 276, 32, false, 8, false, false },
    { "沉浸", 220, 260, 72, true, 1, false, false },
    { "SLOW", 482, 276, 34, false, 7, false, false },

    { "灵感", 54, 362, 48, true, 4, false, false },
    { "克制", 236, 370, 34, false, 6, false, false },
    { "好奇心", 410, 358, 54, true, 2, false, false },

    { "造物", 72, 436, 34, false, 8, false, false },
    { "KEEP READING", 206, 442, 24, true, 8, false, false },
    { "极简", 496, 432, 42, true, 5, false, false },

    { "保持热爱", 0, 496, 104, true, 0, false, true },

    { "沉淀", 64, 626, 46, true, 3, false, false },
    { "奔赴山海", 232, 630, 34, true, 0, true, false },
    { "FLOW", 500, 632, 34, false, 7, false, false },

    { "独立", 54, 704, 56, true, 2, false, false },
    { "光阴", 242, 714, 36, false, 7, false, false },
    { "清醒", 416, 698, 68, true, 1, false, false },

    { "匠心", 68, 798, 42, true, 5, false, false },
    { "从容", 236, 790, 62, true, 2, false, false },
    { "CODE", 472, 800, 38, true, 6, false, false },

    { "记录", 54, 882, 48, true, 4, false, false },
    { "纸上世界", 232, 890, 30, true, 0, true, false },
    { "生长", 496, 880, 50, true, 3, false, false },

    { "留白", 80, 968, 36, false, 6, false, false },
    { "远行", 252, 958, 56, true, 2, false, false },
    { "静谧", 482, 966, 38, false, 7, false, false },

    { "E-INK", 92, 1042, 26, true, 9, false, false },
    { "慢下来", 276, 1036, 34, false, 6, false, false },
    { "知行", 498, 1036, 36, false, 5, false, false },
};

static const PosSdDot k_dots[] = {
    { 194, 152, 4, 9 },
    { 444, 290, 3, 9 },
    { 166, 456, 3, 9 },
    { 464, 650, 4, 9 },
    { 354, 738, 3, 9 },
    { 192, 988, 4, 9 },
};

const PosSdWord* pos_shutdown_words(int* count) {
    if (count != NULL) *count = (int)(sizeof(k_words) / sizeof(k_words[0]));
    return k_words;
}

const PosSdDot* pos_shutdown_dots(int* count) {
    if (count != NULL) *count = (int)(sizeof(k_dots) / sizeof(k_dots[0]));
    return k_dots;
}

const char* pos_shutdown_hint(PosShutdownReason reason) {
    switch (reason) {
        case PosShutdownPmu: return POS_SD_TEXT_HINT_PMU;
        case PosShutdownBattery: return POS_SD_TEXT_HINT_BATTERY;
        default: return POS_SD_TEXT_HINT_KEY;  // key, idle
    }
}

bool pos_shutdown_hint_strong(PosShutdownReason reason) {
    return reason == PosShutdownPmu || reason == PosShutdownBattery;
}

const char* pos_shutdown_reason_tag(PosShutdownReason reason) {
    switch (reason) {
        case PosShutdownPmu: return "pmu";
        case PosShutdownIdle: return "idle";
        case PosShutdownBattery: return "battery";
        default: return "key";
    }
}

bool pos_shutdown_battery_text(bool valid, uint8_t percent, char* buf, size_t size) {
    if (buf == NULL || size == 0) return false;
    buf[0] = '\0';
    if (!valid || percent > 100) return false;
    const int n = snprintf(buf, size, "电量 %u%%", (unsigned)percent);
    if (n < 0 || (size_t)n >= size) {
        buf[0] = '\0';
        return false;
    }
    return true;
}
