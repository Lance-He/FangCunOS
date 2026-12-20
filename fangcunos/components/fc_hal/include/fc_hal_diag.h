/*
 * Diagnostics kept across abnormal resets (FangCunOS 0.6.3).
 *
 * Breadcrumbs live in RTC memory that is not initialised at boot, so they keep
 * their contents across software, panic and watchdog resets (not across power
 * loss). After an abnormal reset the boot code logs the last breadcrumb and what
 * the task watchdog saw, so a freeze can be placed without a serial console.
 * Writes nothing to flash.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/// Remember "where" the system is (a short literal, at most 23 characters kept)
/// with the time since boot. Cheap; call at the start and end of risky steps.
void fc_hal_crumb(const char* where);

typedef struct {
    bool valid;              ///< the previous boot left a record
    char where[24];          ///< its last breadcrumb
    uint32_t where_ms;       ///< ms since that boot when it was set
    uint32_t twdt_hits;      ///< task watchdog alarms in that boot
    uint32_t twdt_ms;        ///< ms since that boot of the last alarm
    char twdt_task[2][16];   ///< task running on core 0 / core 1 at the last alarm
} FcHalCrumbs;

/// What the previous boot left (read once, on the first call of this or
/// fc_hal_crumb(), then the record starts over for this boot).
void fc_hal_crumbs_previous(FcHalCrumbs* out);

#ifdef __cplusplus
}
#endif
