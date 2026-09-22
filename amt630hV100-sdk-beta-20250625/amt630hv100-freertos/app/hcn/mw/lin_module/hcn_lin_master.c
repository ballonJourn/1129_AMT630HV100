/**
*
* @file hcn_lin_master.c
*
* @brief LIN主节点调度与网络管理 - 调度表轮询(基时/帧时隙),
*       Go-to-Sleep睡眠命令,唤醒信号,从节点响应错误/网络无通信监测;
*       收发数据挂钩信号层(hcn_lin_sig)与诊断层(hcn_lin_diag)
*
* @ingroup PackageName
*
* @date	2026/08/26
* @author och
*
*/

#include <string.h>
#include <FreeRTOS.h>
#include "task.h"
#include "log/hcn_log.h"
#include "lin_module/hcn_lin.h"

#ifdef HCN_LIN_ENABLE

///< 响应错误置DTC阈值(规范6.2:连续4次)
#define LIN_RESPONSE_ERR_MAX    (4)

///< 调度任务栈/优先级(参照uart_mcu/can_module任务配置)
#define LIN_TASK_STACK_SIZE     (configMINIMAL_STACK_SIZE * 3)
#define LIN_TASK_PRIORITY       (configMAX_PRIORITIES / 3)

///< 网络管理状态(规范4.1:关闭/初始化/常规运行/睡眠)
typedef enum {
    LIN_STATE_INIT = 0,   ///< 初始化(任务未起)
    LIN_STATE_OPERATE,    ///< 常规运行
    LIN_STATE_SLEEP,      ///< 睡眠
} lin_state_e;

///< Go-to-Sleep命令数据场(规范表10)
static const uint8_t lin_sleep_payload[LIN_FRAME_DATA_MAX] = {
    0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFE, 0xFF
};

/**
 * @brief 调度表定义(帧时隙为基时整数倍)
 * @note  依据《S01 LIN communication LDF_V1.0_20240620_Release》:
 *        唯一从节点SWB(方向盘),无条件帧SWB_01(ID=49/0x31,8字节,从发);
 *        LDF调度表"Dynamic"为SWB_01 delay 20ms x5,等效20ms连续轮询
 */
#ifdef HCN_LIN_USB_SIM_DEBUG
///< USB串口板模拟联调:时隙放宽至200ms,匹配core层150ms响应窗口(出货勿开)
#define LIN_SCHED_SLOT_MS (200)
#else
///< LDF标称时隙20ms
#define LIN_SCHED_SLOT_MS (20)
#endif

static const lin_sched_entry_t g_lin_sched_table[] = {
    {.frame_id = 0x31, .len = 8, .dir = LIN_DIR_SLAVE_RX, .slot_ms = LIN_SCHED_SLOT_MS},  ///< SWB_01
};

#define LIN_SCHED_TABLE_LEN  (sizeof(g_lin_sched_table) / sizeof(g_lin_sched_table[0]))

///< 帧运行时状态
typedef struct {
    uint8_t  tx_buf[LIN_FRAME_DATA_MAX];    ///< 主发帧数据镜像(初始值0xFF,规范5.2.1)
    uint8_t  rx_err_cnt;                    ///< 连续响应错误计数
    bool     err_reported;                  ///< 错误已上报(用于恢复通知)
} lin_frame_ctx_t;

static lin_frame_ctx_t s_frame_ctx[LIN_SCHED_TABLE_LEN];
static lin_rx_cb_t  s_rx_cb  = NULL;
static lin_err_cb_t s_err_cb = NULL;
static volatile lin_state_e s_state = LIN_STATE_INIT;
static volatile bool s_sched_running = false;
static volatile bool s_inited = false;
static TickType_t s_last_rx_ok_tick = 0;
static bool s_bus_err_reported = false;

///< 信号层/诊断层/帧层接口
extern void lin_sig_rx_process(uint8_t frame_id, const uint8_t *data, uint8_t len);
extern void lin_sig_tx_init(void);
extern void lin_diag_err_notify(lin_err_e err, uint8_t frame_id, bool is_set);
extern int  lin_core_init(void);
extern int  lin_send_header(uint8_t pid);
extern int  lin_read_response(uint8_t pid, uint8_t *data, uint8_t len);
extern int  lin_write_response(uint8_t pid, const uint8_t *data, uint8_t len);
extern void lin_send_wakeup_signal(void);
extern void lin_flush_rx(void);
extern uint8_t lin_pid_calc(uint8_t frame_id);
extern uint32_t lin_sig_get(const uint8_t *data, uint16_t start_bit, uint8_t bit_len);
extern void lin_sig_set(uint8_t *data, uint16_t start_bit, uint8_t bit_len, uint32_t val);

///< 调度表总周期ms(用于网络无通信判定:3.5倍调度周期,规范6.4)
static uint32_t lin_sched_total_ms(void) {
    uint32_t total = 0;

    for (uint32_t i = 0; i < LIN_SCHED_TABLE_LEN; i++) {
        if (g_lin_sched_table[i].frame_id == LIN_SCHED_FRAME_INVALID) {
            continue;
        }
        total += g_lin_sched_table[i].slot_ms;
    }

    return total;
}

///< 调度表内查找帧(跳过占位条目)
static int lin_sched_find(uint8_t frame_id) {
    for (uint32_t i = 0; i < LIN_SCHED_TABLE_LEN; i++) {
        if (g_lin_sched_table[i].frame_id == LIN_SCHED_FRAME_INVALID) {
            continue;
        }
        if (g_lin_sched_table[i].frame_id == frame_id) {
            return (int)i;
        }
    }

    return -1;
}

///< 错误分发:先诊断层(DTC),再用户回调
static void lin_err_report(lin_err_e err, uint8_t frame_id, bool is_set) {
    lin_diag_err_notify(err, frame_id, is_set);

    if (s_err_cb) {
        s_err_cb(err, frame_id, is_set);
    }
}

///< 处理一帧:发报头后按方向收/发响应场
static void lin_process_frame(uint32_t idx) {
    const lin_sched_entry_t *entry = &g_lin_sched_table[idx];
    lin_frame_ctx_t *ctx = &s_frame_ctx[idx];
    uint8_t pid = lin_pid_calc(entry->frame_id);
    uint8_t rx_buf[LIN_FRAME_DATA_MAX];

    if (lin_send_header(pid) != 0) {
        return;
    }

    if (entry->dir == LIN_DIR_MASTER_TX) {
        ///< 主发帧:发送响应场
        uint8_t tmp[LIN_FRAME_DATA_MAX];

        portENTER_CRITICAL();
        memcpy(tmp, ctx->tx_buf, entry->len);
        portEXIT_CRITICAL();

        lin_write_response(pid, tmp, entry->len);
        return;
    }

    ///< 从发帧:接收响应场
    if (lin_read_response(pid, rx_buf, entry->len) == 0) {
        ctx->rx_err_cnt = 0;
        s_last_rx_ok_tick = xTaskGetTickCount();
        if (ctx->err_reported) {
            ctx->err_reported = false;
            lin_err_report(LIN_ERR_RESPONSE, entry->frame_id, false);
        }

        ///< 信号落地(无效值/物理量转换/vehicle_set_data)后用户回调
        lin_sig_rx_process(entry->frame_id, rx_buf, entry->len);

        if (s_rx_cb) {
            s_rx_cb(entry->frame_id, rx_buf, entry->len);
        }
    } else {
        if (ctx->rx_err_cnt < 0xFF) {
            ctx->rx_err_cnt++;
        }
        if ((ctx->rx_err_cnt >= LIN_RESPONSE_ERR_MAX) && !ctx->err_reported) {
            ctx->err_reported = true;
            lin_err_report(LIN_ERR_RESPONSE, entry->frame_id, true);
        }
    }
}

///< 网络无通信监测(规范6.4.1,仅存在从发帧时有效)
static void lin_bus_timeout_check(bool has_rx_frame) {
    if (!has_rx_frame) {
        return;
    }

    ///< tTimeoutCommunication=3.5倍调度周期,钳位[100,1000]ms
    uint32_t timeout = lin_sched_total_ms() * 7 / 2;
    if (timeout < 100) {
        timeout = 100;
    }
    if (timeout > 1000) {
        timeout = 1000;
    }

    bool bus_timeout = ((xTaskGetTickCount() - s_last_rx_ok_tick) >
                        pdMS_TO_TICKS(timeout));

    if (!s_bus_err_reported && bus_timeout) {
        s_bus_err_reported = true;
        lin_err_report(LIN_ERR_BUS, 0, true);
    } else if (s_bus_err_reported && !bus_timeout) {
        ///< 仅真实恢复(超时解除,成功接收刷新过s_last_rx_ok_tick)才清除;
        ///< 原实现缺!bus_timeout条件,持续断链时每两帧振铃一次set/clear
        s_bus_err_reported = false;
        lin_err_report(LIN_ERR_BUS, 0, false);
    }
}

///< LIN主节点调度任务:顺序循环执行调度表(规范5.1)
static void lin_master_task(void *param) {
    (void)param;
    bool has_rx_frame = false;
    uint32_t valid_cnt = 0;

    for (uint32_t i = 0; i < LIN_SCHED_TABLE_LEN; i++) {
        if (g_lin_sched_table[i].frame_id == LIN_SCHED_FRAME_INVALID) {
            continue;
        }
        valid_cnt++;
        if (g_lin_sched_table[i].dir == LIN_DIR_SLAVE_RX) {
            has_rx_frame = true;
        }
    }

    if (valid_cnt == 0) {
        hcn_log_warn("lin sched table empty, task idle!\n");
    }

    s_last_rx_ok_tick = xTaskGetTickCount();
    s_sched_running = true;
    s_state = LIN_STATE_OPERATE;

    for (;;) {
        if (!s_sched_running || (s_state == LIN_STATE_SLEEP)) {
            vTaskDelay(pdMS_TO_TICKS(50));
            continue;
        }

        for (uint32_t i = 0; i < LIN_SCHED_TABLE_LEN; i++) {
            if (!s_sched_running || (s_state == LIN_STATE_SLEEP)) {
                break;
            }
            if (g_lin_sched_table[i].frame_id == LIN_SCHED_FRAME_INVALID) {
                continue;
            }

            lin_process_frame(i);
            lin_bus_timeout_check(has_rx_frame);

            ///< 帧时隙=基时* n,本帧占用后剩余时间等待
            vTaskDelay(pdMS_TO_TICKS(g_lin_sched_table[i].slot_ms));
        }
    }
}

///< 供信号层访问主发帧数据缓冲(仅初始化阶段/应用设置时使用)
uint8_t *lin_master_tx_buf_ptr(uint8_t frame_id) {
    int idx = lin_sched_find(frame_id);

    if (idx < 0) {
        return NULL;
    }

    if (g_lin_sched_table[idx].dir != LIN_DIR_MASTER_TX) {
        return NULL;
    }

    return s_frame_ctx[idx].tx_buf;
}

int lin_module_init(void) {
    if (s_inited) {
        return 0;
    }

    if (lin_core_init() != 0) {
        return -1;
    }

    ///< 主发帧数据初始值0xFF(规范3.4/5.2.1:未用位置1),
    ///< 再按信号初始值表覆写(规范5.2.1)
    for (uint32_t i = 0; i < LIN_SCHED_TABLE_LEN; i++) {
        memset(s_frame_ctx[i].tx_buf, 0xFF, LIN_FRAME_DATA_MAX);
        s_frame_ctx[i].rx_err_cnt = 0;
        s_frame_ctx[i].err_reported = false;
    }
    lin_sig_tx_init();

    if (xTaskCreate(lin_master_task, "lin_master", LIN_TASK_STACK_SIZE, NULL,
                    LIN_TASK_PRIORITY, NULL) != pdPASS) {
        hcn_log_error("create lin master task fail!\n");
        return -1;
    }

    s_inited = true;
    hcn_log_info("lin module init ok!\n");

    return 0;
}

void lin_register_rx_cb(lin_rx_cb_t cb) {
    s_rx_cb = cb;
}

void lin_register_err_cb(lin_err_cb_t cb) {
    s_err_cb = cb;
}

int lin_set_tx_data(uint8_t frame_id, const uint8_t *data, uint8_t len) {
    int idx = lin_sched_find(frame_id);

    if ((idx < 0) || (!data) || (len == 0)) {
        return -1;
    }

    const lin_sched_entry_t *entry = &g_lin_sched_table[idx];
    if (entry->dir != LIN_DIR_MASTER_TX) {
        return -1;
    }

    if (len > entry->len) {
        len = entry->len;
    }

    uint8_t *tx_buf = s_frame_ctx[idx].tx_buf;

    portENTER_CRITICAL();
    memcpy(tx_buf, data, len);
    portEXIT_CRITICAL();

    return 0;
}

int lin_set_tx_sig(uint8_t frame_id, uint16_t start_bit, uint8_t bit_len, uint32_t val) {
    uint8_t *tx_buf = lin_master_tx_buf_ptr(frame_id);

    if (!tx_buf) {
        return -1;
    }

    portENTER_CRITICAL();
    lin_sig_set(tx_buf, start_bit, bit_len, val);
    portEXIT_CRITICAL();

    return 0;
}

int lin_master_stop(void) {
    if (!s_inited) {
        return -1;
    }

    s_sched_running = false;
    return 0;
}

int lin_master_start(void) {
    if (!s_inited) {
        return -1;
    }

    if (s_state == LIN_STATE_SLEEP) {
        return -1;
    }

    lin_flush_rx();
    s_sched_running = true;
    return 0;
}

int lin_goto_sleep(void) {
    if (!s_inited) {
        return -1;
    }

    ///< 完成当前调度后停止,发送睡眠命令(规范4.2.2)
    s_sched_running = false;
    vTaskDelay(pdMS_TO_TICKS(50));

    uint8_t pid = lin_pid_calc(LIN_FRAM_ID_SLEEP);
    if ((lin_send_header(pid) == 0) &&
        (lin_write_response(pid, lin_sleep_payload, LIN_FRAME_DATA_MAX) == 0)) {
        s_state = LIN_STATE_SLEEP;
        hcn_log_info("lin goto sleep sent!\n");
        return 0;
    }

    ///< 发送失败恢复运行
    s_sched_running = true;
    return -1;
}

int lin_wakeup(void) {
    if (!s_inited) {
        return -1;
    }

    ///< 唤醒信号:500us显性+150ms静默,之后恢复调度(规范4.3)
    lin_send_wakeup_signal();
    lin_flush_rx();

    s_state = LIN_STATE_OPERATE;
    s_sched_running = true;
    s_last_rx_ok_tick = xTaskGetTickCount();
    hcn_log_info("lin wakeup!\n");

    return 0;
}

bool lin_is_awake(void) {
    return (s_state == LIN_STATE_OPERATE);
}

#endif ///< HCN_LIN_ENABLE
