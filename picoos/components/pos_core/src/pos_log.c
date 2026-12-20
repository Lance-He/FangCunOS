/*
 * pos_log: formats "L (ms) tag: message" and hands the line to the port.
 * No lock: every line is formatted on the caller's stack and written in one call.
 */
#include <stdio.h>
#include <string.h>

#include "pos_log.h"
#include "pos_port.h"
#include "pos_status.h"

#define POS_LOG_LINE_MAX 256

static volatile int s_level = PosLogInfo;

void pos_log_set_level(PosLogLevel level) {
    if ((int)level < (int)PosLogError) level = PosLogError;
    if ((int)level > (int)PosLogDebug) level = PosLogDebug;
    s_level = (int)level;
}

PosLogLevel pos_log_get_level(void) {
    return (PosLogLevel)s_level;
}

void pos_log_writev(PosLogLevel level, const char* tag, const char* format, va_list args) {
    if (format == NULL || (int)level < (int)PosLogError || (int)level > s_level) return;
    if (tag == NULL) tag = "";

    static const char k_letters[] = { 'E', 'W', 'I', 'D' };
    char line[POS_LOG_LINE_MAX];
    int n = snprintf(line, sizeof(line), "%c (%lu) %s: ", k_letters[level], (unsigned long)pos_tick_ms(), tag);
    if (n < 0) return;
    if ((size_t)n < sizeof(line)) {
        vsnprintf(line + n, sizeof(line) - (size_t)n, format, args);
    }
    // One line per call: drop trailing newlines the caller may have added.
    size_t len = strlen(line);
    while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) line[--len] = '\0';
    pos_port_log_line((int)level, tag, line);
}

void pos_log_write(PosLogLevel level, const char* tag, const char* format, ...) {
    va_list args;
    va_start(args, format);
    pos_log_writev(level, tag, format, args);
    va_end(args);
}
