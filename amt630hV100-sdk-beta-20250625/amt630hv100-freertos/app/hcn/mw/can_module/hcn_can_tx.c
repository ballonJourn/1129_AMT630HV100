/**
*
* @file hcn_can_tx.c
*
* @brief CAN 发送模块 - 对应 CAN 矩阵 S02 V1.0_20260901 Tx signals (Motorola LSB)
*
* @ingroup PackageName
*
* @date	2026/09/02
* @author och
*
*/

#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"
#include "semphr.h"
#include <string.h>
#include <stdint.h>
#include "board.h"
#include "chip.h"
#include "can.h"
#include "can_module/hcn_can_tx.h"
#include "can_module/hcn_can_sig.h"
#include "log/hcn_log.h"
#include "vehicle_param/vehicle_param.h"
#include "uart_communicate/hcn_uart_send_cmd.h"   ///< send_mcu_ac_mode(AC 模式变化/恢复同步串口上报)
#include "storage_param2/hcn_mile_param.h"
#if defined(HCN_NOR_FLASH_PARAM_ENABLE)
#include "storage_param1/hcn_usr_param.h"
#endif

#define HCN_CAN_TX_ENABLE

#ifdef HCN_CAN_TX_ENABLE

///< TX 镜像:0x348 各信号当前值(信号定义见《S01A CAN Matrix V1.1_20260914》Tx signals)
typedef struct {
    uint8_t light_key;        ///< 3bit, 矩阵初始值 0x3=AutoLightOn
    uint8_t ac_mode;          ///< AC 模式(UI语义): 0:关 1:制冷 2:制热 3:除霜 4:除雾 5:通风
                              ///< (CAN AcKeyState 发 0~4;5=通风映射为 AcKeyState=0,仅风机工作)
    uint8_t blower_level;     ///< 2bit,  0:OFF 1~3:Level1~3
    uint8_t intake_air;       ///< 1bit,  0:Fresh 1:Recirculation
    uint8_t shut_down_req;    ///< 2bit (一次性)
    uint8_t epb_park_button;  ///< 1bit
    uint8_t local_lock;       ///< 2bit (一次性)
    uint8_t interior_light;   ///< 2bit (一次性)
    uint8_t mcu_regen_level;  ///< 2bit, 0:level 1  1:level 2
    uint8_t eco_mode;         ///< 2bit,0:Inactive 1:20km/h 2:25km/h 3:50km/h
    uint8_t lock_horn;        ///< 2bit
    uint8_t autolock;         ///< 1bit
} hmi_ctrl_cmd_t;

///< 一次性命令:发出后维持 3 帧再回 0
typedef struct {
    uint8_t value;     ///< 当前待发值(0=空闲)
    uint8_t remain;    ///< 剩余发送帧数
} tx_oneshot_t;

static hmi_ctrl_cmd_t s_ctrl = {
    .light_key = 0x03,   ///< 灯光开关状态默认:自动大灯开启(矩阵 Initial Value 0x3)
};

/* ===== AC 空调状态持久化(usr_param 三字段,UI 语义) =====
 * ac_mode(0~5,含通风)/intake_air_state/blower_level_state。
 * UI 经 can_tx_set_ac_mode/blower_level/intake_air 修改时同步保存;
 * 上电由 ac_state_restore() 异步恢复(usr_param 就绪后读回,不阻塞 boot),
 * 恢复后按 0x348 周期发送空调控制请求。 */
#if defined(HCN_NOR_FLASH_PARAM_ENABLE)
static uint8_t s_ac_restore_pending = 1;    ///< 待从 usr_param 恢复空调状态

/* 恢复:usr_param 异步就绪后读回;一次成功(或调用方显式设置过)即不再回放。
 * 放在 TX 周期任务里逐周期重试,避免 init 阻塞等待;旧数据/异常值不回放。 */
static void ac_state_restore(void)
{
    uint32_t ac = 0, blower = 0, intake = 0;

    if (!s_ac_restore_pending || !get_recovery_usr_param()) {
        return;
    }
    s_ac_restore_pending = 0;
    if (get_hcn_usr_param(HCN_PARAM_AC_MODE, &ac) &&
        get_hcn_usr_param(HCN_PARAM_BLOWER_LEVEL_STATE, &blower) &&
        get_hcn_usr_param(HCN_PARAM_INTAKE_AIR_STATE, &intake)) {
        if ((ac <= 5) && (blower <= 3) && (intake <= 1)) {
            s_ctrl.ac_mode = (uint8_t)ac;
            s_ctrl.blower_level = (uint8_t)blower;
            s_ctrl.intake_air = (uint8_t)intake;
            hcn_log_info("ac state restore: ac=%u blower=%u intake=%u",
                         s_ctrl.ac_mode, s_ctrl.blower_level, s_ctrl.intake_air);
            /* 恢复值串口上报 MCU——与握手上报互斥(见 can_tx_ac_state_ready):
             * 握手尚未完成时跳过(由握手路径上报), 已完成才在此补发,
             * 保证 MCU 启动期恰好收到一帧 AC 状态 */
#if defined(HCN_UART_COMM_ENABLE)
            {
                extern bool get_handshake_state(void);
                if (get_handshake_state()) {
                    send_mcu_ac_mode(s_ctrl.ac_mode);
                }
            }
#endif
        }
    }
}

/* 保存单项(低频按键操作,set 命中即同步写 flash,可接受) */
static void ac_param_save(uint32_t v, usr_param_handle_e id)
{
    if (set_hcn_usr_param(id, &v) == false) {
        hcn_log_warn("ac param save fail (param not ready?)");
    }
}
#else
#define ac_state_restore()   do { } while (0)
#endif /* HCN_NOR_FLASH_PARAM_ENABLE */
static tx_oneshot_t s_oshut;
static tx_oneshot_t s_olock;
static tx_oneshot_t s_ointer;

///< 0x32B HMI_CurrentStatus 镜像
static uint8_t s_warm_status;

///< 0x411 NM 标志
static uint8_t s_nm_sleep_ready = 0;
static uint8_t s_nm_awake_poweron = 0;
static uint8_t s_nm_awake_ota = 0;
static uint8_t s_nm_awake_sysreset = 0;
static uint8_t s_nm_awake_regular = 0;

///< 0x611 诊断
static uint32_t s_diag_fault_mask = 0;
static uint16_t s_sw_version = 1;
static uint8_t  s_hw_version = 1;

#define TX_ONESHOT_FRAMES  (3u)

static uint8_t tx_oneshot_proc(tx_oneshot_t *o) {
    uint8_t v = 0;
    if (o->remain > 0) {
        v = o->value;
        if (--o->remain == 0) {
            o->value = 0;
        }
    }
    return v;
}

/* ===== 0x348 HMI_ControlCommand setter ===== */
void can_tx_set_light_key(uint8_t val)   { s_ctrl.light_key = val; }

/* ===== AC 空调控制 API(UI 设置模块调用):写镜像 + 同步持久化 ===== */
uint8_t can_tx_get_ac_mode(void)
{
    return s_ctrl.ac_mode;
}

uint8_t can_tx_ac_state_ready(void)
{
#if defined(HCN_NOR_FLASH_PARAM_ENABLE)
    return !s_ac_restore_pending;   ///< 0=仍待从 usr_param 恢复(状态未落定)
#else
    return 1;                       ///< 无参数区, 镜像值即最终值
#endif
}

void can_tx_set_ac_mode(uint8_t mode)
{
    if (mode > 5) {
        return;             ///< 0:关 1:制冷 2:制热 3:除霜 4:除雾 5:通风
    }
    if (mode == s_ctrl.ac_mode) {
        return;             ///< 未变化不重发(RESTORE/握手路径另行上报)
    }
    s_ctrl.ac_mode = mode;
#if defined(HCN_NOR_FLASH_PARAM_ENABLE)
    s_ac_restore_pending = 0;   ///< 显式设置后以当前值为准,不再回放存储值
    ac_param_save(mode, HCN_PARAM_AC_MODE);
#endif
    /* AC 模式变化同步串口上报 MCU(UART_MCU_CMD_AC_MODE, 2026-11-16) */
#if defined(HCN_UART_COMM_ENABLE)
    send_mcu_ac_mode(mode);
#endif
}

void can_tx_set_blower_level(uint8_t val)
{
    if (val > 3) {
        return;             ///< 0:OFF 1~3:Level1~3
    }
    if ((s_ctrl.ac_mode == 5) && (val == 0)) {
        return;             ///< 通风模式下风速仅 1~3 级,关风机须经模式切出
    }
    s_ctrl.blower_level = val;
#if defined(HCN_NOR_FLASH_PARAM_ENABLE)
    s_ac_restore_pending = 0;
    ac_param_save(val, HCN_PARAM_BLOWER_LEVEL_STATE);
#endif
}

void can_tx_set_intake_air(uint8_t val)
{
    if (val > 1) {
        return;             ///< 0:Fresh 1:Recirculation
    }
    s_ctrl.intake_air = val;
#if defined(HCN_NOR_FLASH_PARAM_ENABLE)
    s_ac_restore_pending = 0;
    ac_param_save(val, HCN_PARAM_INTAKE_AIR_STATE);
#endif
}

void can_tx_set_epb_park_button(uint8_t val){ s_ctrl.epb_park_button = val; }
void can_tx_set_eco_mode(uint8_t val)    { s_ctrl.eco_mode = val; }
void can_tx_set_lock_horn(uint8_t val)   { s_ctrl.lock_horn = val; }
void can_tx_set_mcu_regen_level(uint8_t val) { s_ctrl.mcu_regen_level = val; }
void can_tx_set_autolock(uint8_t val)    { s_ctrl.autolock = val; }

void can_tx_set_shut_down_req(uint8_t val) {
    s_oshut.value = val;
    s_oshut.remain = TX_ONESHOT_FRAMES;
}
void can_tx_set_local_lock(uint8_t val) {
    s_olock.value = val;
    s_olock.remain = TX_ONESHOT_FRAMES;
}
void can_tx_set_interior_light(uint8_t val) {
    s_ointer.value = val;
    s_ointer.remain = TX_ONESHOT_FRAMES;
}

/* ===== 0x32B HMI_CurrentStatus setter ===== */
void can_tx_set_warm_status(uint8_t val) { s_warm_status = val; }

/* ===== 0x411 HMI_NM setter ===== */
void can_tx_set_nm_sleep_ready(uint8_t on) { s_nm_sleep_ready = on; }
void can_tx_set_nm_stayawake(uint8_t power_on, uint8_t ota,
                             uint8_t sys_reset, uint8_t regular_wake) {
    s_nm_awake_poweron = power_on;
    s_nm_awake_ota = ota;
    s_nm_awake_sysreset = sys_reset;
    s_nm_awake_regular = regular_wake;
}

/* ===== 0x611 HMI_Diagnosis1 setter ===== */
void can_tx_set_diag_fault_mask(uint32_t mask) { s_diag_fault_mask = mask; }
void can_tx_set_software_version(uint16_t ver){ s_sw_version = ver; }
void can_tx_set_hardware_version(uint8_t ver) { s_hw_version = ver; }

/* ============================ 组帧 ============================ */

///< 0x348 HMI_ControlCommand (Cycle 100ms)
static void tx_348_msg_fun(CanPort_t *cap) {
    CanMsg txmsg;
    memset(&txmsg, 0, sizeof(txmsg));
    txmsg.IDE = CAN_Id_Standard;
    txmsg.DLC = 8;
    txmsg.StdId = 0x348;

    ac_state_restore();     ///< 上电按存储的空调状态发送(usr_param 就绪后一次)

    uint8_t shut = tx_oneshot_proc(&s_oshut);
    uint8_t lock = tx_oneshot_proc(&s_olock);
    uint8_t inter = tx_oneshot_proc(&s_ointer);

    can_sig_set(txmsg.Data, 0, 3, s_ctrl.light_key);       ///< byte0 bit0
    can_sig_set(txmsg.Data, 3, 3,
                (s_ctrl.ac_mode <= 4) ? s_ctrl.ac_mode : 0);   ///< byte0 bit3(5=通风发0,仅风机工作)
    can_sig_set(txmsg.Data, 6, 2, s_ctrl.blower_level);    ///< byte0 bit6
    can_sig_set(txmsg.Data, 8, 1, s_ctrl.intake_air);      ///< byte1 bit8
    can_sig_set(txmsg.Data, 14, 2, shut);                  ///< byte1 bit14
    can_sig_set(txmsg.Data, 16, 2, s_ctrl.mcu_regen_level);///< byte2 bit16
    can_sig_set(txmsg.Data, 18, 1, s_ctrl.epb_park_button);///< byte2 bit18
    can_sig_set(txmsg.Data, 24, 2, lock);                  ///< byte3 bit24
    can_sig_set(txmsg.Data, 26, 2, inter);                 ///< byte3 bit26
    can_sig_set(txmsg.Data, 32, 2, s_ctrl.eco_mode);       ///< byte4 bit32
    can_sig_set(txmsg.Data, 34, 2, s_ctrl.lock_horn);      ///< byte4 bit34
    can_sig_set(txmsg.Data, 36, 1, s_ctrl.autolock);       ///< byte4 bit36

    iCanWrite(cap, &txmsg, 1, 0);
}

///< 0x32B HMI_CurrentStatus (Cycle 100ms) - S02 矩阵新增发送报文
static void tx_32b_msg_fun(CanPort_t *cap) {
    CanMsg txmsg;
    memset(&txmsg, 0, sizeof(txmsg));
    txmsg.IDE = CAN_Id_Standard;
    txmsg.DLC = 8;
    txmsg.StdId = 0x32B;

    can_sig_set(txmsg.Data, 12, 1, s_warm_status);         ///< byte1 bit12

    iCanWrite(cap, &txmsg, 1, 0);
}

///< 0x500 HMI_TotalOdometer (Cycle 1000ms)
static void tx_500_msg_fun(CanPort_t *cap) {
    CanMsg txmsg;
    memset(&txmsg, 0, sizeof(txmsg));
    txmsg.IDE = CAN_Id_Standard;
    txmsg.DLC = 8;
    txmsg.StdId = 0x500;

    uint32_t odo = 0;
    get_hcn_mile_param(HCN_MILE_PARAM_ODO, &odo);
    odo /= 1000u;  ///< 存储单位为 m(uart mcu 上报 ODO=xxxm), 0x500 外发单位为 km(S10), 整数取整
    if (odo > 0xF423Fu) { ///< 999999 km, 超过矩阵可显示范围,发最大值
        odo = 0xF423Fu;
    }
    can_sig_set(txmsg.Data, 16, 24, odo);  ///< byte2 bit16, 单位 km

    iCanWrite(cap, &txmsg, 1, 0);
}

///< 0x411 HMI_NM (Cycle 100ms)
static void tx_411_msg_fun(CanPort_t *cap) {
    CanMsg txmsg;
    memset(&txmsg, 0, sizeof(txmsg));
    txmsg.IDE = CAN_Id_Standard;
    txmsg.DLC = 8;
    txmsg.StdId = 0x411;

    can_sig_set(txmsg.Data, 0, 1, s_nm_sleep_ready);        ///< byte0 bit0
    can_sig_set(txmsg.Data, 16, 1, s_nm_awake_poweron);     ///< byte2 bit16
    can_sig_set(txmsg.Data, 17, 1, s_nm_awake_ota);         ///< byte2 bit17
    can_sig_set(txmsg.Data, 18, 1, s_nm_awake_sysreset);    ///< byte2 bit18
    can_sig_set(txmsg.Data, 19, 1, s_nm_awake_regular);     ///< byte2 bit19

    iCanWrite(cap, &txmsg, 1, 0);
}

///< 0x611 HMI_Diagnosis1 (Cycle 1000ms)
static void tx_611_msg_fun(CanPort_t *cap) {
    CanMsg txmsg;
    memset(&txmsg, 0, sizeof(txmsg));
    txmsg.IDE = CAN_Id_Standard;
    txmsg.DLC = 8;
    txmsg.StdId = 0x611;

    ///< 诊断故障位(byte0..3,32bit 线性 LSB-first)
    uint16_t i;
    for (i = 0; i < 32; i++) {
        can_sig_set(txmsg.Data, i, 1, (s_diag_fault_mask >> i) & 0x01u);
    }
    ///< HMI_SoftwareVersion: byte5 bit40, 16bit
    can_sig_set(txmsg.Data, 40, 16, s_sw_version);
    ///< HMIHardwareVersion: byte7 bit56, 8bit
    can_sig_set(txmsg.Data, 56, 8, s_hw_version);

    iCanWrite(cap, &txmsg, 1, 0);
}

/* ============================ 周期调度 ============================ */

typedef void (*tx_fun_handle)(CanPort_t *cap);

typedef struct {
    uint32_t id;
    uint32_t start;     ///< 下次触发 tick
    uint32_t cycle;     ///< 周期 ms
    tx_fun_handle fun;
} can_tx_cycle_t;

static can_tx_cycle_t can_tx_cycle_msg[] = {
    {0x348, 5,   100, tx_348_msg_fun},
    {0x32B, 5,   100, tx_32b_msg_fun},
    {0x500, 10,  1000, tx_500_msg_fun},
    {0x411, 5,   100, tx_411_msg_fun},
    {0x611, 10,  1000, tx_611_msg_fun},
};

static const uint8_t can_tx_cycle_count =
    sizeof(can_tx_cycle_msg) / sizeof(can_tx_cycle_msg[0]);

static void can_tx_cycle_msg_proc(CanPort_t *cap) {
    TickType_t current_time = xTaskGetTickCount();
    uint8_t i;
    for (i = 0; i < can_tx_cycle_count; i++) {
        can_tx_cycle_t *p = &can_tx_cycle_msg[i];
        if ((uint32_t)current_time >= p->start) {
            p->start = (uint32_t)current_time + p->cycle;
            p->fun(cap);
        }
    }
}

static void can_txdemo_thread(void *param) {
    CanPort_t *cap = (CanPort_t *)param;

    for (;;) {
        can_tx_cycle_msg_proc(cap);
        vTaskDelay(pdMS_TO_TICKS(1));
    }
}

#endif /* HCN_CAN_TX_ENABLE */
 
int can_msg_tx_msg_init(CanPort_t *cap) {
    if (!cap) {
        hcn_log_error("can port is null!\n");
        return -1;
    }

#ifdef HCN_CAN_TX_ENABLE
    int ret = xTaskCreate(can_txdemo_thread,
                     "can_tx_cycle",
                     configMINIMAL_STACK_SIZE * 2,
                     cap,
                    configMAX_PRIORITIES / 3 + 1,
                     NULL);

    if (ret != pdPASS) {
        hcn_log_error("Failed to create CAN cyclic task\n");
        return -1;
    }
#endif

    return 0;
}
