#include <stdbool.h>
#include <string.h>
#include <rtthread.h>
#include "mw_uart_parse_cmd.h"
#include "mw_uart_common.h"
#include "mw_uart_send_cmd.h"
#include "mw_uart_radio.h"
#include "vehicle_param.h"
#include "set_param.h"
#include "mile_param.h"
#include "common/log/app_log.h"
#include "common/utils/usr_utils.h"
#if MW_UART_IO_KEY_ENABLE
#include "uart_io_key.h"
#endif

#ifdef MW_UART_COMM_ENABLE

///< ACC 状态变化后联动关机流程开关(本仓库暂未移植关机管理模块, 默认关闭)
#ifndef MW_UART_SHUTDOWN_ANIM_ENABLE
#define MW_UART_SHUTDOWN_ANIM_ENABLE 0
#endif

///< 握手后向 MCU 同步 AC 模式开关(依赖 CAN 模块 AC 接口, 本仓库暂未提供, 默认关闭)
#ifndef MW_UART_AC_SYNC_ENABLE
#define MW_UART_AC_SYNC_ENABLE 0
#endif

///< 里程保养联动开关(本仓库暂未移植保养模块, 默认关闭)
#ifndef MW_MILEAGE_MAINTENCE_ENABLE
#define MW_MILEAGE_MAINTENCE_ENABLE 0
#endif

#if MW_MILEAGE_MAINTENCE_ENABLE
#include "mileage_maintence/mileage_maintence.h"  ///< update_maintence_mileage
#endif

#define START_SRC_TIMEOUT_PERIOD 1500   ///< 启动源超时(毫秒)
#define HANDSHAKE_TIMEOUT_PERIOD 100    ///< 握手超时(毫秒)

static rt_mq_t recv_msg_queue = NULL;
static rt_timer_t start_src_timer = NULL;
static rt_timer_t handshake_timer = NULL;

///< RX方向丢帧计数(池耗尽/队列满丢弃),用于观测吞吐瓶颈
static volatile uint32_t g_rx_drop_cnt = 0;

static bool is_hande_shake = false;

static char mcu_ver_full[30] = {0};
static uint8_t g_mcu_status = 0;
static int8_t g_handshake_max_num = 5;
static bool is_acc_off = false;
static bool is_acc_on = false;

static void start_source_timeout(void *parameter) {
    rt_log_info("Mcu rx start source timeout \n");
    check_start_source(0x01);
}

static void handshake_timeout(void *parameter) {
    if (g_handshake_max_num > 0) {
        g_handshake_max_num--;
        send_mcu_heartbeat();
        rt_log_info("Times %d:Try handshake with Mcu!\n", g_handshake_max_num);
        /* 重新装载一次性定时器: 停止后再启动 */
        rt_timer_stop(handshake_timer);
        rt_timer_start(handshake_timer);
    } else {
        rt_log_info("Error, Can not communicate with Mcu!\n");
        rt_timer_stop(handshake_timer);
    }
}

void start_handshake_timer(void) {
    if (handshake_timer) {
        rt_timer_stop(handshake_timer);
        rt_timer_start(handshake_timer);
        rt_log_info("Start handshake timer success!\n");
    }
}

bool get_handshake_state(void) {
    return is_hande_shake;
}

const char *get_mcu_version(void) {
    return mcu_ver_full;
}

bool get_mcu_ign_state(void) {
    return is_acc_on;
}

static void set_mcu_status(uint8_t status) { g_mcu_status = status; }

uint8_t get_mcu_status(void) { return g_mcu_status; }

static void light_info_parse(uint8_t *data) {
    uint8_t data_start = 8;
    uint8_t data_tmp = 0;

    data_tmp = (data[data_start] & 0x01);
    vehicle_set_data(VEH_LIGHT_LOCATION, (int)data_tmp);

    data_tmp = (data[data_start] >> 1 & 0x01);
    vehicle_set_data(VEH_LIGHT_LOW_BEAM, (int)data_tmp);

    data_tmp = (data[data_start] >> 2 & 0x01);
    vehicle_set_data(VEH_SIDE_STAND, (int)data_tmp);

    data_tmp = (data[data_start] >> 3 & 0x01);
    vehicle_set_data(VEH_TILT_SWITCH, (int)data_tmp);

    data_tmp = (data[data_start] >> 4 & 0x01);
    vehicle_set_data(VEH_LIGHT_OIL_PRESSURE, (int)data_tmp);

    data_tmp = (data[data_start] >> 5 & 0x01);
    vehicle_set_data(VEH_LIGHT_ENGINE_FAULT, (int)data_tmp);

    data_tmp = (data[data_start] >> 6 & 0x01);
    vehicle_set_data(VEH_LIGHT_HIGH_BEAM, (int)data_tmp);

    data_tmp = (data[data_start] >> 7 & 0x01);
    vehicle_set_data(VEH_LIGHT_OVERTAKING, (int)data_tmp);

    data_tmp = (data[data_start + 1] & 0x01);
    vehicle_set_data(VEH_LAUNCH_CONTROL_SWITCH, (int)data_tmp);

    data_tmp = (data[data_start + 1] >> 1 & 0x01);
    vehicle_set_data(VEH_LAUNCH_CONTROL_STATUS, (int)data_tmp);

    data_tmp = (data[data_start + 2] >> 3 & 0x01);
    vehicle_set_data(VEH_CRUISE_MAIN_SWITCH, (int)data_tmp);

    data_tmp = (data[data_start + 2] >> 4 & 0x01);
    vehicle_set_data(VEH_CRUISE_STATUS, (int)data_tmp);
    vehicle_set_data(VEH_CRUISE_CONTROL_SPEED, (int)data[data_start + 9]);

    data_tmp = (data[data_start + 3] & 0x01);
    vehicle_set_data(VEH_INDICATOR_TURN_LEFT, (int)data_tmp);

    data_tmp = (data[data_start + 3] >> 1 & 0x01);
    vehicle_set_data(VEH_INDICATOR_TURN_RIGHT, (int)data_tmp);

    int oil_data = ((data[data_start + 6] << 8) + data[data_start + 7]);
    vehicle_set_data(VEH_FUEL_CONSUMPTION_INSTANT, oil_data);
}

static void uart_mcu_parse_msg_process(uint8_t *data) {
    if (!data) {
        return;
    }

    static uint8_t odo_request_times = 0;
    static bool is_first_set_trip = true;

    uint16_t cmd = ((data[4] << 8) + data[5]);
    uint8_t data_start = 8;
    switch (cmd) {
        case UART_MCU_CMD_ACK_SHAKE_HANDS:
        case UART_MCU_CMD_ACC_STATE:
        case UART_MCU_CMD_VER_INFO:
        case UART_MCU_CMD_ODO_INFO:
        case UART_MCU_CMD_TRIP_INFO:
        case UART_MCU_CMD_RPM_AND_SPEED:
        case UART_MCU_CMD_VEHICLE_INFO1:
        case UART_MCU_CMD_VEH_LIGHT_INFO:
        case UART_MCU_CMD_ABS_INFO:
        case UART_MCU_CMD_TORQUE_INFO:
        case UART_MCU_CMD_GEAR_INFO:
        case UART_MCU_CMD_START_SRC: {
#ifdef UART_MCU_DATA_DEBUG
            uint16_t data_len = ((data[6] << 8) + data[7]);
            hex_config_data_print("Soc analysis", ":Recv(0x)", data,
                                     data_len + UART_MCU_MSG_MIN_LEN);
#endif
        } break;

        default:
            break;
    }

    switch (cmd) {
        case UART_MCU_CMD_ACK_SHAKE_HANDS:
            rt_log_info("Recv mcu shake hand.\n");
            if (!is_hande_shake) {
                rt_timer_stop(handshake_timer);
                is_hande_shake = true;
                rt_thread_mdelay(100);
                send_req_mcu_version();
                send_checkself_state(0);
#if !MILEAGE_DEV_IN_SOC
                send_mcu_request_odo();
                send_mcu_request_trip(0);
#endif

#if MW_UART_AC_SYNC_ENABLE
                /* 串口握手后上报一次当前 AC 模式(2026-11-16)——与恢复路径互斥:
                 * 状态未落定(usr_param 恢复未完成)时跳过, 由 ac_state_restore
                 * 完成后补发, 保证 MCU 启动期恰好收到一帧 AC 状态 */
                if (can_tx_ac_state_ready()) {
                    send_mcu_ac_mode(can_tx_get_ac_mode());
                }
#endif
#if MW_UART_RADIO_ENABLE
                send_mcu_radio_get_tuner_info();
                send_mcu_radio_get_preset_info();
                send_mcu_radio_get_range_info();
#endif
            }
            break;

        case UART_MCU_CMD_ACC_STATE: {
            uint8_t state = data[data_start];
            rt_log_info("acc state:%d\r\n", state);
            if (state) {
                is_acc_on = true;
                if (is_acc_off) {
#if MW_UART_SHUTDOWN_ANIM_ENABLE
                    stop_power_off_timer();
#endif
                    rt_log_info("Ignition on by Mcu.\n");
                }
            } else {
                is_acc_off = true;
                is_acc_on = false;
#if MW_UART_SHUTDOWN_ANIM_ENABLE
                start_power_off_timer();
#endif
                rt_log_info("Ignition off by Mcu.\n");
            }

            int data_temp = 0;
            data_temp = (int)(data[data_start + 2]);
            if (data_temp == 1) {
                data_temp = 0;
            } else {
                data_temp = 1;
            }
            vehicle_set_data(VEH_LIGHT_BRAKE, data_temp);

            data_temp = (int)(data[data_start + 3]);
            if (data_temp == 1) {
                data_temp = 0;
            } else {
                data_temp = 1;
            }
            vehicle_set_data(VEH_CAR_ACTIVE, data_temp);
        } break;

        case UART_MCU_CMD_VEHICLE_INFO: {
            uint8_t data_tmp = 0;
            int battery = (data[data_start] << 8) + data[data_start + 1];
            vehicle_set_data(VEH_VOLTAGE_BATTERY, battery);
        } break;

        case UART_MCU_CMD_VER_INFO: {
            uint16_t ver_len = ((data[6] << 8) + data[7]);
            memcpy(mcu_ver_full, data + 8,
                   (ver_len > sizeof(mcu_ver_full)) ? sizeof(mcu_ver_full)
                                                    : ver_len);
            rt_log_info("Mcu version:%s\n", mcu_ver_full);
        } break;

        case UART_MCU_CMD_ODO_INFO: {
#if !MILEAGE_DEV_IN_SOC
            uint32_t odo = ((data[data_start] << 24) + (data[data_start + 1] << 16) +
                       (data[data_start + 2] << 8) + data[data_start + 3]);
            vehicle_set_data(VEH_MILEAGE_TOTAL, (int)odo);
            rt_log_info("ODO data = %dm\r\n", odo);
            if (odo_request_times < 2) {
                odo_request_times++;
            }

            if (odo_request_times <= 1) {
                send_mcu_request_odo();
            }

            if (odo_request_times == 2) {
                rt_log_info("Set ODO param to flash:%dm\r\n", odo);
                set_mile_param(MILE_PARAM_ODO, &odo);
            }
#if MW_MILEAGE_MAINTENCE_ENABLE
            update_maintence_mileage(odo);
#endif
#endif
        } break;

        case UART_MCU_CMD_TRIP_INFO: {
#if !MILEAGE_DEV_IN_SOC
            int data_tmp =
                ((data[data_start] << 24) + (data[data_start + 1] << 16) +
                 (data[data_start + 2] << 8) + data[data_start + 3]);
            if (data_tmp == 0xFFFFFFFF) {
                data_tmp = 0;
            }
            vehicle_set_data(VEH_MILEAGE_SUB_A, data_tmp);
            rt_log_info("trip a = %dm\r\b", data_tmp);

            uint32_t trip_data = (uint32_t)data_tmp;
            if (is_first_set_trip) {
                is_first_set_trip = false;
                set_mile_param(MILE_PARAM_TRIP, &trip_data);
            }

            data_tmp =
                ((data[data_start + 4] << 24) + (data[data_start + 5] << 16) +
                 (data[data_start + 6] << 8) + data[data_start + 7]);
            vehicle_set_data(VEH_MILEAGE_SUB_B, data_tmp);
            rt_log_info("trip b = %dm\r\b", data_tmp);
#endif
        } break;

        case UART_MCU_CMD_RPM_AND_SPEED: {
#if !MILEAGE_DEV_IN_SOC
            float tmp = ((data[data_start] << 8) + data[data_start + 1]) * 0.01;
            int data_tmp = 0;

            tmp = tmp * 1.05;

            data_tmp = (int)tmp;
            vehicle_set_data(VEH_SPEED_CURRENT, data_tmp);

            data_tmp = ((data[data_start + 2] << 8) + data[data_start + 3]);
            vehicle_set_data(VEH_SPEED_ENGINE, data_tmp);
#endif
        } break;

        case UART_MCU_CMD_VEHICLE_INFO1: {
#if  !MILEAGE_DEV_IN_SOC
            uint8_t data_tmp = data[data_start];
            if (data_tmp == 0xF0 || data_tmp == 0xFF) {
                vehicle_set_data(VEH_OIL_LEVEL, 0);
            } else {
                vehicle_set_data(VEH_OIL_LEVEL, (int)data_tmp);
            }

            if (data[data_start + 1] == 0xFF) {
                vehicle_set_data(VEH_TEMP_WATER, 0);
            } else {
                int water = data[data_start + 1] - 48;
                vehicle_set_data(VEH_TEMP_WATER, water * 10);
            }

            int mileage_param =
                ((data[data_start + 4] << 8) + data[data_start + 5]);
            vehicle_set_data(VEH_MILEAGE_ENDURANCE_A, mileage_param);
            mileage_param =
                ((data[data_start + 6] << 8) + data[data_start + 7]);
            vehicle_set_data(VEH_MILEAGE_ENDURANCE_B, mileage_param);
#endif
        } break;

        case UART_MCU_CMD_GEAR_INFO: {
            uint8_t data_tmp = 0;
            data_tmp = data[data_start];
            if (data_tmp == 0) {
                data_tmp = 2;
            } else if (data_tmp == 1) {
                data_tmp = 0;
            } else if (data_tmp == 2) {
                data_tmp = 1;
            }
            vehicle_set_data(VEH_DRIVE_MODE, (int)data_tmp);
            vehicle_set_data(VEH_ABS_MODE, (int)data[data_start + 1]);

            if (data[data_start + 2] == 0xFF) {
                vehicle_set_data(VEH_LIGHT_ABS, 0);
            } else {
                vehicle_set_data(VEH_LIGHT_ABS, (int)data[data_start + 2]);
            }

            uint8_t gear_info = data[data_start + 3];
            if ((gear_info == 0xF0) || (gear_info == 0xFF) || (gear_info == 0x0F)) {
                vehicle_set_data(VEH_GEAR_POSITION, 7);
            } else {
                vehicle_set_data(VEH_GEAR_POSITION, (int)gear_info);
            }

            data_tmp = data[data_start + 4];
            if (data_tmp == 0xFF) {
                vehicle_set_data(VEH_TCS_MODE, 0);
            } else {
                vehicle_set_data(VEH_TCS_MODE, (int)data_tmp);
            }

            if (data_tmp == 0) {
                vehicle_set_data(VEH_TCS_WARNING, 2);
            } else if (data_tmp == 0xFF) {
                vehicle_set_data(VEH_TCS_WARNING, 0);
            } else {
                if (data[data_start + 5] == 0) {
                    vehicle_set_data(VEH_TCS_WARNING, 1);
                } else {
                    vehicle_set_data(VEH_TCS_WARNING, 0);
                }
            }
        } break;

        case UART_MCU_CMD_START_SRC: {
            uint8_t start_src = data[8];
            uint8_t mcu = data[9];

            if (start_src_timer) {
                rt_timer_stop(start_src_timer);
            }

            set_mcu_status(mcu);
            check_start_source(start_src);
        } break;

        case UART_MCU_CMD_VEH_LIGHT_INFO:
            light_info_parse(data);
            break;

        case UART_MCU_CMD_ABS_INFO:
            break;

        case UART_MCU_CMD_TORQUE_INFO:
            break;

        case UART_MCU_CMD_BLW_PLAY_STATE:{
                vehicle_set_data(VEH_BLW_PLAY_STATE, (int)data[data_start]);
            }
            break;

        case UART_MCU_CMD_KEY_STATE: {
#if MW_UART_IO_KEY_ENABLE
            uint16_t key_len = ((data[6] << 8) + data[7]);
            uart_io_key_add_task(&data[data_start], key_len);
#endif
        } break;

        default:
            break;
    }
}

static void uart_mcu_parse_msg_thread(void *param) {
    mw_mcu_msg_t *msg;

    for (;;) {
        if (rt_mq_recv(recv_msg_queue, &msg, sizeof(msg),
                       RT_WAITING_FOREVER) != RT_EOK) {
            rt_log_error("rt_mq_recv parse msg error.\n");
            continue;
        }

        uart_mcu_parse_msg_process(msg->buffer);
        mcu_msg_pool_free(msg);
    }
}

void uart_mcu_parse_add_task(uint8_t *data) {
    if (recv_msg_queue == NULL || data == NULL) {
        return;
    }

    mw_mcu_msg_t *msg = mcu_msg_pool_alloc();
    if (msg == NULL) {
        g_rx_drop_cnt++;
        if ((g_rx_drop_cnt % 100) == 1) {
            rt_log_error("Msg pool empty, dropped %u msgs.\n",
                          (unsigned int)g_rx_drop_cnt);
        }
        return;
    }

    uint16_t data_len = ((data[6] << 8) + data[7]);
    memcpy(msg->buffer, data,
           data_len + UART_MCU_MSG_MIN_LEN > UART_MCU_MSG_MAX_LEN
               ? UART_MCU_MSG_MAX_LEN
               : data_len + UART_MCU_MSG_MIN_LEN);

    ///< 队列满时立即丢弃并计数,不阻塞RX线程(周期数据下周期会重新上报)
    if (rt_mq_send_wait(recv_msg_queue, &msg, sizeof(msg), 0) != RT_EOK) {
        mcu_msg_pool_free(msg);
        g_rx_drop_cnt++;
        if ((g_rx_drop_cnt % 100) == 1) {
            rt_log_error("Recv queue full, dropped %u msgs.\n",
                          (unsigned int)g_rx_drop_cnt);
        }
    }
}

uint32_t uart_mcu_get_rx_drop_cnt(void) { return g_rx_drop_cnt; }

int uart_mcu_parse_task_init(void) {
    if (recv_msg_queue) {
        rt_log_info("Uart mcu recv msg queue already inited.\n");
        return 0;
    }

    recv_msg_queue = rt_mq_create("mcu_parse", sizeof(mw_mcu_msg_t *),
                                  UART_MCU_RX_QUEUE_LEN, RT_IPC_FLAG_PRIO);
    if (recv_msg_queue == NULL) {
        rt_log_error("create recv_msg_queue error.\n");
        return -1;
    }

    start_src_timer =
        rt_timer_create("start_src_to", start_source_timeout, RT_NULL,
                        rt_tick_from_millisecond(START_SRC_TIMEOUT_PERIOD),
                        RT_TIMER_FLAG_ONE_SHOT | RT_TIMER_FLAG_SOFT_TIMER);
    if (start_src_timer == NULL) {
        rt_log_error("Create start src timer failed!\n");
        rt_mq_delete(recv_msg_queue);
        recv_msg_queue = NULL;
        return -1;
    }

    handshake_timer = rt_timer_create("hande_shake", handshake_timeout, RT_NULL,
                        rt_tick_from_millisecond(HANDSHAKE_TIMEOUT_PERIOD),
                        RT_TIMER_FLAG_ONE_SHOT | RT_TIMER_FLAG_SOFT_TIMER);
    if (handshake_timer == NULL) {
        rt_log_error("Create start handshake timer failed!\n");
        rt_mq_delete(recv_msg_queue);
        rt_timer_delete(start_src_timer);

        start_src_timer = NULL;
        recv_msg_queue = NULL;

        return -1;
    }

    rt_timer_start(start_src_timer);

    rt_thread_t tid = rt_thread_create("mcu_parse", uart_mcu_parse_msg_thread,
                                       RT_NULL, UART_MCU_PARSE_TASK_STACK,
                                       UART_MCU_PARSE_TASK_PRIORITY, 10);
    if (tid == RT_NULL) {
        rt_log_error("Create uart mcu parse task fail.\n");
        return -1;
    }
    rt_thread_startup(tid);

#if MW_UART_SHUTDOWN_ANIM_ENABLE
    mw_shutdown_init();
#endif

    return 0;
}

#endif
