#include <time.h>
#include "vehicle_time.h"

static int g_test_hour = -1, g_test_min;

void vehicle_time_test_set(int hour, int min)
{
    g_test_hour = hour;
    g_test_min  = min;
}

bool vehicle_get_time(int *hour, int *min)
{
    if (!hour || !min)
        return false;
    if (g_test_hour == -2)
        return false;
    if (g_test_hour >= 0) {
        *hour = g_test_hour;
        *min  = g_test_min;
        return true;
    }

    time_t now = time(NULL);
    struct tm *tm = localtime(&now);
    if (!tm || tm->tm_year + 1900 < VEHICLE_TIME_MIN_YEAR)
        return false;
    *hour = tm->tm_hour;
    *min  = tm->tm_min;
    return true;
}
