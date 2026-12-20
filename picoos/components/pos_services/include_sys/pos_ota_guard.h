/*
 * Crash-loop guard for OTA images (M4, docs/03_design/M4_PicoLink_设计.md §4.3
 * step 5). Called by main only; implemented in pos_services/pos_ota.c.
 */
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

/// First thing in app_main, right after pos_logring_init(): count this boot in
/// the RTC_NOINIT record (+1 after a panic, a watchdog or a brownout; cleared by
/// a power-on and once the desktop has been up for 30 s). Running from ota_0 /
/// ota_1 with the count at 3: boot partition back to factory and restart (does
/// not return then). Also caches the partition lookups for pos_ota_*.
void pos_ota_boot_guard(void);

#ifdef __cplusplus
}
#endif
