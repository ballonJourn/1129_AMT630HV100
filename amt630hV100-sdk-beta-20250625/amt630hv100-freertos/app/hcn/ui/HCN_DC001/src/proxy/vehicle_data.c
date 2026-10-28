#include <stddef.h>
#include <stdbool.h>
#include "vehicle_data.h"
#include "view/home_view/common.h"
#include "vehicle_param/vehicle_param.h"
#include "storage_param1/hcn_usr_param.h"
#include "carlink_cb/hcn_carlink_cb.h"
#if !ON_PC_CACLE
#include "common/version/hcn_version.h"
#include "uart_communicate/hcn_uart_parse_cmd.h"
#endif

typedef struct {
  veh_signal_e signal_lamp;
  uint8_t veh_data;   /* veh_data_e 值；0xFF = 底层暂无对应信号 */
} Signal_Lamp_Mapping_t;

/* 底层暂无对应信号的 UI 灯占位值：命中后跳过数据表查询，按灯灭处理 */
#define VEH_SIGNAL_UNMAPPED 0xFF


static const Signal_Lamp_Mapping_t signalMaps[] = {
    { SIG_MCU_ReadyLight,                     VEH_LIGHT_READY           } ,  
    { SIG_BCM_12V_LowBattery,                 VEH_BATT_12V_LOW          } ,  
    { SIG_BCU_CC_Connect,                     VEH_CC_CONNECT_STATUS     } , 
    { SIG_BCU_StateofCharge,                  VEH_TRAM_REMAIN_BATTARY   } ,  
    { SIG_BCU_HighVoltageCircuitOpenWarning,  VEH_HV_CIRCUIT_OPEN_WARN  } ,  
    { SIG_MCU_Motor_ECU_HighTem,              VEH_MCU_HIGH_TEMP         } , 
    { SIG_MCU_FailureRank,                    VEH_MCU_FAILURE_RANK      } , 
    { SIG_BCU_FailureRank,                    VEH_BMS_FAILURE_RANK      } , 
    { SIG_MCU_FailureRank_Limp,               VEH_MCU_FAILURE_RANK      } , 
    { SIG_EPB_WarningLamp,                    VEH_EPB_WARNING_LAMP      } , 
    { SIG_EPS_Fault,                          VEH_EPS_FAULT             } , 
    { SIG_BCM_RelayWarning,                   VEH_RELAY_WARNING         } , 
    { SIG_BCM_SunSensor,                      VEH_SUN_SENSOR            } , 
    { SIG_Brake_FluidLow,                     VEH_LIGHT_BRAKE           } , 
    { SIG_BCU_CurrentCharge,                  VEH_CHARGE_STATE          } , 
    { SIG_BCM_SeatbeltBuckle,                 VEH_SEATBELT              } , 
    { SIG_BCM_TurnIndicatorLeft,              VEH_INDICATOR_TURN_LEFT   } , 
    { SIG_BCM_TurnIndicatorRight,             VEH_INDICATOR_TURN_RIGHT  } , 
    { SIG_BCM_PositionLight,                  VEH_LIGHT_LOCATION        } , 
    { SIG_BCM_HighBeam,                       VEH_LIGHT_HIGH_BEAM       } , 
    { SIG_EPB_ParkLamp,                       VEH_EPB_PARK_LAMP         } , 
    { SIG_DCM_LeftDoorAjar,                   VEH_LEFT_DOOR_AJAR        } , 
    { SIG_DCM_RightDoorAjar,                  VEH_RIGHT_DOOR_AJAR       } , 
    { SIG_BCM_RearTrunkAjar,                  VEH_REAR_TRUNK_AJAR       } , 
    { SIG_BCM_Warning_RKE_LOW_BATT,           VEH_RKE_LOW_BATT_WARN     } ,  
    { SIG_BCM_Indication_UID_CloserToStorage, VEH_UID_CLOSER_TO_STORAGE } ,  
    { SIG_BCM_WarningBrakeNoKeyFound,         VEH_BRAKE_NO_KEY          } ,  
    { SIG_BCM_Warning_keyInReminder,          VEH_KEY_IN_REMINDER       } ,  
    { SIG_BCM_DoorOpenLock,                   VEH_DOOR_OPEN_LOCK        } ,  
    { SIG_BCM_WarningDoorClosedNokeyFound,    VEH_DOOR_CLOSED_NO_KEY    } ,  
    { SIG_MCU_ShiftGearWarning,               VEH_SHIFT_GEAR_WARNING    } ,  
    { SIG_EPB_ShiftGearWarning,               VEH_EPB_SHIFT_GEAR_WARN   } ,  
    { SIG_EPB_LongPressToPark,                VEH_EPB_LONG_PRESS_PARK   } ,  
    { SIG_EPB_DrivingParkBrake,               VEH_EPB_DRIVING_PARK      } ,  
    /* ---- Excel 外保留项 ---- */
    { SIG_BT_Connected,                       VEH_BT_CONNECTED_STATUS   } ,
    { SIG_BCM_LowBeam,                        VEH_LIGHT_LOW_BEAM        } ,
    { SIG_BCM_AutoHeadlight,                  VEH_AUTO_HEADLIGH         } ,
    { SIG_BCM_BrakeLight,                     VEH_LIGHT_BRAKE           } ,
    { SIG_ABS_Lamp,                           VEH_LIGHT_ABS             } ,
};

static const int drvModeMaps[] = {
    [0] = DRV_MODE_N ,
    [1] = DRV_MODE_E ,
    [2] = DRV_MODE_S ,
};


#if ON_PC_CACLE
/* PC 模拟信号寄存器：vehicle_sim_set_signal 注入，signal_lamp 优先返回非 0 模拟值（演示/测试用） */
static int32_t s_sim_signals[SIG_SIGNAL_MAX];
/* PC 模拟车速/档位寄存器：reverse_page 等验证用，-1=未注入走桩默认值 */

#endif
static int32_t s_sim_speed = -1;
static int32_t s_sim_gear  = -1;

int32_t vehicle_get_data_signal_lamp(veh_signal_e lamp)
{
#if ON_PC_CACLE
    if (lamp >= 0 && lamp < SIG_SIGNAL_MAX && s_sim_signals[lamp] != 0) {
        return s_sim_signals[lamp];
    }
#endif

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

#if ON_PC_CACLE
/* PC 模拟信号注入（演示/测试）：置 0 恢复默认灭态 */
void vehicle_sim_set_signal(veh_signal_e sig, int32_t v)
{
    if (sig >= 0 && sig < SIG_SIGNAL_MAX) {
        s_sim_signals[sig] = v;
    }
}

/* PC 模拟注入（演示/测试）：车速 km/h；raw 为档位协议值 0x01=R 0x02=N 0x03=D 0x04=P */
void vehicle_sim_set_speed(int32_t v)
{
    #if ON_PC_CACLE
    s_sim_speed = v;
    #endif
}

void vehicle_sim_set_gear(int32_t raw)
{
     #if ON_PC_CACLE
    s_sim_gear = raw;
    #endif
}
#endif


int32_t vehicle_get_data_speed()
{
#if !ON_PC_CACLE
    int32_t speed = vehicle_get_data(VEH_SPEED_CURRENT) ;
    return speed > SPEED_MAX ? SPEED_MAX : speed;
#endif

    return s_sim_speed >= 0 ? s_sim_speed : 100 ;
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
    /* 档位原始值直传（协议 0x01=R 0x02=N 0x03=D 0x04=P），其它值由*/
    return vehicle_get_data(VEH_GEAR_POSITION);
#endif

    return s_sim_gear >= 0 ? s_sim_gear : 0 ;

}


int32_t vehicle_get_data_power()
{

#if !ON_PC_CACLE
    int32_t power = vehicle_get_data(VEH_TRAM_POWR);
    /* 功率带符号（正驱动/负回馈），上下限双向钳制 */
    if (power > POWER_MAX) power = POWER_MAX;
    if (power < POWER_MIN) power = POWER_MIN;
    return power;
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

/* 续航里程（km）：VEH_MILEAGE_ENDURANCE_A，量纲 0-ELECTRI_MAX(255)，越界钳到上限
 */
int32_t vehicle_get_data_endurance()
{
#if !ON_PC_CACLE
    int32_t endurance = vehicle_get_data(VEH_MILEAGE_ENDURANCE_A);
    return endurance > ELECTRI_MAX ? ELECTRI_MAX : endurance;
#endif

    return 0 ;
}

/* ===== 空调状态读取（掉电记忆 usr_param；can_tx_set_xxx 写入时同步持久化） ===== */

uint8_t vehicle_get_param_ac_mode(void)
{
#if !ON_PC_CACLE
    /* veh_ac_work_e/VEH_AC_WORK_OFF 仅板码头文件可 declaring，PC 桩环境无此类型，
     * 声明必须置于本保护内（否则 PC 编译 C2065） */
    veh_ac_work_e  mode = VEH_AC_WORK_OFF;

    mode = vehicle_get_ac_work_mode();
    return (uint8_t)mode;
#endif
    return 0;   /* PC 桩默认关闭 */
}

uint8_t vehicle_get_param_blower_level(void)
{
    uint8_t value = 0;
#if !ON_PC_CACLE
    value = (uint8_t)vehicle_get_data(VEH_AC_BLOWER_LEVEL);
    return value;   /* PC 桩默认 Off */
#endif
    return 0;   /* PC 桩默认 Off */
}

uint8_t  vehicle_get_param_intake_air(void)
{
    uint8_t value = 0;
#if !ON_PC_CACLE
    value = (uint8_t)vehicle_get_data(VEH_AC_INTAKE_AIR);
    return value;   /* PC 桩默认 Off */
#endif
    return 0;   /* PC 桩默认外循环 */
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

const char* veicle_get_data_sn()
{
#if !ON_PC_CACLE
    return hcn_bt_get_mac_addr();
#endif
    return "V1.0.0";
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