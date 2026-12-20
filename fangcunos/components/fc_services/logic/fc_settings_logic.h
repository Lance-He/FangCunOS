/*
 * Settings table (M3 spec §2): key names, defaults and allowed values. Pure, host-tested.
 *
 * Written by the acceptance side. The ids are declared in fc_services.h
 * (FcSettingId); this table is the single place that knows their NVS keys,
 * defaults and ranges.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "fc_services.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const char* nvs_key;        ///< key in NVS namespace "fangcun_cfg", at most 15 chars
    uint32_t def;               ///< default when the key is missing or invalid
    const uint32_t* allowed;    ///< allowed values, in display order
    int allowed_count;
} FcSettingDef;

/// The definition of `id`, NULL when out of range.
const FcSettingDef* fc_setting_def(FcSettingId id);
/// True iff `value` is one of the allowed values of `id`.
bool fc_setting_value_ok(FcSettingId id, uint32_t value);

#ifdef __cplusplus
}
#endif
