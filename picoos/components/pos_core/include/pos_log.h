/*
 * pos_log: levelled, tagged logging to the USB serial console.
 */
#pragma once

#include <stdarg.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    PosLogError = 0,
    PosLogWarn,
    PosLogInfo,
    PosLogDebug,
} PosLogLevel;

/// Messages above this level are dropped. Default PosLogInfo.
void pos_log_set_level(PosLogLevel level);
PosLogLevel pos_log_get_level(void);

void pos_log_write(PosLogLevel level, const char* tag, const char* format, ...)
    __attribute__((format(printf, 3, 4)));
void pos_log_writev(PosLogLevel level, const char* tag, const char* format, va_list args);

#define POS_LOGE(tag, ...) pos_log_write(PosLogError, tag, __VA_ARGS__)
#define POS_LOGW(tag, ...) pos_log_write(PosLogWarn, tag, __VA_ARGS__)
#define POS_LOGI(tag, ...) pos_log_write(PosLogInfo, tag, __VA_ARGS__)
#define POS_LOGD(tag, ...) pos_log_write(PosLogDebug, tag, __VA_ARGS__)

#ifdef __cplusplus
}
#endif
