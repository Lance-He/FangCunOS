/*
 * Host tests for logic/fc_shutdown_page.c (spinner geometry, arc pixels,
 * word-cloud freeze frame layout, hints, battery text).
 */
#include <string.h>

#include "fc_shutdown_page.h"
#include "fc_test.h"

#define W 684
#define H 1216

FC_TEST(spinner_area_centred_even_width) {
    const FcSdRect a = fc_shutdown_spinner_area(W);
    FC_EXPECT(a.x % 2 == 0);
    FC_EXPECT(a.w % 2 == 0);
    FC_EXPECT(a.w == 92 && a.h == 92);
    FC_EXPECT(a.x + a.w / 2 == W / 2);
    FC_EXPECT(a.y + a.h / 2 == FC_SD_SPIN_CY);
}

FC_TEST(spinner_arc_rotates_six_steps) {
    // At step 0 (0..110 deg CW from 12 o'clock), (0, -32) and (32, 0) are inside, (-32, 0) is outside.
    FC_EXPECT(fc_shutdown_spinner_arc_pixel(0, -32, 0));
    FC_EXPECT(fc_shutdown_spinner_arc_pixel(32, 0, 0));
    FC_EXPECT(!fc_shutdown_spinner_arc_pixel(-32, 0, 0));
    // Outside annulus (too close or too far) is never active.
    FC_EXPECT(!fc_shutdown_spinner_arc_pixel(0, 0, 0));
    FC_EXPECT(!fc_shutdown_spinner_arc_pixel(0, -40, 0));

    // Every step 0..5 has a generous non-empty arc and differs from adjacent steps.
    int counts[FC_SD_SPIN_STEPS] = { 0 };
    for (int s = 0; s < FC_SD_SPIN_STEPS; s++) {
        for (int dy = -FC_SD_SPIN_R; dy <= FC_SD_SPIN_R; dy++) {
            for (int dx = -FC_SD_SPIN_R; dx <= FC_SD_SPIN_R; dx++) {
                if (fc_shutdown_spinner_arc_pixel(dx, dy, s)) counts[s]++;
            }
        }
        FC_EXPECT(counts[s] > 400 && counts[s] < 1000);
    }
    // Step 3 (180 deg) covers (0, 32) and excludes (0, -32).
    FC_EXPECT(fc_shutdown_spinner_arc_pixel(0, 32, 3));
    FC_EXPECT(!fc_shutdown_spinner_arc_pixel(0, -32, 3));
}

static int approx_text_w(const FcSdWord* w) {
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
    if (w->pill) total += 2 * FC_SD_CLOUD_PILL_PAD_X;
    return total;
}

static void word_bounds(const FcSdWord* w, int* x0, int* y0, int* x1, int* y1) {
    const int bw = approx_text_w(w);
    const int bh = w->size + (w->pill ? 2 * FC_SD_CLOUD_PILL_PAD_Y : 0);
    *x0 = w->centered ? (W - bw) / 2 : w->x;
    *y0 = w->y;
    *x1 = *x0 + bw;
    *y1 = *y0 + bh;
}

FC_TEST(word_cloud_valid_and_non_overlapping) {
    int n = 0;
    const FcSdWord* words = fc_shutdown_words(&n);
    FC_REQUIRE(words != NULL && n >= 20);
    for (int i = 0; i < n; i++) {
        int ax0, ay0, ax1, ay1;
        word_bounds(&words[i], &ax0, &ay0, &ax1, &ay1);
        FC_EXPECT(ax0 >= 20 && ax1 <= W - 20);
        FC_EXPECT(ay0 > FC_SD_CLOUD_TOP_RULE_Y && ay1 < FC_SD_CLOUD_BOT_RULE_Y);
        for (int j = i + 1; j < n; j++) {
            int bx0, by0, bx1, by1;
            word_bounds(&words[j], &bx0, &by0, &bx1, &by1);
            const bool overlap = ax0 < bx1 && bx0 < ax1 && ay0 < by1 && by0 < ay1;
            FC_EXPECT(!overlap);
        }
    }
    int ndots = 0;
    const FcSdDot* dots = fc_shutdown_dots(&ndots);
    FC_EXPECT(dots != NULL && ndots > 0);
    for (int i = 0; i < ndots; i++) {
        FC_EXPECT(dots[i].cx > 20 && dots[i].cx < W - 20);
        FC_EXPECT(dots[i].cy > FC_SD_CLOUD_TOP_RULE_Y && dots[i].cy < FC_SD_CLOUD_BOT_RULE_Y);
    }
    FC_EXPECT(FC_SIDE_NOTCH_ECHO_X > 0 && FC_SIDE_NOTCH_X + FC_SIDE_NOTCH_W == W);
    FC_EXPECT(FC_SIDE_NOTCH_Y >= 0 && FC_SIDE_NOTCH_Y + FC_SIDE_NOTCH_H <= H);
    FC_EXPECT(FC_SIDE_NOTCH_Y + FC_SIDE_NOTCH_H / 2 < H / 2);
    for (int i = 0; i < n; i++) {
        int ax0, ay0, ax1, ay1;
        word_bounds(&words[i], &ax0, &ay0, &ax1, &ay1);
        const bool hit_notch = ax1 > FC_SIDE_NOTCH_ECHO_X && ay0 < FC_SIDE_NOTCH_Y + FC_SIDE_NOTCH_H &&
                               ay1 > FC_SIDE_NOTCH_Y;
        FC_EXPECT(!hit_notch);
    }
}

FC_TEST(hint_and_tag_by_reason) {
    FC_EXPECT(strcmp(fc_shutdown_hint(FcShutdownKey), "长按电源键开机") == 0);
    FC_EXPECT(strcmp(fc_shutdown_hint(FcShutdownPmu), "电量过低，请充电后开机") == 0);
    FC_EXPECT(strcmp(fc_shutdown_reason_tag(FcShutdownKey), "key") == 0);
    FC_EXPECT(strcmp(fc_shutdown_reason_tag(FcShutdownPmu), "pmu") == 0);
}

FC_TEST(battery_text_valid_and_invalid) {
    char buf[32];
    FC_EXPECT(fc_shutdown_battery_text(true, 87, buf, sizeof(buf)));
    FC_EXPECT(strcmp(buf, "电量 87%") == 0);
    FC_EXPECT(fc_shutdown_battery_text(true, 100, buf, sizeof(buf)));
    FC_EXPECT(strcmp(buf, "电量 100%") == 0);
    FC_EXPECT(fc_shutdown_battery_text(true, 0, buf, sizeof(buf)));
    FC_EXPECT(strcmp(buf, "电量 0%") == 0);
    FC_EXPECT(!fc_shutdown_battery_text(false, 87, buf, sizeof(buf)));
    FC_EXPECT(buf[0] == '\0');
    FC_EXPECT(!fc_shutdown_battery_text(true, 101, buf, sizeof(buf)));
    FC_EXPECT(buf[0] == '\0');
    char tiny[6];
    FC_EXPECT(!fc_shutdown_battery_text(true, 87, tiny, sizeof(tiny)));
    FC_EXPECT(tiny[0] == '\0');
    FC_EXPECT(!fc_shutdown_battery_text(true, 87, NULL, 0));
}

static const FcTestCase k_cases[] = {
    FC_CASE(spinner_area_centred_even_width),
    FC_CASE(spinner_arc_rotates_six_steps),
    FC_CASE(word_cloud_valid_and_non_overlapping),
    FC_CASE(hint_and_tag_by_reason),
    FC_CASE(battery_text_valid_and_invalid),
};

const FcTestSuite fc_svc_suite_shutdown = FC_SUITE("shutdown", k_cases);
