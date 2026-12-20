/*
 * PicoOS M1 test firmware: concurrency stress test (M1 spec §8.2).
 *
 * Verifies the board lock: refreshes and touch resets run at the same time and the
 * IO-expander outputs never show VCOM_EN driven or the touch reset held outside a
 * scan / reset pulse. Three pos_thread threads (so pos_core is exercised too):
 *   A  present() in a loop, Fast (area) and Page (whole screen) alternating, new
 *      content every time;
 *   B  pos_hal_touch_sleep() -> pos_hal_touch_wake(), 30 ms apart;
 *   C  pos_hal_board_ioe_state() every 10 ms, checking vcom_en == false and
 *      tp_rst_released == true.
 */
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "esp_log.h"
#include "m1.h"
#include "m1_text.h"
#include "pos_status.h"
#include "pos_thread.h"

static const char* TAG = M1_TAG;

#define STRESS_JOIN_MS 15000
#define STRESS_B_GAP_MS 30
#define STRESS_C_PERIOD_MS 10
#define STRESS_MAX_VIOLATION_LOGS 8

#define AREA_X 24
#define AREA_Y 300
#define AREA_W 636
#define AREA_H 300

typedef struct {
    atomic_bool stop;
    // Thread A
    uint32_t presents;
    uint32_t present_errors;
    int64_t last_present_end_ms;
    // Thread B
    uint32_t resets;
    uint32_t reset_errors;
    // Thread C
    uint32_t checks;
    uint32_t check_errors;
    uint32_t violations;
} StressCtx;

static void draw_round(uint32_t n, bool page) {
    if (page) {
        const int w = m1_text_width();
        const int h = m1_text_height();
        m1_text_clear(M1_WHITE);
        m1_text_drawf(24, 40, 6, M1_BLACK, "STRESS %lu", (unsigned long)n);
        m1_text_checker(24, 160, w - 48, h - 240, 32 + (int)(n % 5) * 8, M1_BLACK, (uint8_t)(n % 16));
    } else {
        m1_text_fill(AREA_X, AREA_Y, AREA_W, AREA_H, M1_WHITE);
        m1_text_frame(AREA_X, AREA_Y, AREA_W, AREA_H, M1_BLACK);
        m1_text_drawf(AREA_X + 24, AREA_Y + 24, 6, M1_BLACK, "FAST %lu", (unsigned long)n);
        m1_text_fill(AREA_X + 24, AREA_Y + 140, (AREA_W - 48) * (int)(n % 10 + 1) / 10, 80, M1_BLACK);
    }
}

static int32_t thread_present(void* arg) {
    StressCtx* c = arg;
    const PosHalRect area = { AREA_X, AREA_Y, AREA_W, AREA_H };
    uint32_t n = 0;
    while (!atomic_load(&c->stop)) {
        n++;
        const bool page = (n % 2) == 0;
        draw_round(n, page);
        const esp_err_t err = page ? pos_hal_display_present(NULL, PosHalRefreshPage)
                                   : pos_hal_display_present(&area, PosHalRefreshFast);
        c->last_present_end_ms = m1_now_ms();
        if (err == ESP_OK) {
            c->presents++;
        } else {
            c->present_errors++;
            ESP_LOGE(TAG, "M1: stress present %lu failed: %s", (unsigned long)n, esp_err_to_name(err));
        }
    }
    return 0;
}

static int32_t thread_touch(void* arg) {
    StressCtx* c = arg;
    while (!atomic_load(&c->stop)) {
        esp_err_t err = pos_hal_touch_sleep();
        if (err == ESP_OK) err = pos_hal_touch_wake();
        if (err == ESP_OK) {
            c->resets++;
        } else {
            c->reset_errors++;
            ESP_LOGE(TAG, "M1: stress touch sleep/wake failed: %s", esp_err_to_name(err));
        }
        pos_delay_ms(STRESS_B_GAP_MS);
    }
    // Leave the touch chip awake whatever happened above.
    (void)pos_hal_touch_wake();
    return 0;
}

static int32_t thread_check(void* arg) {
    StressCtx* c = arg;
    while (!atomic_load(&c->stop)) {
        PosHalIoeState s;
        const esp_err_t err = pos_hal_board_ioe_state(&s);
        if (err != ESP_OK) {
            c->check_errors++;
        } else {
            c->checks++;
            if (s.vcom_en || !s.tp_rst_released) {
                c->violations++;
                if (c->violations <= STRESS_MAX_VIOLATION_LOGS) {
                    ESP_LOGE(TAG, "M1: stress violation vcom_en=%d tp_rst_released=%d in=0x%04X out=0x%04X cfg=0x%04X",
                             s.vcom_en ? 1 : 0, s.tp_rst_released ? 1 : 0, s.raw_input, s.raw_output,
                             s.raw_config);
                }
            }
        }
        pos_delay_ms(STRESS_C_PERIOD_MS);
    }
    return 0;
}

static PosThread* start(const char* name, uint32_t stack, PosThreadFn fn, StressCtx* ctx) {
    const PosThreadConfig cfg = {
        .name = name,
        .stack_size = stack,
        .priority = PosPriorityNormal,
        .core = POS_CORE_ANY,
        .app_id = POS_APP_NONE,
    };
    PosThread* t = pos_thread_start(&cfg, fn, ctx);
    if (t == NULL) ESP_LOGE(TAG, "M1: stress cannot start thread %s", name);
    return t;
}

static bool finish(PosThread* t, const char* name) {
    if (t == NULL) return false;
    int32_t code = -1;
    const PosStatus st = pos_thread_join(t, STRESS_JOIN_MS, &code);
    if (st != PosOk) {
        // Leave the handle alone: the thread is still running and still uses it.
        ESP_LOGE(TAG, "M1: stress thread %s join: %s", name, pos_status_name(st));
        return false;
    }
    pos_thread_free(t);
    return code == 0;
}

void m1_stress_run(uint32_t duration_ms, M1StressResult* out) {
    static StressCtx s_ctx;  // static: a thread that fails to join keeps using it
    memset(out, 0, sizeof(*out));
    memset(&s_ctx, 0, sizeof(s_ctx));
    atomic_init(&s_ctx.stop, false);

    const uint32_t denied_before = pos_hal_board_guard_denied();
    ESP_LOGI(TAG, "M1: stress start (%lu ms)", (unsigned long)duration_ms);

    PosThread* a = start("m1_present", 8192, thread_present, &s_ctx);
    PosThread* b = start("m1_touch", 4096, thread_touch, &s_ctx);
    PosThread* c = start("m1_ioe", 4096, thread_check, &s_ctx);

    pos_delay_ms(duration_ms);
    atomic_store(&s_ctx.stop, true);

    const bool joined_a = finish(a, "m1_present");
    const bool joined_b = finish(b, "m1_touch");
    const bool joined_c = finish(c, "m1_ioe");

    PosHalTouch touch;
    out->touch_ok = pos_hal_touch_read(&touch) == ESP_OK;
    out->presents = s_ctx.presents;
    out->present_errors = s_ctx.present_errors;
    out->last_present_end_ms = s_ctx.last_present_end_ms;
    out->resets = s_ctx.resets;
    out->reset_errors = s_ctx.reset_errors;
    out->checks = s_ctx.checks;
    out->check_errors = s_ctx.check_errors;
    out->violations = s_ctx.violations;
    out->denied_delta = pos_hal_board_guard_denied() - denied_before;
    out->pass = joined_a && joined_b && joined_c && out->presents > 0 && out->present_errors == 0 &&
                out->resets > 0 && out->reset_errors == 0 && out->checks > 0 && out->check_errors == 0 &&
                out->violations == 0 && out->touch_ok && out->denied_delta == 0;
}
