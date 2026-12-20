/*
 * fc_record: the service registry. A service publishes itself under a name;
 * users open it by name and wait if it is not there yet (boot order does not
 * matter).
 */
#pragma once

#include <stdint.h>

#include "fc_status.h"

#ifdef __cplusplus
extern "C" {
#endif

#define FC_RECORD_NAME_MAX 23

/// Publish. The name is copied. FcErrExists when taken, FcErrInvalidArg for an
/// empty or over-long name or a NULL pointer.
FcStatus fc_record_create(const char* name, void* data);

/// Wait up to timeout_ms for the record, then return its pointer and count one
/// more holder. NULL on timeout.
void* fc_record_open(const char* name, uint32_t timeout_ms);

/// Give back one hold. FcErrNotFound for an unknown name, FcErrInvalidState when
/// nothing is held.
FcStatus fc_record_close(const char* name);

/// Remove. FcErrInvalidState while someone still holds it.
FcStatus fc_record_destroy(const char* name);

#ifdef __cplusplus
}
#endif
