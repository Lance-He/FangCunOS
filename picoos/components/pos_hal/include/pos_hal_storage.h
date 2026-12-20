/*
 * pos_hal_storage: TF card detect and mount. Files are accessed with stdio under
 * POS_HAL_STORAGE_MOUNT_POINT once mounted.
 *
 * There is no format function, on purpose: PicoOS never formats a card.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define POS_HAL_STORAGE_MOUNT_POINT "/sdcard"

typedef struct {
    bool present;            ///< card-detect, sampled live
    bool mounted;            ///< false after a removal, until mount() is called again
    bool needs_format;       ///< card present but no FAT file system
    char name[8];
    uint64_t capacity_bytes;
    uint64_t free_bytes;
} PosHalCardInfo;

/// Samples card-detect. A removal invalidates the mount (mounted becomes false and
/// stays false after reinsertion until mount()).
esp_err_t pos_hal_storage_info(PosHalCardInfo* out);

/// (Re)mount. Close every open file first. ESP_ERR_NOT_FOUND without a card,
/// ESP_ERR_NOT_SUPPORTED when the card has no FAT file system.
esp_err_t pos_hal_storage_mount(void);

/// Unmount so pending writes land (before power-down or card removal).
esp_err_t pos_hal_storage_unmount(void);

#ifdef __cplusplus
}
#endif
