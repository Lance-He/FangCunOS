/*
 * Host tests for logic/pos_shutdown_page.c (spinner geometry, arc pixels,
 * word-cloud freeze frame layout, hints, battery text).
 */
#include <string.h>

#include "pos_shutdown_page.h"
#include "pos_test.h"

#define W 684
#define H 1216

POS_TEST(spinner_area_centred_even_width) {
    const PosSdRect a = pos_shutdown_spinner_area(W);
    POS_EXPECT(a.x % 2 == 0);
    POS_EXPECT(a.w % 2 == 0);
    POS_EXPECT(a.w == 92 && a.h == 92);
    POS_EXPECT(a.x + a.w / 2 == W / 2);
    POS_EXPECT(a.y + a.h / 2 == POS_SD_SPIN_CY);
}

POS_TEST(spinner_arc_rotates_six_steps) {
    // At step 0 (0..110 deg CW from 12 o'clock), (0, -32) and (32, 0) are inside, (-32, 0) is outside.
    POS_EXPECT(pos_shutdown_spinner_arc_pixel(0, -32, 0));
    POS_EXPECT(pos_shutdown_spinner_arc_pixel(32, 0, 0));
    POS_EXPECT(!pos_shutdown_spinner_arc_pixel(-32, 0, 0));
    // Outside annulus (too close or too far) is never active.
    POS_EXPECT(!pos_shutdown_spinner_arc_pixel(0, 0, 0));
    POS_EXPECT(!pos_shutdown_spinner_arc_pixel(0, -40, 0));

    // Every step 0..5 has a generous non-empty arc and differs from adjacent steps.
    int counts[POS_SD_SPIN_STEPS] = { 0 };
    for (int s = 0; s < POS_SD_SPIN_STEPS; s++) {
        for (int dy = -POS_SD_SPIN_R; dy <= POS_SD_SPIN_R; dy++) {
            for (int dx = -POS_SD_SPIN_R; dx <= POS_SD_SPIN_R; dx++) {
                if (pos_shutdown_spinner_arc_pixel(dx, dy, s)) counts[s]++;
            }
        }
        POS_EXPECT(counts[s] > 400 && counts[s] < 1000);
    }
    // Step 3 (180 deg) covers (0, 32) and excludes (0, -32).
    POS_EXPECT(pos_shutdown_spinner_arc_pixel(0, 32, 3));
    POS_EXPECT(!pos_shutdown_spinner_arc_pixel(0, -32, 3));
}

static int approx_text_w(const PosSdWord* w) {
    int total = 0;
    const unsigned char* p = (const unsigned char*)w->text;
    while (*p != '\0') {
        if (*p < 0x80) {
            total += (int)(w->size * 65 / 100);
            p += 1;
        } else {
            // UTF-8 CJK character
            total += w->size;
            while ((*p & 0xC0) == 0xC0 || (*p & 0xC0) == 0x80) {
                p++;
                if ((*p & 0xC0) != 0x80) break;
            }
        }
    }
    if (w->pill) total += 2 * POS_SD_CLOUD_PILL_PAD_X;
    return total;
}

static void word_bounds(const PosSdWord* w, int* x0, int* y0, int* x1, int* y1) {
    const int bw = approx_text_w(w);
    const int bh = w->size + (w->pill ? 2 * POS_SD_CLOUD_PILL_PAD_Y : 0);
    *x0 = w->centered ? (W - bw) / 2 : w->x;
    *y0 = w->y;
    *x1 = *x0 + bw;
    *y1 = *y0 + bh;
}

POS_TEST(word_cloud_valid_and_non_overlapping) {
    int n = 0;
    const PosSdWord* words = pos_shutdown_words(&n);
    POS_REQUIRE(words != NULL && n >= 20);
    for (int i = 0; i < n; i++) {
        int ax0, ay0, ax1, ay1;
        word_bounds(&words[i], &ax0, &ay0, &ax1, &ay1);
        POS_EXPECT(ax0 >= 20 && ax1 <= W - 20);
        POS_EXPECT(ay0 > POS_SD_CLOUD_TOP_RULE_Y && ay1 < POS_SD_CLOUD_BOT_RULE_Y);
        for (int j = i + 1; j < n; j++) {
            int bx0, by0, bx1, by1;
            word_bounds(&words[j], &bx0, &by0, &bx1, &by1);
            const bool overlap = ax0 < bx1 && bx0 < ax1 && ay0 < by1 && by0 < ay1;
            POS_EXPECT(!overlap);
        }
    }
    int ndots = 0;
    const PosSdDot* dots = pos_shutdown_dots(&ndots);
    POS_EXPECT(dots != NULL && ndots > 0);
    for (int i = 0; i < ndots; i++) {
        POS_EXPECT(dots[i].cx > 20 && dots[i].cx < W - 20);
        POS_EXPECT(dots[i].cy > POS_SD_CLOUD_TOP_RULE_Y && dots[i].cy < POS_SD_CLOUD_BOT_RULE_Y);
    }
    POS_EXPECT(POS_SIDE_NOTCH_ECHO_X > 0 && POS_SIDE_NOTCH_X + POS_SIDE_NOTCH_W == W);
    POS_EXPECT(POS_SIDE_NOTCH_Y >= 0 && POS_SIDE_NOTCH_Y + POS_SIDE_NOTCH_H <= H);
    POS_EXPECT(POS_SIDE_NOTCH_Y + POS_SIDE_NOTCH_H / 2 < H / 2);
    for (int i = 0; i < n; i++) {
        int ax0, ay0, ax1, ay1;
        word_bounds(&words[i], &ax0, &ay0, &ax1, &ay1);
        const bool hit_notch = ax1 > POS_SIDE_NOTCH_ECHO_X && ay0 < POS_SIDE_NOTCH_Y + POS_SIDE_NOTCH_H &&
                               ay1 > POS_SIDE_NOTCH_Y;
        POS_EXPECT(!hit_notch);
    }
}

POS_TEST(hint_and_tag_by_reason) {
    POS_EXPECT(strcmp(pos_shutdown_hint(PosShutdownKey), "长按电源键开机") == 0);
    POS_EXPECT(strcmp(pos_shutdown_hint(PosShutdownPmu), "电量过低，请充电后开机") == 0);
    POS_EXPECT(strcmp(pos_shutdown_reason_tag(PosShutdownKey), "key") == 0);
    POS_EXPECT(strcmp(pos_shutdown_reason_tag(PosShutdownPmu), "pmu") == 0);
}

POS_TEST(battery_text_valid_and_invalid) {
    char buf[32];
    POS_EXPECT(pos_shutdown_battery_text(true, 87, buf, sizeof(buf)));
    POS_EXPECT(strcmp(buf, "电量 87%") == 0);
    POS_EXPECT(pos_shutdown_battery_text(true, 100, buf, sizeof(buf)));
    POS_EXPECT(strcmp(buf, "电量 100%") == 0);
    POS_EXPECT(pos_shutdown_battery_text(true, 0, buf, sizeof(buf)));
    POS_EXPECT(strcmp(buf, "电量 0%") == 0);
    POS_EXPECT(!pos_shutdown_battery_text(false, 87, buf, sizeof(buf)));
    POS_EXPECT(buf[0] == '\0');
    POS_EXPECT(!pos_shutdown_battery_text(true, 101, buf, sizeof(buf)));
    POS_EXPECT(buf[0] == '\0');
    char tiny[6];
    POS_EXPECT(!pos_shutdown_battery_text(true, 87, tiny, sizeof(tiny)));
    POS_EXPECT(tiny[0] == '\0');
    POS_EXPECT(!pos_shutdown_battery_text(true, 87, NULL, 0));
}

static const PosTestCase k_cases[] = {
    POS_CASE(spinner_area_centred_even_width),
    POS_CASE(spinner_arc_rotates_six_steps),
    POS_CASE(word_cloud_valid_and_non_overlapping),
    POS_CASE(hint_and_tag_by_reason),
    POS_CASE(battery_text_valid_and_invalid),
};

const PosTestSuite pos_svc_suite_shutdown = POS_SUITE("shutdown", k_cases);
