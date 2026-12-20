/*
 * pos_check: record the failed check in retained memory, log it, restart.
 */
#include <string.h>

#include "pos_check.h"
#include "pos_core_internal.h"
#include "pos_log.h"
#include "pos_port.h"
#include "pos_thread.h"

#define TAG "pos_check"

_Static_assert(sizeof(PosCrashInfo) <= POS_PORT_RETAINED_MAX, "crash record must fit retained memory");

static void copy_truncated(char* dst, size_t size, const char* src) {
    if (src == NULL) src = "";
    strncpy(dst, src, size - 1);
    dst[size - 1] = '\0';
}

static const char* base_name(const char* path) {
    if (path == NULL) return "";
    const char* base = path;
    for (const char* p = path; *p != '\0'; p++) {
        if (*p == '/' || *p == '\\') base = p + 1;
    }
    return base;
}

void pos_crash(const char* file, int line, const char* message) {
    PosCrashInfo info;
    memset(&info, 0, sizeof(info));
    copy_truncated(info.file, sizeof(info.file), base_name(file));
    info.line = line > 0 ? (uint32_t)line : 0u;
    // Bounded wait on the thread registry: a crash report must never hang.
    info.app_id = pos_thread_describe_current(info.thread, sizeof(info.thread), 50);
    copy_truncated(info.message, sizeof(info.message), message);

    pos_port_retained_store(&info, sizeof(info));
    POS_LOGE(TAG, "check failed at %s:%lu thread=%s app=%lu: %s", info.file, (unsigned long)info.line,
             info.thread, (unsigned long)info.app_id, info.message);
    pos_port_restart();
}

bool pos_check_take_crash(PosCrashInfo* out) {
    if (out == NULL) return false;
    PosCrashInfo info;
    if (!pos_port_retained_load(&info, sizeof(info))) return false;
    pos_port_retained_clear();
    // Retained memory may hold anything after a brown-out; terminate the strings.
    info.file[sizeof(info.file) - 1] = '\0';
    info.thread[sizeof(info.thread) - 1] = '\0';
    info.message[sizeof(info.message) - 1] = '\0';
    *out = info;
    return true;
}
