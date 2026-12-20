/*
 * pos_record: the service registry. A service publishes itself under a name;
 * users open it by name and wait if it is not there yet (boot order does not
 * matter).
 */
#pragma once

#include <stdint.h>

#include "pos_status.h"

#ifdef __cplusplus
extern "C" {
#endif

#define POS_RECORD_NAME_MAX 23

/// Publish. The name is copied. PosErrExists when taken, PosErrInvalidArg for an
/// empty or over-long name or a NULL pointer.
PosStatus pos_record_create(const char* name, void* data);

/// Wait up to timeout_ms for the record, then return its pointer and count one
/// more holder. NULL on timeout.
void* pos_record_open(const char* name, uint32_t timeout_ms);

/// Give back one hold. PosErrNotFound for an unknown name, PosErrInvalidState when
/// nothing is held.
PosStatus pos_record_close(const char* name);

/// Remove. PosErrInvalidState while someone still holds it.
PosStatus pos_record_destroy(const char* name);

#ifdef __cplusplus
}
#endif
