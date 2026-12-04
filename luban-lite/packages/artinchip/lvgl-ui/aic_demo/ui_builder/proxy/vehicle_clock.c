#include "vehicle_clock.h"
#include <stdio.h>
#include <time.h>

static vehicle_clock_backend_t g_backend;

void vehicle_clock_register_backend(vehicle_clock_backend_t fn)
{
    g_backend = fn;
}

static bool is_leap(int y)
{
    return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
}

bool vehicle_clock_is_valid(const vehicle_clock_tm_t *t)
{
    static const int dim[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    if (!t)
        return false;
    if (t->year < VEHICLE_CLOCK_MIN_YEAR || t->year > VEHICLE_CLOCK_MAX_YEAR)
        return false;
    if (t->month < 1 || t->month > 12)
        return false;
    int days = dim[t->month - 1] + ((t->month == 2 && is_leap(t->year)) ? 1 : 0);
    if (t->day < 1 || t->day > days)
        return false;
    if (t->hour < 0 || t->hour > 23 || t->minute < 0 || t->minute > 59 || t->second < 0 || t->second > 59)
        return false;
    return true;
}

static bool default_backend(vehicle_clock_tm_t *out)
{
    time_t now = time(NULL);
    struct tm tm;
    if (now == (time_t)-1 || !localtime_r(&now, &tm))
        return false;
    out->year = tm.tm_year + 1900;
    out->month = tm.tm_mon + 1;
    out->day = tm.tm_mday;
    out->hour = tm.tm_hour;
    out->minute = tm.tm_min;
    out->second = tm.tm_sec;
    return true;
}

bool vehicle_clock_get(vehicle_clock_tm_t *out)
{
    vehicle_clock_tm_t t = { 0 };
    if (!out)
        return false;
    if (!(g_backend ? g_backend : default_backend)(&t))
        return false;
    if (!vehicle_clock_is_valid(&t))
        return false;
    *out = t;
    return true;
}

int vehicle_clock_format(char *buf, size_t n, const vehicle_clock_tm_t *t, bool h12)
{
    if (!buf || !n)
        return 0;
    if (!vehicle_clock_is_valid(t))
        return snprintf(buf, n, "--:--");
    if (!h12)
        return snprintf(buf, n, "%02d:%02d", t->hour, t->minute);
    int h = t->hour % 12;
    return snprintf(buf, n, "%d:%02d", h ? h : 12, t->minute);
}

const char *vehicle_clock_meridiem(const vehicle_clock_tm_t *t)
{
    if (!vehicle_clock_is_valid(t))
        return NULL;
    return t->hour >= 12 ? "PM" : "AM";
}
