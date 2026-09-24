#include <stdio.h>
#include <stdlib.h>
#include "awtk.h"
#include "hcn_logic.h"
#include "view/view_manager.h"
#include "hcn_selfcheck.h"
#include "hcn_global.h"
/* Task 16 清理后仅剩旧链路定时器（home_page.c 接线）：
 * 参数恢复/里程推送/自动主题/升级页自动开关 */
#include "proxy/vehicle_data.h"
#include "proxy/vehicle_mile.h"
#include "proxy/vehicle_argument.h"
#include "proxy/vehicle_ota.h"
#include "mileage_calc.h"
#include "common/navigator.h"
/* UPDATE_PAGE 窗口名常量（旧 home_view_interface 链不再覆盖 common.h，显式包含） */
#include "view/home_view/common.h"

#define REFRESH_INTERVAL_50_MS   (50)
#define REFRESH_INTERVAL_100_MS  (200)
#define REFRESH_INTERVAL_500_MS  (500)
#define REFRESH_INTERVAL_1000_MS (1000)

static uint32_t timer_array[REFRESH_TIMER_NUM_MAX] = { 0 } ;

ret_t home_timer_init()
{
    timer_array[REFRESH_TIMER_50_MS ] = timer_add( timer_refresh_50_ms ,  NULL , REFRESH_INTERVAL_50_MS ) ;
    timer_array[REFRESH_TIMER_100_MS] = timer_add( global_data_init    ,  NULL , REFRESH_INTERVAL_100_MS) ;
    timer_array[REFRESH_TIMER_500_MS] = timer_add( timer_refresh_500_ms,  NULL , REFRESH_INTERVAL_500_MS) ;

    return RET_OK ;
}


ret_t timer_refresh_500_ms(const timer_info_t *info)
{
    (void)info ;

    static uint8_t display_value  = 0xFF ;
    static bool update_state = false ;

    if (checkself_get_state() != CHECK_STATE_FINISHED )
        return RET_REPEAT ;

    /* 时钟刷新已由 time_vm 链路驱动（12/24h 制式转换见 time_vm.c），此处不再刷旧 clock 视图 */

    //自动模式切主题 0 白天 1黑夜
    if ( 2 == vehicle_get_param_display())
    {
        uint8_t _value =  vehicle_get_data_current_display();
        if (_value != display_value)
        {
            global_refresh_display(_value) ;
            display_value = _value ;
        }
    }
    else if(display_value != 0xFF)
    {
        display_value = 0xFF ;
    }

    //升级包就绪自动开 UPDATE_PAGE / 取消自动回主页
    bool state = vehicle_get_uptate_state();
    if (state != update_state)
    {
        if ( true == state ){
            navigator_switch_to(UPDATE_PAGE, false) ;
            printf("checked update_page open\n");
        }else{
            navigator_back();
            printf("checked update_page close\n");
        }

        update_state = state ;
    }

    return RET_REPEAT ;
}


ret_t timer_refresh_50_ms(const timer_info_t *info)
{
    (void)info ;

    if (checkself_get_state() != CHECK_STATE_FINISHED || get_demonstration_state() )
        return RET_REPEAT ;


    if(get_mileage_state())
    {
        global_refresh_mileage();
        set_mileage_state(false);
    }

    if (vehicle_get_mile_changed() && (vehicle_get_data_speed() == 0 ) )
        on_mileage_changed();

    /* 蓝牙音乐/通话/信号条刷新（bluetooth_logic）与速度/信号视图刷新
     * 已随 Task 16 删除旧模块一并移除；新 UI 由 music_view/phone_view/
     * top_bar_view 订阅 MVVM 数据自行驱动 */

    return RET_REPEAT ;
}


uint32_t get_timer_ID(timer_type_e timerID)
{
    if(timerID < REFRESH_TIMER_NUM_MAX)
        return timer_array[timerID] ;

    return RET_OK ;
}

void clean_timer_ID(timer_type_e timerID)
{
    if(timerID < REFRESH_TIMER_NUM_MAX)
    {
        if (timer_array[timerID] != 0 && timer_find(timer_array[timerID]) )
        {
           timer_remove(timer_array[timerID]) ;
        }
    }

    return ;
}
