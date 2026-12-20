/*
 * fc_log: levelled, tagged logging to the USB serial console.
 */
#pragma once

#include <stdarg.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    FcLogError = 0,
    FcLogWarn,
    FcLogInfo,
    FcLogDebug,
} FcLogLevel;

/// Messages above this level are dropped. Default FcLogInfo.
void fc_log_set_level(FcLogLevel level);
FcLogLevel fc_log_get_level(void);

void fc_log_write(FcLogLevel level, const char* tag, const char* format, ...)
    __attribute__((format(printf, 3, 4)));
void fc_log_writev(FcLogLevel level, const char* tag, const char* format, va_list args);

#define FC_LOGE(tag, ...) fc_log_write(FcLogError, tag, __VA_ARGS__)
#define FC_LOGW(tag, ...) fc_log_write(FcLogWarn, tag, __VA_ARGS__)
#define FC_LOGI(tag, ...) fc_log_write(FcLogInfo, tag, __VA_ARGS__)
#define FC_LOGD(tag, ...) fc_log_write(FcLogDebug, tag, __VA_ARGS__)

#ifdef __cplusplus
}
#endif
