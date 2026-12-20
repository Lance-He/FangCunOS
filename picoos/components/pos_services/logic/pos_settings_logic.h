/*
 * Settings table (M3 spec §2): key names, defaults and allowed values. Pure, host-tested.
 *
 * Written by the acceptance side. The ids are declared in pos_services.h
 * (PosSettingId); this table is the single place that knows their NVS keys,
 * defaults and ranges.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "pos_services.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const char* nvs_key;        ///< key in NVS namespace "picoos_cfg", at most 15 chars
    uint32_t def;               ///< default when the key is missing or invalid
    const uint32_t* allowed;    ///< allowed values, in display order
    int allowed_count;
} PosSettingDef;

/// The definition of `id`, NULL when out of range.
const PosSettingDef* pos_setting_def(PosSettingId id);
/// True iff `value` is one of the allowed values of `id`.
bool pos_setting_value_ok(PosSettingId id, uint32_t value);

#ifdef __cplusplus
}
#endif
