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
#include "storage_param2/hcn_mile_param.h"

//#define HCN_CAN_TX_ENABLE

#ifdef HCN_CAN_TX_ENABLE

///< TX 镜像:0x348 各信号当前值
typedef struct {
    uint8_t light_key;        ///< 3bit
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

static hmi_ctrl_cmd_t s_ctrl;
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
static uint16_t s_sw_version = 0;
static uint8_t  s_hw_version = 0;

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

    uint8_t shut = tx_oneshot_proc(&s_oshut);
    uint8_t lock = tx_oneshot_proc(&s_olock);
    uint8_t inter = tx_oneshot_proc(&s_ointer);

    can_sig_set(txmsg.Data, 0, 3, s_ctrl.light_key);       ///< byte0 bit0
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
    if (odo > 0xFFFFFFu) {
        odo = 0xFFFFFFu;
    }
    can_sig_set(txmsg.Data, 16, 24, odo);  ///< byte2 bit16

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
                     configMINIMAL_STACK_SIZE,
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
