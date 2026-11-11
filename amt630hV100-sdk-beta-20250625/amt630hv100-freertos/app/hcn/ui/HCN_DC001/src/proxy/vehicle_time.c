#include "vehicle_time.h"
#include "vehicle_data.h"

#if ON_PC_CACLE
/* PC 桩：本地模拟时钟寄存器（vehicle_data 同模式），支持设置页调时往返验证 */
static int32_t s_sim_hour = 10;
static int32_t s_sim_min = 8;
#endif

int32_t vehicle_get_time_min()
{
#if !ON_PC_CACLE
    SystemTime_t time = get_os_date_time() ;
    return time.tm_min ;
#else
    return s_sim_min ;
#endif
}

int32_t vehicle_get_time_hour()
{
#if !ON_PC_CACLE
    SystemTime_t time = get_os_date_time() ;
    return time.tm_hour;
#else
    return s_sim_hour ;
#endif
}

void vehicle_set_time(int hour, int32_t min)
{
#if !ON_PC_CACLE
    SystemTime_t time = get_os_date_time() ;
    time.tm_hour = hour ;
    time.tm_min = min ;
    time.tm_sec = 0 ;
    set_os_date_time(time);
#else
    /* 24h 量纲入口：越界值忽略（与底层约束一致） */
    if (hour >= 0 && hour <= 23) s_sim_hour = hour ;
    if (min >= 0 && min <= 59) s_sim_min = min ;
#endif
    return ;
}
