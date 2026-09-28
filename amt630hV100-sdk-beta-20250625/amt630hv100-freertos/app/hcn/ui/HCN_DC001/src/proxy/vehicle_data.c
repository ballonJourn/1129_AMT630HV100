#include <stddef.h>
#include <stdbool.h>
#include "vehicle_data.h"
#include "view/home_view/common.h"
#include "vehicle_param/vehicle_param.h"

#if !ON_PC_CACLE
#include "common/version/hcn_version.h"
#include "uart_communicate/hcn_uart_parse_cmd.h"
#endif

typedef struct {
  veh_signal_e signal_lamp;
  uint8_t veh_data;   /* veh_data_e 值；0xFF = 底层暂无对应信号（getter 跳过） */
} Signal_Lamp_Mapping_t;

#define VEH_INVALID_VALUE INT32_MIN
/* 底层暂无对应信号的 UI 灯占位值：命中后跳过数据表查询，按灯灭处理 */
#define VEH_SIGNAL_UNMAPPED 0xFF


static const Signal_Lamp_Mapping_t signalMaps[] = {
    /* ---- top_bar 灯位（枚举序 = 从左到右，先行1后行2） ---- */
    { VEH_BATT_LOW      , VEH_BATT_12V_LOW        } ,  /* 黄电池：12V 低压故障 */
    { VEH_BT            , VEH_BT_CONNECTED_STATUS } ,
    { VEH_HIGH_BEAM     , VEH_LIGHT_HIGH_BEAM     } ,
    { VEH_LOW_BEAM      , VEH_LIGHT_LOW_BEAM      } ,
    { VEH_AUTO_BEAM     , VEH_AUTO_HEADLIGH       } ,
    { VEH_BRAKE         , VEH_LIGHT_BRAKE         } ,
    { VEH_LEFT          , VEH_INDICATOR_TURN_LEFT } ,  /* 绿 ←：左转向灯 */
    { VEH_READY         , VEH_LIGHT_READY         } ,
    { VEH_RIGHT         , VEH_INDICATOR_TURN_RIGHT} ,  /* 绿 →：右转向灯 */
    { VEH_CHARGE        , VEH_CC_CONNECT_STATUS   } ,  /* 充电枪连接 */
    { VEH_HV_FAULT      , VEH_BMS_FAILURE         } ,  /* 电池堆叠!：BMS 系统故障 */
    { VEH_BRAKE_FAULT   , VEH_SIGNAL_UNMAPPED     } ,  /* (！)：底层暂无制动故障灯信号 */
    { VEH_EPB_WARNING   , VEH_EPB_WARNING_LAMP    } ,  /* 黄 P：EPB 警告/闪烁 */
    { VEH_EPB_APPLIED   , VEH_EPB_SYSTEM_STATUS   } ,  /* 红 P：驻车施加/过渡态 */
    { VEH_VEHICLE_FAULT , VEH_SIGNAL_UNMAPPED     } ,  /* 车!：底层暂无整车故障汇总信号 */
    { VEH_ABS           , VEH_LIGHT_ABS           } ,
    { VEH_EPS           , VEH_EPS_FAULT           } ,  /* EPS 文字：0 正常 1 黄 2 红 */
    { VEH_BELT          , VEH_SEATBELT            } ,  /* 安全带：1=未系亮 */
    { VEH_BATT_FAULT    , VEH_SIGNAL_UNMAPPED     } ,  /* +/-红电池：底层暂无充电系统故障信号 */
};

static const int drvModeMaps[] = {
    [0] = DRV_MODE_N ,
    [1] = DRV_MODE_E ,
    [2] = DRV_MODE_S ,
};


int32_t vehicle_get_data_signal_lamp(veh_signal_e lamp)
{
    int count = sizeof(signalMaps) / sizeof(Signal_Lamp_Mapping_t) ;
    for (size_t i = 0; i < count; i++){
        if (signalMaps[i].signal_lamp == lamp){
            #if  ON_PC_CACLE == 0
            if (signalMaps[i].veh_data == VEH_SIGNAL_UNMAPPED) 
                return 0 ;
            return vehicle_get_data((veh_data_e)signalMaps[i].veh_data);
            #endif
            break ;
        }
    }
    return VEH_INVALID_VALUE;
}


int32_t vehicle_get_data_speed()
{
#if !ON_PC_CACLE
    int32_t speed = vehicle_get_data(VEH_SPEED_CURRENT) ;
    return speed > SPEED_MAX ? SPEED_MAX : speed;
#endif

    return 0 ; 
}


int32_t vehicle_get_data_rpm()
{
#if !ON_PC_CACLE
    int32_t rpm = vehicle_get_data(VEH_SPEED_ENGINE);
    return rpm > RPM_MAX ? RPM_MAX : rpm;
#endif

    return 0 ; 
}


int32_t vehicle_get_data_gear() 
{
#if !ON_PC_CACLE
    int32_t gear_id = vehicle_get_data(VEH_GEAR_POSITION);
    return (gear_id > GEAR_MAX) ?  GEAR_N : gear_id ;
#endif 

    return 0 ; 

}


int32_t vehicle_get_data_power() 
{

#if !ON_PC_CACLE
    int32_t power = vehicle_get_data(VEH_TRAM_POWR);
    return power > POWER_MAX ? POWER_MAX : power;
#endif

    return 0 ; 
}

int32_t vehicle_get_data_drv_mode() 
{
#if !ON_PC_CACLE
    int32_t drv_mode = vehicle_get_data(VEH_DRIVE_MODE);
    return drv_mode > DRV_MODE_S ? VEH_INVALID_VALUE : drvModeMaps[drv_mode] ;
#endif

    return 0 ; 
}

int32_t vehicle_get_data_remain_battary() 
{
#if !ON_PC_CACLE
    int32_t remain_battary = vehicle_get_data(VEH_TRAM_REMAIN_BATTARY);
    return remain_battary;
#endif

    return 0 ; 
}

//mode  0：day 1:night
int32_t vehicle_get_data_current_display()
{
#if !ON_PC_CACLE
    int32_t value = vehicle_get_data(VEH_CUR_DISPALY_MODE);
    /* 显示模式码枚举见 vehicle_data.h（display_option_e） */
    return ( value == 0 ) ? DISPLAY_DAY_OPTION : DISPLAY_NIGHT_OPTION ;
#endif

    return 0 ;
}

const char* veicle_get_data_version()
{
#if !ON_PC_CACLE
    return get_soc_version();
#endif
    return " ";
}

const char* veicle_get_data_mcu_ver()
{
#if !ON_PC_CACLE
    return get_mcu_version();
#endif
    return " ";
}

/////< 0:not enter  1:enter ota page  2:exit ota page
void vehicle_set_ota_page_state(int32_t state)
{
#if !ON_PC_CACLE
    vehicle_set_data(VEH_ENTER_OTA_PAGE_STATE , state);
#endif
}


int32_t vehicle_get_ota_state()
{
#if !ON_PC_CACLE
    int32_t ota_state = vehicle_get_data(VEH_OTA_START_STATUS);
    return ota_state ;
#endif   
    return 0 ;
}