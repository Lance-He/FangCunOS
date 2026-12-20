/*
 * PicoOS start-up (docs/03_design/M2_实施规格.md §9).
 *
 *   pos_logring_init()            M4: esp_log lines also into the PicoLink log ring
 *   pos_ota_boot_guard()          M4: crash counter; 3 crashes on ota_x -> back to factory
 *                                 (CONFIG_PICOOS_TEST_CRASH_ON_OTA_SLOT: rollback drill image)
 *   pos_hal_board_init()          gate self-tests, read-only VCOM load, seal
 *   pos_services_init_display()   fonts, canvases, gui
 *   boot_screen_begin()           square 1
 *   pos_services_start_storage()  square 2
 *   pos_services_start_runtime()  square 3
 *   pos_link_init()               M4: PicoLink watcher (server runs when enabled and online)
 *   pos_apps_rescan()             square 4
 *                                 square 5
 *   desktop_run()                 never returns
 *
 * With CONFIG_PICOOS_BOOT_M1_TESTS the M1 test firmware runs instead (main/m1/).
 * A failed gate self-test leaves the panel unpowered; only the power key works.
 * main/ sees the hardware only through pos_hal (tools/check_redlines.py, check 9).
 */
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#include "boot_power_only.h"
#include "desktop.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_system.h"
#include "pos_check.h"
#include "pos_hal.h"
#include "pos_link.h"
#include "pos_link_sys.h"
#include "pos_ota_guard.h"
#include "pos_services.h"
#include "sdkconfig.h"

#if CONFIG_PICOOS_BOOT_M1_TESTS
#include "m1.h"
#endif

#if !CONFIG_PICOOS_BOOT_M1_TESTS
static const char* TAG = "picoos";

static void log_board_info(void) {
    const PosHalBoardInfo* bi = pos_hal_board_info();
    ESP_LOGI(TAG, "M2: boot reset_reason=%d guard ok=%d sealed=%d", (int)esp_reset_reason(), bi->guard_ok ? 1 : 0,
             bi->guard_sealed ? 1 : 0);
    if (bi->vcom_from_pmu) {
        ESP_LOGI(TAG, "M2: panel VCOM loaded from PMU (%d mV)", bi->vcom_mv);
    } else {
        ESP_LOGW(TAG, "M2: panel VCOM unavailable, RAM default %d mV, nothing written", bi->vcom_mv);
    }
    ESP_LOGI(TAG, "M2: pmu fw=%u.%u.%u touch=%d imu=%d", bi->pmu_fw_major, bi->pmu_fw_minor, bi->pmu_fw_patch,
             bi->touch_ready ? 1 : 0, bi->imu_ready ? 1 : 0);
    PosCrashInfo crash;
    if (pos_check_take_crash(&crash)) {
        ESP_LOGW(TAG, "M2: last boot crashed at %s:%lu thread=%s", crash.file, (unsigned long)crash.line,
                 crash.thread[0] != '\0' ? crash.thread : "?");
    }
}

static void check(esp_err_t err, const char* what) {
    if (err != ESP_OK) ESP_LOGE(TAG, "M2: %s: %s", what, esp_err_to_name(err));
}
#endif

void app_main(void) {
    pos_logring_init();   // M4: first, so every later line is in the ring (serial output unchanged)
    pos_ota_boot_guard();  // M4: may switch back to factory and restart
#if CONFIG_PICOOS_TEST_CRASH_ON_OTA_SLOT
    // Rollback drill image only (main/sdkconfig.crash_test). Before any hardware is
    // touched, and never from factory, so the drill cannot strand the device.
    if (strcmp(pos_ota_running_label(), "factory") != 0) {
        ESP_LOGE("picoos", "M4 TEST: crash drill image on %s, abort()", pos_ota_running_label());
        abort();
    }
#endif
    const esp_err_t board_err = pos_hal_board_init();  // two gate self-tests and the seal

#if CONFIG_PICOOS_BOOT_M1_TESTS
    m1_boot_run(board_err);
    return;
#else
    if (board_err != ESP_OK && board_err != ESP_ERR_INVALID_STATE) {
        // The official board init itself failed: no panel, no PMU handle.
        ESP_LOGE(TAG, "M2: board init failed: %s", esp_err_to_name(board_err));
        return;
    }
    log_board_info();
    if (!pos_hal_board_info()->guard_ok) {
        ESP_LOGE(TAG, "M2: guard FAILED, display disabled");
        boot_power_only_loop();
    }

    check(pos_services_init_display(), "init display");
    boot_screen_begin();
    check(pos_services_start_storage(), "start storage");
    boot_screen_step(BootStageStorage);
    check(pos_services_start_runtime(), "start runtime");
    check(pos_link_init(), "link init");  // M4: after the runtime (settings, Wi-Fi state)
    pos_sound_cue(PosSoundBoot);  // M3.4: settings are loaded by start_runtime
    boot_screen_step(BootStageServices);
    check(pos_apps_rescan(), "scan apps");
    boot_screen_step(BootStageApps);
    boot_screen_step(BootStageDesktop);
    ESP_LOGI(TAG, "M2: boot done, desktop");
    desktop_run();
#endif
}
