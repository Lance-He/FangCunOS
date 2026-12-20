/*
 * Manual time setting, see dl_time.h.
 */
#include "dl_time.h"

#include <stdio.h>

#include "desktop_logic.h"

bool dl_is_leap(int year) {
    return (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
}

int dl_days_in_month(int year, int month) {
    static const int k_days[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    if (month < 1 || month > 12) return 31;
    return month == 2 && dl_is_leap(year) ? 29 : k_days[month - 1];
}

void dl_time_edit_init(DlTimeEdit* t, bool valid, uint32_t local_unix) {
    if (!valid) {
        *t = (DlTimeEdit){ 2026, 1, 1, 0, 0 };
        return;
    }
    DlDateTime dt;
    dl_datetime_from_unix(local_unix, &dt);
    *t = (DlTimeEdit){ dt.year, dt.month, dt.day, dt.hour, dt.minute };
    if (t->year < DL_TIME_YEAR_MIN) t->year = DL_TIME_YEAR_MIN;
    if (t->year > DL_TIME_YEAR_MAX) t->year = DL_TIME_YEAR_MAX;
    const int dim = dl_days_in_month(t->year, t->month);
    if (t->day > dim) t->day = dim;
}

static int wrap(int v, int lo, int hi) {
    const int span = hi - lo + 1;
    v = (v - lo) % span;
    if (v < 0) v += span;
    return lo + v;
}

bool dl_time_edit_step(DlTimeEdit* t, DlTimeField field, int delta) {
    const int step = delta < 0 ? -1 : 1;
    switch (field) {
    case DlTimeYear: t->year = wrap(t->year + step, DL_TIME_YEAR_MIN, DL_TIME_YEAR_MAX); break;
    case DlTimeMonth: t->month = wrap(t->month + step, 1, 12); break;
    case DlTimeDay: t->day = wrap(t->day + step, 1, dl_days_in_month(t->year, t->month)); break;
    case DlTimeHour: t->hour = wrap(t->hour + step, 0, 23); break;
    case DlTimeMinute: t->minute = wrap(t->minute + step, 0, 59); break;
    }
    const int dim = dl_days_in_month(t->year, t->month);
    if (t->day > dim) {
        t->day = dim;
        return field != DlTimeDay;
    }
    return false;
}

uint32_t dl_time_edit_unix(const DlTimeEdit* t) {
    // days_from_civil (H. Hinnant), years >= 1970 here.
    const int y = t->year - (t->month <= 2 ? 1 : 0);
    const int era = y / 400;
    const int yoe = y - era * 400;
    const int mp = t->month > 2 ? t->month - 3 : t->month + 9;
    const int doy = (153 * mp + 2) / 5 + t->day - 1;
    const int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    const int64_t days = (int64_t)era * 146097 + doe - 719468;
    return (uint32_t)(days * 86400 + t->hour * 3600 + t->minute * 60);
}

void dl_time_edit_field_text(const DlTimeEdit* t, DlTimeField field, char* out, size_t size) {
    switch (field) {
    case DlTimeYear: snprintf(out, size, "%04d", t->year); break;
    case DlTimeMonth: snprintf(out, size, "%02d", t->month); break;
    case DlTimeDay: snprintf(out, size, "%02d", t->day); break;
    case DlTimeHour: snprintf(out, size, "%02d", t->hour); break;
    case DlTimeMinute: snprintf(out, size, "%02d", t->minute); break;
    }
}

const char* dl_time_field_label(DlTimeField field) {
    static const char* const k_labels[5] = { "年", "月", "日", "时", "分" };
    return (int)field >= 0 && (int)field < 5 ? k_labels[field] : "";
}

void dl_format_datetime_long(char* out, size_t size, uint32_t local_unix) {
    DlDateTime dt;
    dl_datetime_from_unix(local_unix, &dt);
    snprintf(out, size, "%04d-%02d-%02d  %02d:%02d", dt.year, dt.month, dt.day, dt.hour, dt.minute);
}

void dl_format_datetime_short(char* out, size_t size, uint32_t local_unix) {
    DlDateTime dt;
    dl_datetime_from_unix(local_unix, &dt);
    snprintf(out, size, "%02d-%02d %02d:%02d", dt.month, dt.day, dt.hour, dt.minute);
}
