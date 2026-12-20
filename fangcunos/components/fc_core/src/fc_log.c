/*
 * fc_log: formats "L (ms) tag: message" and hands the line to the port.
 * No lock: every line is formatted on the caller's stack and written in one call.
 */
#include <stdio.h>
#include <string.h>

#include "fc_log.h"
#include "fc_port.h"
#include "fc_status.h"

#define FC_LOG_LINE_MAX 256

static volatile int s_level = FcLogInfo;

void fc_log_set_level(FcLogLevel level) {
    if ((int)level < (int)FcLogError) level = FcLogError;
    if ((int)level > (int)FcLogDebug) level = FcLogDebug;
    s_level = (int)level;
}

FcLogLevel fc_log_get_level(void) {
    return (FcLogLevel)s_level;
}

void fc_log_writev(FcLogLevel level, const char* tag, const char* format, va_list args) {
    if (format == NULL || (int)level < (int)FcLogError || (int)level > s_level) return;
    if (tag == NULL) tag = "";

    static const char k_letters[] = { 'E', 'W', 'I', 'D' };
    char line[FC_LOG_LINE_MAX];
    int n = snprintf(line, sizeof(line), "%c (%lu) %s: ", k_letters[level], (unsigned long)fc_tick_ms(), tag);
    if (n < 0) return;
    if ((size_t)n < sizeof(line)) {
        vsnprintf(line + n, sizeof(line) - (size_t)n, format, args);
    }
    // One line per call: drop trailing newlines the caller may have added.
    size_t len = strlen(line);
    while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) line[--len] = '\0';
    fc_port_log_line((int)level, tag, line);
}

void fc_log_write(FcLogLevel level, const char* tag, const char* format, ...) {
    va_list args;
    va_start(args, format);
    fc_log_writev(level, tag, format, args);
    va_end(args);
}
