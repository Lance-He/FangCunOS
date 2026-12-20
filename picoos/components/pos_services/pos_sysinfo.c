/*
 * System information for the desktop's "系统状态" pages (M2.2 spec §4.2).
 * Read-only: everything comes from ESP-IDF queries and the pos_hal getters.
 */
#include <string.h>

#include "esp_app_desc.h"
#include "esp_chip_info.h"
#include "esp_flash.h"
#include "esp_heap_caps.h"
#include "esp_idf_version.h"
#include "esp_mac.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "esp_private/esp_clk.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "pos_hal_board.h"
#include "pos_hal_display.h"
#include "pos_hal_power.h"
#include "pos_m22_logic.h"
#include "pos_svc_internal.h"
#include "pos_svc_util.h"

_Static_assert((int)ESP_RST_POWERON == (int)POS_RST_POWERON && (int)ESP_RST_SW == (int)POS_RST_SW && (int)ESP_RST_PANIC == (int)POS_RST_PANIC &&
                   (int)ESP_RST_INT_WDT == (int)POS_RST_INT_WDT && (int)ESP_RST_TASK_WDT == (int)POS_RST_TASK_WDT &&
                   (int)ESP_RST_WDT == (int)POS_RST_WDT && (int)ESP_RST_DEEPSLEEP == (int)POS_RST_DEEPSLEEP &&
                   (int)ESP_RST_USB == (int)POS_RST_USB && (int)ESP_RST_JTAG == (int)POS_RST_JTAG,
               "reset reason codes in pos_m22_logic.h");

#if !CONFIG_FREERTOS_GENERATE_RUN_TIME_STATS || !CONFIG_FREERTOS_RUN_TIME_STATS_USING_ESP_TIMER
#error "pos_sysinfo needs FreeRTOS run-time stats clocked by esp_timer (sdkconfig.defaults)"
#endif

static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static bool s_have_sample;
static uint64_t s_last_wall;
static uint64_t s_last_idle[2];
static uint32_t s_fw_bytes;      // cached: the running image does not change
static uint32_t s_fw_part_bytes;

// Size of the running app image from its headers (no hash check, a few small reads):
// header, segments, checksum padded to 16 bytes, SHA-256 if appended.
static void firmware_size(void) {
    if (s_fw_part_bytes != 0) return;
    const esp_partition_t* part = esp_ota_get_running_partition();
    if (part == NULL) return;
    uint8_t hdr[24];
    if (esp_partition_read(part, 0, hdr, sizeof(hdr)) != ESP_OK || hdr[0] != 0xE9) return;
    const unsigned segments = hdr[1];
    const bool hash = hdr[23] != 0;
    uint32_t off = sizeof(hdr);
    for (unsigned i = 0; i < segments && i < 16; i++) {
        uint32_t seg[2];
        if (esp_partition_read(part, off, seg, sizeof(seg)) != ESP_OK) return;
        if (seg[1] > part->size) return;
        off += sizeof(seg) + seg[1];
        if (off > part->size) return;
    }
    s_fw_bytes = pos_app_image_len(off, hash);
    s_fw_part_bytes = part->size;
}

static void cpu_load(PosSysInfo* out) {
    const uint64_t wall = (uint64_t)esp_timer_get_time();
    uint64_t idle[2] = { 0, 0 };
    const int cores = portNUM_PROCESSORS > 2 ? 2 : portNUM_PROCESSORS;
    for (int c = 0; c < cores; c++) idle[c] = (uint64_t)ulTaskGetIdleRunTimeCounterForCore((BaseType_t)c);
    taskENTER_CRITICAL(&s_mux);
    const bool have = s_have_sample;
    const uint64_t dw = wall - s_last_wall;
    const uint64_t d0 = idle[0] - s_last_idle[0];
    const uint64_t d1 = idle[1] - s_last_idle[1];
    s_last_wall = wall;
    s_last_idle[0] = idle[0];
    s_last_idle[1] = idle[1];
    s_have_sample = true;
    taskEXIT_CRITICAL(&s_mux);
    out->cpu_load_valid = have && dw > 0;
    if (out->cpu_load_valid) {
        out->cpu_load_pct[0] = pos_cpu_load_pct(d0, dw);
        out->cpu_load_pct[1] = cores > 1 ? pos_cpu_load_pct(d1, dw) : 0;
    }
}

const char* pos_sys_os_version(void) { return esp_app_get_description()->version; }

void pos_sys_info(PosSysInfo* out) {
    if (out == NULL) return;
    memset(out, 0, sizeof(*out));
    const esp_app_desc_t* app = esp_app_get_description();
    pos_utf8_copy(out->os_version, sizeof(out->os_version), app->version);  // PROJECT_VER
    pos_build_text(app->date, app->time, out->build, sizeof(out->build));
    pos_utf8_copy(out->idf_version, sizeof(out->idf_version), esp_get_idf_version());
    out->uptime_sec = (uint32_t)(esp_timer_get_time() / 1000000);
    out->reset_reason = (int)esp_reset_reason();

    cpu_load(out);
    out->cpu_mhz = (uint16_t)(esp_clk_cpu_freq() / 1000000);
    out->task_count = (uint16_t)uxTaskGetNumberOfTasks();

    out->internal_free = (uint32_t)heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    out->internal_total = (uint32_t)heap_caps_get_total_size(MALLOC_CAP_INTERNAL);
    out->internal_min_free = (uint32_t)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL);
    out->psram_free = (uint32_t)heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
    out->psram_total = (uint32_t)heap_caps_get_total_size(MALLOC_CAP_SPIRAM);
    out->psram_min_free = (uint32_t)heap_caps_get_minimum_free_size(MALLOC_CAP_SPIRAM);
    pos_loader_region(&out->app_running, &out->app_heap_used, &out->app_heap_total);
    firmware_size();
    out->firmware_bytes = s_fw_bytes;
    out->firmware_partition_bytes = s_fw_part_bytes;

    esp_chip_info_t chip;
    esp_chip_info(&chip);
    pos_utf8_copy(out->chip_model, sizeof(out->chip_model), chip.model == CHIP_ESP32S3 ? "ESP32-S3" : "ESP32");
    out->chip_rev_major = (uint8_t)(chip.revision / 100);
    out->chip_rev_minor = (uint8_t)(chip.revision % 100);
    out->cores = chip.cores;
    uint32_t flash = 0;
    if (esp_flash_get_size(NULL, &flash) == ESP_OK) out->flash_bytes = flash;
    (void)esp_read_mac(out->mac, ESP_MAC_WIFI_STA);

    const PosHalBoardInfo* bi = pos_hal_board_info();
    if (bi != NULL) {
        out->display_ok = bi->display_ready;
        out->touch_ok = bi->touch_ready;
        out->pmu_ok = bi->pmu_ready;
        out->imu_ok = bi->imu_ready;
        out->guard_ok = bi->guard_ok;
        out->guard_sealed = bi->guard_sealed;
        out->vcom_mv = bi->vcom_mv;
        out->vcom_from_pmu = bi->vcom_from_pmu;
        out->pmu_fw[0] = bi->pmu_fw_major;
        out->pmu_fw[1] = bi->pmu_fw_minor;
        out->pmu_fw[2] = bi->pmu_fw_patch;
        out->i2c_online = bi->i2c_online;
        out->i2c_total = bi->i2c_total;
    }
    out->guard_denied = pos_hal_board_guard_denied();

    PosHalDisplayStats ds;
    pos_hal_display_get_stats(&ds);
    out->disp_presents = ds.presents;
    out->disp_promoted = ds.promoted;
    out->disp_underruns = ds.underruns;
    out->pclk_mhz = ds.pclk_mhz;

    PosHalPowerStatus ps;
    if (pos_hal_power_status(&ps) == ESP_OK && ps.valid) {
        out->power_valid = true;
        out->battery_mv = ps.battery_mv;
        out->soc_permille = ps.soc_permille;
        out->charging = ps.charge == PosHalChargeCharging;
        out->charge_full = ps.charge == PosHalChargeFull;
        out->pmu_temp_centi = ps.temp_centi;
        out->pmu_faults = ps.fault_flags;
    }
}

bool pos_sys_healthy(void) {
    const PosHalBoardInfo* bi = pos_hal_board_info();
    if (bi == NULL) return false;
    const PosHealthInputs in = {
        .display_ok = bi->display_ready,
        .touch_ok = bi->touch_ready,
        .pmu_ok = bi->pmu_ready,
        .imu_ok = bi->imu_ready,
        .guard_ok = bi->guard_ok,
        .guard_sealed = bi->guard_sealed,
        .i2c_online = bi->i2c_online,
        .i2c_total = bi->i2c_total,
    };
    return pos_sys_healthy_eval(&in);
}
