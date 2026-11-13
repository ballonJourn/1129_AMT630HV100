#include "vehicle_argument.h"
#include "vehicle_data.h"
#include "storage_param1/hcn_usr_param.h"
#include "backlight/hcn_backlight.h"
#if !ON_PC_CACLE
/* PC 构建无 mw 头镜像(见 src/ 下各镜像目录)且 PC 分支不调用 audio_manage,
 * 条件包含避免 C1083; 板端由 mw 根 include path 解析 */
#include "audio_manage/hcn_audio_manage.h"
#endif

///< false:参数未准备好 true:已准备好
bool vehicle_get_param_recovery()
{
#if !ON_PC_CACLE
    return get_recovery_usr_param() ;
#endif

    return true ;
}

#if ON_PC_CACLE
/* PC 桩：时间制式模拟寄存器（UI 域 0=24h 1=12h），12/24h 切换往返验证用 */
static uint8_t s_sim_time_format = 0 ;
#endif

///< 语言 0:中文 1:英文,预留位
uint8_t vehicle_get_param_language()
{
    uint8_t value ;
#if !ON_PC_CACLE
    if (get_hcn_usr_param(HCN_PARAM_LANGUAGE, &value) )
        return value ;
#endif
    return 0 ;

}

void vehicle_set_param_language(uint8_t value)
{
#if !ON_PC_CACLE
    set_hcn_usr_param(HCN_PARAM_LANGUAGE, (void*)&value) ;
#endif
    return ;
}

///< 里程格式 0:公制 1：英制
uint8_t vehicle_get_param_unit()
{
    uint8_t value ;
#if !ON_PC_CACLE
    if (get_hcn_usr_param(HCN_PARAM_MILE_FORMAT, &value) )
        return value ;
#endif
    return 0 ;

}

void vehicle_set_param_unit(uint8_t value)
{
#if !ON_PC_CACLE
    set_hcn_usr_param(HCN_PARAM_MILE_FORMAT, (void*)&value) ;
#endif
    return ;
}

//亮度等级
uint8_t vehicle_get_param_brightness()
{
    uint8_t value ;
#if !ON_PC_CACLE
    if (get_hcn_usr_param(HCN_PARAM_BRIGHTNESS_LEVEL, &value) )
        return value ;
#endif
    return 0 ;

}

void vehicle_set_param_brightness(uint8_t value)
{
#if !ON_PC_CACLE
    set_hcn_usr_param(HCN_PARAM_BRIGHTNESS_LEVEL, (void*)&value) ;
    set_backlight_level(value);
#endif
    
    return ;
}

//主题
uint8_t vehicle_get_param_display()
{
    uint8_t value ;
#if !ON_PC_CACLE
    if (get_hcn_usr_param(HCN_PARAM_THEME, &value) )
        return value ;
#endif
    return 0 ;

}

void vehicle_set_param_display(uint8_t value)
{
#if !ON_PC_CACLE
    set_hcn_usr_param(HCN_PARAM_THEME, (void*)&value) ;
#endif
    return ;
}

//蓝牙开关
uint8_t vehicle_get_param_bluetooth()
{
    uint8_t value ;
#if !ON_PC_CACLE
    if (get_hcn_usr_param(HCN_PARAM_BT_SWITCH, &value) )
        return value ;
#endif
    return 0 ;

}

void vehicle_set_param_bluetooth(uint8_t value)
{
#if !ON_PC_CACLE
    set_hcn_usr_param(HCN_PARAM_BT_SWITCH, (void*)&value) ;
#endif
    return ;
}

//毫米波雷达开关
uint8_t vehicle_get_param_radar()
{
    uint8_t value ;
#if !ON_PC_CACLE
    if (get_hcn_usr_param(HCN_PARAM_RADAR_SWITCH, &value) )
        return value ;
#endif
    return 1 ; ///< 默认开启
}

void vehicle_set_param_radar(uint8_t value)
{
#if !ON_PC_CACLE
    set_hcn_usr_param(HCN_PARAM_RADAR_SWITCH, (void*)&value) ;
#endif

    ///< 同步控制雷达数据上传
#ifdef HCN_MMWAVE_RADAR_ENABLE
    extern int mmwave_radar_data_switch(uint8_t enable);
    mmwave_radar_data_switch(value);
#endif

    return ;
}

//手机互联类型 0:CarPlay 1:亿连
uint8_t vehicle_get_param_carlink_type()
{
    uint8_t value ;
#if !ON_PC_CACLE
    if (get_hcn_usr_param(HCN_PARAM_CARLINK_TYPE, &value) )
        return value ;
#endif
    return 0 ; ///< 默认CarPlay
}

void vehicle_set_param_carlink_type(uint8_t value)
{
#if !ON_PC_CACLE
    set_hcn_usr_param(HCN_PARAM_CARLINK_TYPE, (void*)&value) ;
#endif
    return ;
}

//时间制式（UI 域：0:24小时制 1:12小时制）。
//注意 usr_setting_t.time_format 注释为准：0:12小时制 1:24小时制——两域相反，
//读写各做一次取反换算
uint8_t vehicle_get_param_time_format()
{
    uint8_t value ;
#if !ON_PC_CACLE
    if (get_hcn_usr_param(HCN_PARAM_TIME_FORMAT, &value) )
        return (uint8_t)!value ;   /* usr 0=12h → UI 1；usr 1=24h → UI 0 */
#else
    /* PC 桩：本地模拟寄存器（UI 域），支持 12/24h 制切换往返验证 */
    return s_sim_time_format ;
#endif
    return 0 ; ///< 默认24小时制
}

void vehicle_set_param_time_format(uint8_t value)
{
#if !ON_PC_CACLE
    uint8_t raw = (uint8_t)!value ;
    set_hcn_usr_param(HCN_PARAM_TIME_FORMAT, (void*)&raw) ;
#else
    s_sim_time_format = (value == 1) ? 1 : 0 ;
#endif
    return ;
}

//音量等级 0-40(2026-11-12 重刻度): 开机初值读 usr_param(HCN_PARAM_VOLUME,audio_manage_param_poll 停调落盘);
//读取失败或 PC 返回 15(= HCN_AUDIO_DFL_VOLUME,hcn_config.h 出厂默认);
//存储值 41~100 为旧 0-100 刻度,响度保持迁移(v<50 归格 1,50..100 线性铺 1..40)
//——与 audio_manage am_volume_restore_from_param 的迁移公式一致
uint8_t vehicle_get_param_volume()
{
    uint8_t value ;
#if !ON_PC_CACLE
    if (get_hcn_usr_param(HCN_PARAM_VOLUME, &value) ) {
        if (value > 40)
            value = (value < 50) ? 1u : (uint8_t)(1u + ((value - 50u) * 39u + 25u) / 50u);
        return value ;
    }
#endif
    return 5 ;
}

//音量写穿功放: audio_manage_set_volume 立即生效并打脏标记,持久化由
//audio_manage_param_poll(停调 3s)统一落盘,UI 不直接写 flash
void vehicle_set_volume(uint8_t value)
{
#if !ON_PC_CACLE
#ifdef HCN_AUDIO_MANAGE_ENABLE
    audio_manage_set_volume(value);
#endif
#endif
    return ;
}

//能量回馈等级 1:一档 2:二档(调用接口预留:持久化由底层接入,未接入前
//读恒返回默认1档,写为空操作,仅 model 内存值驱动 UI)
uint8_t vehicle_get_param_regen_level()
{
#if !ON_PC_CACLE
    /* TODO(底层): 接入 usr_param 后从 HCN_PARAM_REGEN_LEVEL 读取 */
#endif
    return 1 ; ///< 默认1档
}

void vehicle_set_param_regen_level(uint8_t value)
{
#if !ON_PC_CACLE
    /* TODO(底层): 接入 usr_param 后写 HCN_PARAM_REGEN_LEVEL */
    (void)value ;
#endif
    return ;
}