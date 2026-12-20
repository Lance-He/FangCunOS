/*
 * Breadcrumbs and task-watchdog record across abnormal resets (fc_hal_diag.h).
 */
#include "fc_hal_diag.h"

#include <string.h>

#include "esp_attr.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define CRUMB_MAGIC 0x46434442u  // "FCDB"

typedef struct {
    uint32_t magic;
    char where[24];
    uint32_t where_ms;
    uint32_t twdt_hits;
    uint32_t twdt_ms;
    char twdt_task[2][16];
} Crumbs;

static RTC_NOINIT_ATTR Crumbs s_rtc;
static FcHalCrumbs s_prev;
static bool s_taken;
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;

static uint32_t now_ms(void) { return (uint32_t)(esp_timer_get_time() / 1000); }

static void take_once(void) {
    if (s_taken) return;
    s_taken = true;
    memset(&s_prev, 0, sizeof(s_prev));
    if (s_rtc.magic == CRUMB_MAGIC) {
        s_prev.valid = true;
        memcpy(s_prev.where, s_rtc.where, sizeof(s_prev.where));
        s_prev.where[sizeof(s_prev.where) - 1] = '\0';
        s_prev.where_ms = s_rtc.where_ms;
        s_prev.twdt_hits = s_rtc.twdt_hits;
        s_prev.twdt_ms = s_rtc.twdt_ms;
        for (int i = 0; i < 2; i++) {
            memcpy(s_prev.twdt_task[i], s_rtc.twdt_task[i], sizeof(s_prev.twdt_task[i]));
            s_prev.twdt_task[i][sizeof(s_prev.twdt_task[i]) - 1] = '\0';
        }
    }
    memset(&s_rtc, 0, sizeof(s_rtc));
    s_rtc.magic = CRUMB_MAGIC;
}

void fc_hal_crumb(const char* where) {
    if (where == NULL) return;
    portENTER_CRITICAL_SAFE(&s_mux);
    take_once();
    size_t n = strlen(where);
    if (n > sizeof(s_rtc.where) - 1) n = sizeof(s_rtc.where) - 1;
    memcpy(s_rtc.where, where, n);
    s_rtc.where[n] = '\0';
    s_rtc.where_ms = now_ms();
    portEXIT_CRITICAL_SAFE(&s_mux);
}

void fc_hal_crumbs_previous(FcHalCrumbs* out) {
    portENTER_CRITICAL_SAFE(&s_mux);
    take_once();
    portEXIT_CRITICAL_SAFE(&s_mux);
    if (out != NULL) *out = s_prev;
}

// Called by ESP-IDF from the task watchdog interrupt (weak hook in task_wdt.c),
// before it prints its report. Records which tasks hold the two cores.
void IRAM_ATTR esp_task_wdt_isr_user_handler(void) {
    if (s_rtc.magic != CRUMB_MAGIC) return;  // not set up yet this boot
    s_rtc.twdt_hits++;
    s_rtc.twdt_ms = now_ms();
    for (int core = 0; core < 2 && core < portNUM_PROCESSORS; core++) {
        TaskHandle_t t = xTaskGetCurrentTaskHandleForCore(core);
        const char* name = t != NULL ? pcTaskGetName(t) : "-";
        size_t n = 0;
        while (name != NULL && name[n] != '\0' && n < sizeof(s_rtc.twdt_task[core]) - 1) {
            s_rtc.twdt_task[core][n] = name[n];
            n++;
        }
        s_rtc.twdt_task[core][n] = '\0';
    }
}
