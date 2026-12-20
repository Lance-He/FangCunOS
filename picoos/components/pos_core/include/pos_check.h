/*
 * pos_check: assertions that survive the reboot they cause.
 *
 * A failed check stores where it happened in memory that keeps its contents
 * across a software reset, then restarts. The next boot reads the record with
 * pos_check_take_crash() and can tell the user (and blame an app, from M3 on).
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    char file[32];         ///< base name of the source file
    uint32_t line;
    char thread[16];       ///< name of the thread that failed, "" if unknown
    uint32_t app_id;       ///< owner tag of that thread
    char message[48];      ///< the failed expression, truncated
} PosCrashInfo;

/// Never returns: records, logs, restarts.
void pos_crash(const char* file, int line, const char* message) __attribute__((noreturn));

#define pos_check(cond) \
    do { \
        if (!(cond)) pos_crash(__FILE__, __LINE__, #cond); \
    } while (0)

/// True, and fills *out, when the previous boot ended in pos_crash(). The record
/// is consumed: a second call returns false.
bool pos_check_take_crash(PosCrashInfo* out);

#ifdef __cplusplus
}
#endif
