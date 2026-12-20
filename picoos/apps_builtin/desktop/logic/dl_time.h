/*
 * Manual time setting (M2.2 spec §5.5): five columns year / month / day / hour /
 * minute stepped with ▲ ▼, wrapping, the day corrected for the month and leap
 * years. Pure logic, host-tested.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define DL_TIME_YEAR_MIN 2024
#define DL_TIME_YEAR_MAX 2099

typedef enum {
    DlTimeYear = 0,
    DlTimeMonth,
    DlTimeDay,
    DlTimeHour,
    DlTimeMinute,
} DlTimeField;

typedef struct {
    int year, month, day, hour, minute;
} DlTimeEdit;

bool dl_is_leap(int year);
int dl_days_in_month(int year, int month);
/// Start values: the current local time when valid (year clamped to 2024..2099),
/// else 2026-01-01 00:00.
void dl_time_edit_init(DlTimeEdit* t, bool valid, uint32_t local_unix);
/// Step `field` by +1 / -1 with wrap-around; afterwards the day is clamped to the
/// month. Returns true if a field other than `field` changed (the day).
bool dl_time_edit_step(DlTimeEdit* t, DlTimeField field, int delta);
/// Local unix seconds of the edit, seconds = 0.
uint32_t dl_time_edit_unix(const DlTimeEdit* t);
/// Column text: "2026", "12", "05" ...
void dl_time_edit_field_text(const DlTimeEdit* t, DlTimeField field, char* out, size_t size);
/// Column label: "年" "月" "日" "时" "分".
const char* dl_time_field_label(DlTimeField field);
/// "2026-12-15  20:41" for local unix seconds.
void dl_format_datetime_long(char* out, size_t size, uint32_t local_unix);
/// "12-15 20:41" for local unix seconds.
void dl_format_datetime_short(char* out, size_t size, uint32_t local_unix);

#ifdef __cplusplus
}
#endif
