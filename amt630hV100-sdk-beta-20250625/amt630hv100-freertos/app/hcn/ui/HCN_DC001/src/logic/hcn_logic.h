#ifndef _HCH_LOGIC_H__
#define _HCH_LOGIC_H__

#include "awtk.h"
/* Task 16：set_view_init/home_view_init 已随旧 UI 模块删除；
 * 本头仅保留 home_page.c 接线的旧链路定时器接口 */

typedef enum
{
    REFRESH_TIMER_50_MS   ,
    REFRESH_TIMER_100_MS  ,
    REFRESH_TIMER_500_MS  ,
    REFRESH_TIMER_1000_MS ,
    //add

    REFRESH_TIMER_NUM_MAX,
}timer_type_e;

ret_t home_timer_init();

ret_t timer_refresh_50_ms(const timer_info_t *info);

ret_t timer_refresh_500_ms(const timer_info_t *info);




#endif