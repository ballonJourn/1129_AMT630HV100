#include <time.h>
#include "vehicle_time.h"
#include "vehicle_data.h"
#include "dev_config.h"
#if MW_UART_COMM_ENABLE
#include "mw_uart_send_cmd.h"
#endif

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

#if !ON_PC_CACLE && MW_UART_COMM_ENABLE
    SystemTime_t t = get_mcu_time();
    if (t.tm_year < VEHICLE_TIME_MIN_YEAR ||
        t.tm_hour < 0 || t.tm_hour > 23 ||
        t.tm_min < 0 || t.tm_min > 59)
        return false;
    *hour = t.tm_hour;
    *min  = t.tm_min;
    return true;
#else
    time_t now = time(NULL);
    struct tm *tm = localtime(&now);
    if (!tm || tm->tm_year + 1900 < VEHICLE_TIME_MIN_YEAR)
        return false;
    *hour = tm->tm_hour;
    *min  = tm->tm_min;
    return true;
#endif
}
