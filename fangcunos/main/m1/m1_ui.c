/*
 * FangCunOS M1 test firmware: interactive phase (M1 spec §8.3) and the power-key-only
 * loop used when the safety gate failed.
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "m1.h"
#include "m1_text.h"

static const char* TAG = M1_TAG;

#define LONG_PRESS_MS 800
#define KEY_RELEASE_WAIT_MS 800
#define CARD_POLL_MS 500
#define TOUCH_WAIT_MS 50
#define DOT_SIZE 16
#define MAX_EVENTS_PER_POLL 8

// Layout (logical 684 x 1216).
#define STATUS_Y 130
#define STATUS_H 250
#define DRAW_Y 400
#define DRAW_H 680

typedef struct {
    FcHalSleepMode tier;
    FcHalPowerStatus power;
    FcHalCardInfo card;
    char last[40];
    // touch / key press tracking
    bool was_touched;
    FcHalKey press_key;
    int64_t press_ms;
    bool long_logged;
    // timers
    int64_t ignore_key_until;
    int64_t last_activity;
    int64_t last_pmu_poll;
    int64_t last_card_poll;
} UiState;

static UiState s_ui;

static const char* key_name(FcHalKey key) {
    switch (key) {
        case FcHalKeyLeft: return "left";
        case FcHalKeyMiddle: return "middle";
        case FcHalKeyRight: return "right";
        default: return "none";
    }
}

/* ---- Journal ----
 *
 * The USB console goes silent once the chip has been in light sleep, and a soft
 * sleep or power-off ends the log altogether, so the serial log cannot show what
 * happened after a lock. Each lock and each wake is therefore appended to a file
 * on the TF card, and the file is printed and deleted at the next boot. A line
 * that survives a soft sleep or power-off also shows that the card was synced
 * before the host lost power.
 */

#define JOURNAL_PATH "/sdcard/FangCun/m1_journal.txt"

static void journal_append(const char* text) {
    FcHalCardInfo info;
    if (fc_hal_storage_info(&info) != ESP_OK || !info.mounted) return;
    FILE* f = fopen(JOURNAL_PATH, "a");
    if (f == NULL) {
        ESP_LOGW(TAG, "M1: journal open failed");
        return;
    }
    fprintf(f, "up=%lld %s\n", (long long)m1_now_ms(), text);
    if (fclose(f) != 0) ESP_LOGW(TAG, "M1: journal close failed");
}

static void journal_replay(void) {
    FcHalCardInfo info;
    if (m1_card_info(&info) != ESP_OK || !info.mounted) {
        ESP_LOGI(TAG, "M1: journal skipped (no card)");
        return;
    }
    FILE* f = fopen(JOURNAL_PATH, "r");
    if (f == NULL) {
        ESP_LOGI(TAG, "M1: journal none");
        return;
    }
    char line[96];
    int lines = 0;
    while (fgets(line, sizeof(line), f) != NULL) {
        line[strcspn(line, "\r\n")] = '\0';
        if (line[0] == '\0') continue;
        ESP_LOGI(TAG, "M1: journal %s", line);
        lines++;
    }
    fclose(f);
    if (remove(JOURNAL_PATH) != 0) ESP_LOGW(TAG, "M1: journal remove failed");
    ESP_LOGI(TAG, "M1: journal end lines=%d", lines);
}

/* ---- Drawing ---- */

static void draw_status(void) {
    const int w = m1_text_width();
    m1_text_fill(0, STATUS_Y, w, STATUS_H, M1_WHITE);
    int y = STATUS_Y + 10;
    m1_text_drawf(24, y, 5, M1_BLACK, "TIER: %s", m1_tier_name(s_ui.tier));
    y += M1_TEXT_LINE(5) + 10;
    if (s_ui.power.valid) {
        m1_text_drawf(24, y, 4, M1_BLACK, "BAT: %u MV %u%%", s_ui.power.battery_mv,
                      s_ui.power.soc_permille / 10u);
    } else {
        m1_text_draw(24, y, 4, M1_BLACK, "BAT: UNKNOWN");
    }
    y += M1_TEXT_LINE(4) + 10;
    if (!s_ui.card.present) {
        m1_text_draw(24, y, 4, M1_BLACK, "CARD: NONE");
    } else if (s_ui.card.mounted) {
        m1_text_drawf(24, y, 4, M1_BLACK, "CARD: %llu MB FREE",
                      (unsigned long long)(s_ui.card.free_bytes / (1024u * 1024u)));
    } else if (s_ui.card.needs_format) {
        m1_text_draw(24, y, 4, M1_BLACK, "CARD: NO FAT");
    } else {
        m1_text_draw(24, y, 4, M1_BLACK, "CARD: NOT MOUNTED");
    }
    y += M1_TEXT_LINE(4) + 10;
    m1_text_drawf(24, y, 4, M1_BLACK, "LAST: %s", s_ui.last);
}

static void draw_page(void) {
    const int w = m1_text_width();
    m1_text_clear(M1_WHITE);
    m1_text_draw(24, 40, 7, M1_BLACK, "FANGCUNOS M1");
    draw_status();
    m1_text_frame(24, DRAW_Y, w - 48, DRAW_H, M1_BLACK);
    m1_text_draw(36, DRAW_Y + 12, 3, M1_DARK, "TOUCH HERE TO DRAW");
    int y = DRAW_Y + DRAW_H + 24;
    m1_text_draw(24, y, 3, M1_BLACK, "LEFT KEY: CARD   MID KEY: REDRAW");
    y += M1_TEXT_LINE(3);
    m1_text_draw(24, y, 3, M1_BLACK, "RIGHT KEY: TIER  POWER: LOCK");
}

static void draw_lock_page(FcHalSleepMode tier) {
    const int w = m1_text_width();
    const int h = m1_text_height();
    m1_text_clear(M1_WHITE);
    const char* title = "LOCKED";
    m1_text_draw((w - m1_text_measure(title, 10)) / 2, h / 2 - M1_TEXT_LINE(10), 10, M1_BLACK, title);
    char line[24];
    snprintf(line, sizeof(line), "TIER %s", m1_tier_name(tier));
    m1_text_draw((w - m1_text_measure(line, 5)) / 2, h / 2 + 20, 5, M1_DARK, line);
}

static void read_status(void) {
    (void)fc_hal_power_status(&s_ui.power);
    FcHalCardInfo info;
    if (m1_card_info(&info) == ESP_OK) s_ui.card = info;
}

static void present_status(void) {
    draw_status();
    const FcHalRect area = { 0, STATUS_Y, (int16_t)m1_text_width(), STATUS_H };
    const esp_err_t err = fc_hal_display_present(&area, FcHalRefreshFast);
    if (err != ESP_OK) ESP_LOGW(TAG, "M1: status present %s", esp_err_to_name(err));
}

static void present_page_from_white(void) {
    (void)fc_hal_display_clear();
    read_status();
    draw_page();
    const esp_err_t err = fc_hal_display_present_from_white();
    if (err != ESP_OK) ESP_LOGW(TAG, "M1: page present %s", esp_err_to_name(err));
}

/* ---- Lock ---- */

static void do_lock(FcHalSleepMode tier) {
    ESP_LOGI(TAG, "M1: lock tier=%s", m1_tier_name(tier));
    (void)fc_hal_display_clear();
    draw_lock_page(tier);
    (void)fc_hal_display_present_from_white();
    (void)fc_hal_power_wait_key_release(KEY_RELEASE_WAIT_MS);

    char note[48];
    snprintf(note, sizeof(note), "lock tier=%s", m1_tier_name(tier));
    journal_append(note);

    FcHalWake wake = FcHalWakeNone;
    const esp_err_t err = fc_hal_power_sleep(tier, fc_hal_imu_ready(), &wake);
    if (tier == FcHalSleepLight && err == ESP_OK) {
        const char* source = wake == FcHalWakeKey ? "key" : (wake == FcHalWakePickup ? "pickup" : "none");
        ESP_LOGI(TAG, "M1: wake source=%s", source);
        snprintf(note, sizeof(note), "wake source=%s", source);
        snprintf(s_ui.last, sizeof(s_ui.last), "WAKE %s",
                 wake == FcHalWakeKey ? "KEY" : (wake == FcHalWakePickup ? "PICKUP" : "NONE"));
    } else {
        // Soft / off only come back on failure.
        ESP_LOGE(TAG, "M1: lock FAIL %s", esp_err_to_name(err));
        snprintf(note, sizeof(note), "lock FAIL %s", esp_err_to_name(err));
        snprintf(s_ui.last, sizeof(s_ui.last), "LOCK FAIL");
    }
    // After a failed soft sleep / power-off the card is unmounted and this is a no-op.
    journal_append(note);
    fc_hal_power_drain_events();
    present_page_from_white();
    const int64_t now = m1_now_ms();
    s_ui.ignore_key_until = now + M1_KEY_IGNORE_MS;
    s_ui.last_activity = now;
}

/* ---- Input ---- */

static void on_key_short(FcHalKey key) {
    switch (key) {
        case FcHalKeyLeft: {
            ESP_LOGI(TAG, "M1: key left");
            FcHalCardInfo info;
            esp_err_t err = m1_card_info(&info);
            if (err == ESP_OK && info.present && !info.mounted) {
                err = fc_hal_storage_mount();
                if (err != ESP_OK) ESP_LOGW(TAG, "M1: mount %s", esp_err_to_name(err));
                err = m1_card_info(&info);
            }
            if (err == ESP_OK) {
                m1_log_card(&info);
                s_ui.card = info;
            } else {
                ESP_LOGE(TAG, "M1: T card FAIL %s", esp_err_to_name(err));
            }
            snprintf(s_ui.last, sizeof(s_ui.last), "KEY LEFT");
            present_status();
            break;
        }
        case FcHalKeyMiddle:
            ESP_LOGI(TAG, "M1: key middle");
            snprintf(s_ui.last, sizeof(s_ui.last), "KEY MIDDLE");
            read_status();
            draw_page();
            (void)fc_hal_display_present(NULL, FcHalRefreshFull);
            break;
        case FcHalKeyRight:
            s_ui.tier = (FcHalSleepMode)((s_ui.tier + 1) % 3);
            ESP_LOGI(TAG, "M1: key right tier=%s", m1_tier_name(s_ui.tier));
            snprintf(s_ui.last, sizeof(s_ui.last), "KEY RIGHT");
            present_status();
            break;
        default:
            break;
    }
}

static void on_screen_tap(int x, int y) {
    ESP_LOGI(TAG, "M1: touch x=%d y=%d", x, y);
    const int x0 = x - DOT_SIZE / 2;
    const int y0 = y - DOT_SIZE / 2;
    m1_text_fill(x0, y0, DOT_SIZE, DOT_SIZE, M1_BLACK);
    snprintf(s_ui.last, sizeof(s_ui.last), "TOUCH %d %d", x, y);
    draw_status();
    const FcHalRect dot = { (int16_t)(x0 - 2), (int16_t)(y0 - 2), DOT_SIZE + 4, DOT_SIZE + 4 };
    esp_err_t err = fc_hal_display_present(&dot, FcHalRefreshFast);
    if (err == ESP_OK) {
        const FcHalRect status = { 0, STATUS_Y, (int16_t)m1_text_width(), STATUS_H };
        err = fc_hal_display_present(&status, FcHalRefreshFast);
    }
    if (err != ESP_OK) ESP_LOGW(TAG, "M1: touch present %s", esp_err_to_name(err));
}

static void handle_touch(const FcHalTouch* t, int64_t now) {
    if (t->touched && !s_ui.was_touched) {
        // Press.
        s_ui.press_ms = now;
        s_ui.long_logged = false;
        s_ui.press_key = t->key;
        s_ui.last_activity = now;
        if (t->key == FcHalKeyNone) {
            for (int i = 0; i < FC_HAL_TOUCH_MAX_POINTS; i++) {
                const FcHalTouchPoint* p = &t->points[i];
                if (!p->active) continue;
                if (p->y < m1_text_height()) on_screen_tap(p->x, p->y);
                break;
            }
        }
    } else if (t->touched && s_ui.press_key != FcHalKeyNone && !s_ui.long_logged &&
               now - s_ui.press_ms >= LONG_PRESS_MS) {
        s_ui.long_logged = true;
        s_ui.last_activity = now;
        ESP_LOGI(TAG, "M1: key %s long", key_name(s_ui.press_key));
        // Shown while the finger is still down, so a long press is visible on the panel.
        snprintf(s_ui.last, sizeof(s_ui.last), "KEY %s LONG",
                 s_ui.press_key == FcHalKeyLeft ? "LEFT" : (s_ui.press_key == FcHalKeyMiddle ? "MIDDLE" : "RIGHT"));
        present_status();
    } else if (!t->touched && s_ui.was_touched) {
        // Release.
        s_ui.last_activity = now;
        if (s_ui.press_key != FcHalKeyNone && !s_ui.long_logged) on_key_short(s_ui.press_key);
        s_ui.press_key = FcHalKeyNone;
    }
    s_ui.was_touched = t->touched;
}

static void poll_power(int64_t now) {
    if (now - s_ui.last_pmu_poll < M1_PMU_POLL_MS) return;
    s_ui.last_pmu_poll = now;
    bool lock = false;
    FcHalPowerEvent ev;
    for (int i = 0; i < MAX_EVENTS_PER_POLL && fc_hal_power_next_event(&ev); i++) {
        if (ev.type != FcHalPowerEventKeyShort) continue;
        if (now < s_ui.ignore_key_until) {
            ESP_LOGI(TAG, "M1: ignore power key short (boot / wake window)");
        } else {
            lock = true;
        }
    }
    if (lock) do_lock(s_ui.tier);
}

static void poll_card(int64_t now) {
    if (now - s_ui.last_card_poll < CARD_POLL_MS) return;
    s_ui.last_card_poll = now;
    FcHalCardInfo info;
    if (fc_hal_storage_info(&info) != ESP_OK) return;  // probe still running
    if (s_ui.card.present && !info.present) {
        ESP_LOGI(TAG, "M1: card removed");
        s_ui.card = info;
        s_ui.last_activity = now;
        present_status();
    } else if (!s_ui.card.present && info.present) {
        const esp_err_t err = fc_hal_storage_mount();
        if (err != ESP_OK) ESP_LOGW(TAG, "M1: mount %s", esp_err_to_name(err));
        if (m1_card_info(&info) != ESP_OK) info.mounted = false;
        ESP_LOGI(TAG, "M1: card inserted mounted=%d", info.mounted ? 1 : 0);
        s_ui.card = info;
        s_ui.last_activity = m1_now_ms();
        present_status();
    } else {
        s_ui.card = info;
    }
}

void m1_ui_run(void) {
    memset(&s_ui, 0, sizeof(s_ui));
    s_ui.tier = FcHalSleepLight;
    s_ui.press_key = FcHalKeyNone;
    snprintf(s_ui.last, sizeof(s_ui.last), "NONE");
    present_page_from_white();
    const int64_t start = m1_now_ms();
    s_ui.ignore_key_until = start + M1_KEY_IGNORE_MS;
    s_ui.last_activity = start;
    ESP_LOGI(TAG, "M1: interactive (tier=%s, auto off after %d min)", m1_tier_name(s_ui.tier),
             M1_IDLE_OFF_MS / 60000);
    journal_replay();

    for (;;) {
        const bool irq = fc_hal_touch_wait_irq(TOUCH_WAIT_MS);
        int64_t now = m1_now_ms();
        if ((irq || s_ui.was_touched) && fc_hal_touch_ready()) {
            FcHalTouch t;
            if (fc_hal_touch_read(&t) == ESP_OK) {
                handle_touch(&t, now);
                // A line held low without a touch must not turn this into a busy loop.
                if (irq && !t.touched && !s_ui.was_touched) vTaskDelay(pdMS_TO_TICKS(10));
            } else {
                vTaskDelay(pdMS_TO_TICKS(20));
            }
        } else if (irq) {
            vTaskDelay(pdMS_TO_TICKS(20));
        }

        now = m1_now_ms();
        poll_power(now);
        poll_card(m1_now_ms());

        now = m1_now_ms();
        if (now - s_ui.last_activity >= M1_IDLE_OFF_MS) {
            ESP_LOGI(TAG, "M1: idle 10 min, power off");
            do_lock(FcHalSleepOff);
        }
    }
}

void m1_power_only_loop(void) {
    if (!fc_hal_power_ready()) {
        ESP_LOGE(TAG, "M1: PMU not ready, cannot power off; parked");
        for (;;) vTaskDelay(pdMS_TO_TICKS(60000));
    }
    int64_t now = m1_now_ms();
    int64_t ignore_until = now + M1_KEY_IGNORE_MS;
    int64_t last_activity = now;
    int64_t last_poll = 0;
    ESP_LOGI(TAG, "M1: power key only (auto off after %d min)", M1_IDLE_OFF_MS / 60000);
    for (;;) {
        now = m1_now_ms();
        bool off = false;
        if (now - last_poll >= M1_PMU_POLL_MS) {
            last_poll = now;
            FcHalPowerEvent ev;
            for (int i = 0; i < MAX_EVENTS_PER_POLL && fc_hal_power_next_event(&ev); i++) {
                if (ev.type != FcHalPowerEventKeyShort) continue;
                if (now < ignore_until) {
                    ESP_LOGI(TAG, "M1: ignore power key short (boot window)");
                } else {
                    off = true;
                }
            }
        }
        if (!off && now - last_activity >= M1_IDLE_OFF_MS) {
            ESP_LOGI(TAG, "M1: idle 10 min, power off");
            off = true;
        }
        if (off) {
            ESP_LOGI(TAG, "M1: lock tier=%s", m1_tier_name(FcHalSleepOff));
            (void)fc_hal_power_wait_key_release(KEY_RELEASE_WAIT_MS);
            const esp_err_t err = fc_hal_power_sleep(FcHalSleepOff, false, NULL);
            ESP_LOGE(TAG, "M1: lock FAIL %s", esp_err_to_name(err));
            now = m1_now_ms();
            ignore_until = now + M1_KEY_IGNORE_MS;
            last_activity = now;
        }
        vTaskDelay(pdMS_TO_TICKS(50));
    }
}
