#include "hcn_global.h"
/* MPH(unit_e) 定义在 common.h：旧 speed_view.h 链已删，改显式包含 */
#include "view/home_view/common.h"
#include "view/home_view/home_view_interface.h"
#include "MVVM/viewModel/settings_vm.h" 
/* 新底栏数据推送接口（Task 15 接线：里程/小计改推 bottom_bar） */
#include "view/home_view/bottom_bar_view.h"
/* 系统页软件版本文本刷新（Task 16 自旧 set_view/device.c 迁入） */
#include "view/home_view/settings_view.h"
#include "proxy/vehicle_argument.h"
#include "proxy/vehicle_data.h"
#include "proxy/vehicle_mile.h"
#include "hcn_logic.h"
#include "itu.h"   /* itu_nosig_set_lang: 倒车视频层无信号提示文字切语言 */

extern ret_t assets_set_global_theme(const char* name); 

extern ret_t stb_load_image(int32_t subtype, const uint8_t* buff, uint32_t buff_size, bitmap_t* image,
                            bool_t require_bgra, bool_t enable_bgr565, bool_t enable_rgb565         ) ;

/* 语言选项数（旧 set_view_interface.h 已删，本文件自用，与 vehicle_get_param_language
 * 的取值对应：0=zh_CN 1=en_US 2=ja_JP） */
#define LANGUAGE_OPTION_MAX (3)

static const char* country_language_str[LANGUAGE_OPTION_MAX] = {
    "zh_CN" , "en_US" , "ja_JP"
};

ret_t global_refresh_unit(uint8_t unit)
{
    //速度：新UI下速度/单位走 dashboard_model_poll_once → dashboard_vm → dash_view 链路
    //里程数值仍走 bottom_bar
    (void)unit;

    // 里程
    global_refresh_mileage();

    return RET_OK ;
}

ret_t global_refresh_language(uint8_t value) 
{
    if (value >= LANGUAGE_OPTION_MAX)
        return RET_FAIL ;
    
    char country [3] = {0};
    char language[3] = {0};
    strncpy(language, country_language_str[value] , 2);
    strncpy(country , country_language_str[value] + 3, 2);

    locale_info_change(locale_info(), language, country) ;

    /* 倒车视频层"无视频信号"提示文字同步切语言(0=zh 1=en 2=ja) */
    itu_nosig_set_lang((int)value) ;

    return RET_OK ;
}

ret_t global_refresh_display(uint8_t value)
{
    uint8_t temp = 0 ;
    if (DISPLAY_AUTO_OPTION == value)
        return RET_OK ;

    assets_manager_t *am = assets_manager();
    if (tk_str_eq(am->theme, "default"))
        temp = DISPLAY_DAY_OPTION ;
    else if (tk_str_eq(am->theme, "night"))
        temp = DISPLAY_NIGHT_OPTION ;
    else {};

    if (value != temp)
        assets_set_global_theme(value == DISPLAY_NIGHT_OPTION ? "night" : "default");
    else
        printf("The current theme and settings are the same");

    return RET_OK;
}

ret_t global_data_init(const timer_info_t *info)
{
    // printf("===================");
    (void)info ;
    
    static bool is_init_usr_param  = false ;
    static bool is_init_mile_param = false ;
    
    if (!is_init_usr_param && (true == vehicle_get_param_recovery()))
    {
        // 设置语言
        uint8_t value  ;
        value = vehicle_get_param_language();
        global_refresh_language(value) ;
        
        // 设置单位 // 设置里程程息 、 剩余里程
        value = vehicle_get_param_unit() ;
        global_refresh_unit(value);
        
        //显示主题 0：白天 1:黑夜 2:自动
        value = vehicle_get_param_display();
        if (0 == value)
            global_refresh_display(DISPLAY_DAY_OPTION);
        else if(1 == value)
            global_refresh_display(DISPLAY_NIGHT_OPTION);
        else
            global_refresh_display(vehicle_get_data_current_display()) ;
        
        // 档位/驾驶模式：新UI下由 dashboard_model_poll_once → dash_view 链路驱动，
        // 旧 home_refresh_gear/home_refresh_drv_mode 已随 speed_view 删除

        settings_view_refresh_ver(veicle_get_data_version());
        settings_view_refresh_sn(veicle_get_data_sn());
        settings_view_refresh_mcu(veicle_get_data_mcu_ver());

        is_init_usr_param = true ; 

        printf("vehicle_get_param_recovery successed %s : %d\n" ,__FUNCTION__ , __LINE__);
    }


    if (!is_init_mile_param  && (true == vehicle_get_mile_recovery()) )
    {
        // 里程
        global_refresh_mileage();

        is_init_mile_param = true ;

        printf("vehicle_get_mile_recovery successed %s : %d\n" ,__FUNCTION__ , __LINE__);
    }


    if (is_init_usr_param && is_init_mile_param)
    {
        // info->ctx = 0 ;  //(timerID)
        // clean_timer_ID(REFRESH_TIMER_100_MS);
        return RET_REMOVE ;
    }
    
    return RET_REPEAT ;

}


void global_refresh_mileage()
{
    double odo_km  = (double)vehicle_get_mile_odo() / 1000.0;
    double trip_km = (double)vehicle_get_mile_tripA() / 1000.0;

    if (SETTINGS_UNIT_MILE == settings_vm_get_unit())
    {
        odo_km  *= KM_CONVERT_MILE;
        trip_km *= KM_CONVERT_MILE;
    }
    bottom_bar_refresh_odo((double)(uint32_t)odo_km);
    bottom_bar_refresh_trip((double)(uint32_t)(trip_km * 10.0) / 10.0);

    return ;
}
