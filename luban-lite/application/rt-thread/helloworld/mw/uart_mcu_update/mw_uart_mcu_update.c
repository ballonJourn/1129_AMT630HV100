#include <string.h>
#include <stdio.h>
#include <rtthread.h>
#include <rthw.h>
#include "mw_uart_mcu_update.h"
#include "mw_md5.h"
#include "mw_uart_common.h"
#include "mw_uart_parse_cmd.h"
#include "mw_uart_tx.h"
#include "common/log/app_log.h"
#include "common/utils/usr_utils.h"
#include "dev_config.h"

#if MCU_UPDATE_SIMULATE_ENABLE
#include "mcu_update_simulate.h"
#endif

#if defined(MW_UART_MCU_UPDATE_ENABLE) && defined(MW_MCU_PROTOCOL_UPDATE_ENABLE)

///< OTA(NOR flash)升级路径开关: 本仓库当前为 NAND 板, 未接入 sfud/OTA 分区, 默认关闭
#ifndef MW_MCU_OTA_UPDATE_ENABLE
#define MW_MCU_OTA_UPDATE_ENABLE 0
#endif

#if MW_MCU_OTA_UPDATE_ENABLE
#include "sfud.h"
///< TODO: 接入 OTA 后按本板 NOR 分区表填写
#define MCU_OTA_FILE_OFFSET   (0)    ///< mcu 固件在 NOR flash 中的偏移
#define FLASH_PRIV_TYPE_BYTE  (4096) ///< flash 读取块大小
#define MCU_OTA_FILE_SIZE     (0)    ///< OTA 固件大小上限
#include <dfs_fs.h>                  ///< get/set_hcn_usr_param 等参数持久化接入点
#endif

#define MCU_UPDATE_PACKAGE_LEN (0x40)
#define MCU_UPDATE_FAILED_RETRY (5)
#define MCU_MD5_CRC_LEN (16)
#define MCU_HEAD_INFO_LEN (0x30)

static unsigned char stop_mcu_update(void);
static unsigned char start_mcu_update(void);

static mcu_update_t mcu_update;
static rt_mq_t mcu_update_queue = NULL;
static rt_thread_t mcu_update_task = NULL;
static char mw_mcu_full_ver[MCU_VER_MAX_LEN] = {"MCU-GY-GD_26.12.23V1"};

static bool is_recv_mcu_req = false;

/* ---------- 原工程基础设施的弱符号钩子(接入方可覆盖) ---------- */

/**
 * @brief 升级进度/状态上报(原 send_update_status 平移)
 * @note  接入 UI 弹窗/进度条时覆盖实现; 默认仅打印
 */
__attribute__((weak)) void mw_mcu_update_status_report(int file_len, int offset_size,
                                        mw_mcu_update_err_e err) {
    rt_log_info("Mcu update status: len=%d offset=%d err=%d\n", file_len,
            offset_size, err);
}

/**
 * @brief MCU 升级标志读取(原 meter_info->mcu_update 平移)
 * @return 0:无升级任务 2:OTA 升级恢复中
 */
__attribute__((weak)) int mw_mcu_update_flag_get(void) {
    return 0;
}

/**
 * @brief MCU 升级标志写入(原 meter_info->mcu_update 保存平移)
 */
__attribute__((weak)) void mw_mcu_update_flag_set(int flag) {
    (void)flag;
}

static void mcu_update_reboot(void) {
    rt_log_info("Mcu update failed, cpu will reboot...\n");
    /* 原 wdt_cpu_reboot(); RT-Thread 统一复位接口 */
    rt_hw_cpu_reset();
}

static unsigned char mcu_update_msg(uint8_t *buffer) {
    if (!buffer) {
        return h_false;
    }

    if (!mcu_update_queue ||
        rt_mq_send_wait(mcu_update_queue, &buffer, sizeof(buffer),
                        rt_tick_from_millisecond(100)) != RT_EOK) {
        rt_free(buffer);
        rt_log_error("rt_mq_send mcu update queue error\r\n");
        return h_false;
    }

    return h_true;
}

static unsigned char send_start_iap_2_mcu(void) {
    mw_mcu_msg_t *msg = uart_alloc_msg();
    if (!msg) {
        return h_false;
    }

    msg->buffer[2] = 0x00;
    msg->buffer[3] = 0x01;
    msg->buffer[4] = (MSG_CMD_REQ_MCU_IAP >> 8) & 0xFF;
    msg->buffer[5] = (MSG_CMD_REQ_MCU_IAP & 0xFF);
    msg->buffer[6] = 0x00;
    msg->buffer[7] = 0x00;
    msg->buffer[8] = uart_mcu_calc_crc(msg->buffer);
    msg->buffer[9] = UART_MCU_MSG_TAIL;

#if !MCU_UPDATE_SIMULATE_ENABLE
    if (send_mcu_msg(msg) == 0) {
        return h_true;
    }
#else
    if (send_mcu_simulate_msg(msg) == 0) {
        return h_true;
    }
#endif

    return h_false;
}

static unsigned char send_soc_ready_2_mcu(void) {
    mw_mcu_msg_t *msg = uart_alloc_msg();
    if (!msg || !mcu_update.status.start_mcu_iap) {
        return h_false;
    }

    msg->buffer[2] = 0x00;
    msg->buffer[3] = 0x01;
    msg->buffer[4] = (MSG_CMD_SEND_SOC_READY >> 8) & 0xFF;
    msg->buffer[5] = (MSG_CMD_SEND_SOC_READY & 0xFF);
    msg->buffer[6] = 0x00;
    msg->buffer[7] = 0x00;
    msg->buffer[8] = uart_mcu_calc_crc(msg->buffer);
    msg->buffer[9] = UART_MCU_MSG_TAIL;

#if !MCU_UPDATE_SIMULATE_ENABLE
    if (send_mcu_msg(msg) == 0) {
        return h_true;
    }
#else
    if (send_mcu_simulate_msg(msg) == 0) {
        return h_true;
    }
#endif

    return h_false;
}

static unsigned char send_exit_update_2_mcu(void) {
    int mcu_flag = mw_mcu_update_flag_get();
    if (mcu_flag) {
        mw_mcu_update_flag_set(0);
    }

    mw_mcu_msg_t *msg = uart_alloc_msg();
    if (!msg) {
        return h_false;
    }

    msg->buffer[2] = 0x00;
    msg->buffer[3] = 0x01;
    msg->buffer[4] = ((MSG_CMD_EXIT_MCU_UPDATE >> 8) & 0xFF);
    msg->buffer[5] = (MSG_CMD_EXIT_MCU_UPDATE & 0xFF);
    msg->buffer[6] = 0x00;
    msg->buffer[7] = 0x00;
    msg->buffer[8] = uart_mcu_calc_crc(msg->buffer);
    msg->buffer[9] = UART_MCU_MSG_TAIL;

    mcu_update.status.start_mcu_update = h_false;
    mcu_update.status.start_mcu_iap = false;
    mcu_update.status.mcu_earse_ready = false;
    mcu_update.status.mcu_req_start_mcu_update = false;
    mcu_update.status.enter_mcu_task = false;

#if !MCU_UPDATE_SIMULATE_ENABLE
    if (send_mcu_msg(msg) == 0) {
        return h_true;
    }
#else
    if (send_mcu_simulate_msg(msg) == 0) {
        return h_true;
    }
#endif

    return h_false;
}

static unsigned char send_file_checksum_2_mcu(void) {
    mw_mcu_msg_t *msg = uart_alloc_msg();
    if (!msg || !mcu_update.status.mcu_earse_ready) {
        return h_false;
    }

    msg->buffer[2] = 0x00;
    msg->buffer[3] = 0x01;
    msg->buffer[4] = ((MSG_CMD_SEND_CRC_2_MCU >> 8) & 0xFF);
    msg->buffer[5] = (MSG_CMD_SEND_CRC_2_MCU & 0xFF);
    msg->buffer[6] = 0x00;
    msg->buffer[7] = 0x06;

    msg->buffer[8] = (uint8_t)(mcu_update.file_info.file_len & 0xFF);
    msg->buffer[9] = (uint8_t)((mcu_update.file_info.file_len >> 8) & 0xFF);
    msg->buffer[10] = (uint8_t)((mcu_update.file_info.file_len >> 16) & 0xFF);
    msg->buffer[11] = (uint8_t)((mcu_update.file_info.file_len >> 24) & 0xFF);

    msg->buffer[12] = (uint8_t)(mcu_update.file_info.file_crc & 0xFF);
    msg->buffer[13] = (uint8_t)((mcu_update.file_info.file_crc >> 8) & 0xFF);

    msg->buffer[14] = uart_mcu_calc_crc(msg->buffer);
    msg->buffer[15] = UART_MCU_MSG_TAIL;

#if !MCU_UPDATE_SIMULATE_ENABLE
    if (send_mcu_msg(msg) == 0) {
        return h_true;
    }
#else
    if (send_mcu_simulate_msg(msg) == 0) {
        return h_true;
    }
#endif
    return h_false;
}

static unsigned char send_update_data_2_mcu(void) {
    if (mcu_update.file_info.file_len > 0 &&
        mcu_update.file_info.remain_size == 0) {
        if (!send_file_checksum_2_mcu()) {
            rt_log_error("Send file checksum failed!\r\n");
            return false;
        }
        return h_true;
    }

    mw_mcu_msg_t *msg = uart_alloc_msg();
    if (!msg || !mcu_update.status.mcu_earse_ready) {
        return h_false;
    }

    uint32_t send_addr = (uint32_t)mcu_update.file_info.offset_size;
    uint16_t pack_len = 0;

    msg->buffer[2] = 0x00;
    msg->buffer[3] = 0x01;
    msg->buffer[4] = ((MSG_CMD_SEND_DATA_2_MCU >> 8) & 0xFF);
    msg->buffer[5] = (MSG_CMD_SEND_DATA_2_MCU & 0xFF);

    ///< 先将数据长度清零
    msg->buffer[6] = 0x00;
    msg->buffer[7] = 0x00;

    memset(msg->buffer + 8, 0x00, MCU_UPDATE_PACKAGE_LEN);
    msg->buffer[8] = (uint8_t)(send_addr & 0xFF);
    msg->buffer[9] = (uint8_t)((send_addr >> 8) & 0xFF);
    msg->buffer[10] = (uint8_t)((send_addr >> 16) & 0xFF);
    msg->buffer[11] = (uint8_t)((send_addr >> 24) & 0xFF);
    msg->buffer[12] = MCU_UPDATE_PACKAGE_LEN; ///< 数据格式是64字节

    int send_len, offset_tmp;
    send_len = (mcu_update.file_info.remain_size < MCU_UPDATE_PACKAGE_LEN)
                   ? mcu_update.file_info.remain_size
                   : MCU_UPDATE_PACKAGE_LEN;
    offset_tmp = mcu_update.file_info.offset_size;
    memcpy(msg->buffer + 13, &mcu_update.file_info.update_buff[offset_tmp],
           send_len);

    ///< 计算实际数据长度 数据内容 + 1数据长度格式 + 4字节地址
    pack_len = send_len + 4 + 1;
    msg->buffer[6] = (uint8_t)((pack_len >> 8) & 0xFF);
    msg->buffer[7] = (uint8_t)(pack_len & 0xFF);

    msg->buffer[13 + send_len] = uart_mcu_calc_crc(msg->buffer);
    msg->buffer[14 + send_len] = UART_MCU_MSG_TAIL;
    memcpy(mcu_update.file_info.save_data_buff, msg->buffer,
            send_len + MCU_UPDATE_MSG_MIN_LEN);
#if !MCU_UPDATE_SIMULATE_ENABLE
    if (send_mcu_msg(msg) == 0) {
        mcu_update.file_info.last_write_len = send_len;
        return h_true;
    }
#else
    if (send_mcu_simulate_msg(msg) == 0) {
        mcu_update.file_info.last_write_len = send_len;
        return h_true;
    }
#endif
    mcu_update.file_info.last_write_len = 0;

    return h_false;
}

static unsigned char send_restart_iap_2_mcu(void) {
    mw_mcu_msg_t *msg = uart_alloc_msg();
    if (!msg) {
        return h_false;
    }

    msg->buffer[2] = 0x00;
    msg->buffer[3] = 0x01;
    msg->buffer[4] = (MSG_CMD_RESTART_MCU_IAP >> 8) & 0xFF;
    msg->buffer[5] = (MSG_CMD_RESTART_MCU_IAP & 0xFF);
    msg->buffer[6] = 0x00;
    msg->buffer[7] = 0x00;
    msg->buffer[8] = uart_mcu_calc_crc(msg->buffer);
    msg->buffer[9] = UART_MCU_MSG_TAIL;

    if (send_mcu_msg(msg) == 0) {
        return h_true;
    }

    return h_false;
}

static unsigned char mcu_ack_ready_msg(void) {
    uint8_t *type = (uint8_t *)rt_malloc(sizeof(uint8_t));
    if (!type) {
        return h_false;
    }
    *type = SOC_READY;
    return mcu_update_msg(type);
}

static unsigned char start_send_mcu_data(void) {
    uint8_t *type = (uint8_t *)rt_malloc(sizeof(uint8_t));
    if (!type) {
        return h_false;
    }

    *type = SEND_FILE;
    return mcu_update_msg(type);
}

static unsigned char mcu_update_msg_resend(void) {
    uint8_t *type = (uint8_t *)rt_malloc(sizeof(uint8_t));
    if (!type) {
        return h_false;
    }
    *type = RESEND_FILE;
    return mcu_update_msg(type);
}

static unsigned char send_mcu_exit_update(void) {
    uint8_t *type = (uint8_t *)rt_malloc(sizeof(uint8_t));
    if (!type) {
        return h_false;
    }
    *type = EXIT_UPDATE;
    return mcu_update_msg(type);
}

static unsigned char mcu_update_msg_data_fail(void) {
    if (mcu_update.file_info.update_repeat >= MCU_UPDATE_FAILED_RETRY) {
        ///< mcu update failed more than 5 times, cpu reboot
        if (mw_mcu_update_flag_get()) {
            mw_mcu_update_flag_set(0);
        }

        rt_log_info("Mcu update failed more than five times!!!\n");
        mcu_update_reboot();
    } else {
        mcu_update.status.mcu_earse_ready = false;
        mcu_update.status.start_mcu_iap = false;
        mcu_update.file_info.last_write_len = 0;
        mcu_update.status.mcu_req_start_mcu_update = false;
        mcu_update.status.enter_mcu_task = false;

        stop_mcu_update();
        start_mcu_update();
    }

    return h_true;
}

void parse_mcu_update_msg(uint8_t ack_code) {
    switch (ack_code) {
        case ACK_UPDATE_DATA_SUCCESS:
            start_send_mcu_data();
            break;

        case ACK_UPDATE_DATA_FAILED:
            ///< 升级失败后，不进行重发数据包，而是重新开始
            mw_mcu_update_status_report(mcu_update.file_info.file_len,
                            mcu_update.file_info.offset_size,
                            MW_UPDATE_ERROR_FLASH);
            rt_thread_mdelay(200);
            mcu_update_msg_data_fail();
            break;

        case ACK_MCU_IAP_IS_READY:
             is_recv_mcu_req = true;
            if (mcu_update.status.start_mcu_update
                && !mcu_update.status.mcu_req_start_mcu_update) {
                 mcu_ack_ready_msg();
            } else if (mcu_update.status.start_mcu_update
                && mcu_update.status.mcu_req_start_mcu_update) {
                if (mcu_update.status.enter_mcu_task) {
                    ///< 升级失败后，mcu发送ready准备，断电重新上电发送请求升级mcu文件
                    rt_thread_mdelay(100);
                    mcu_ack_ready_msg();
                    rt_log_info("Mcu req update, start...\r\n");
                }
            }
            break;

        case ACK_MCU_IAP_CRC_OK:
            send_mcu_exit_update();
            break;

        case ACK_MCU_IAP_CRC_FAILED:
            mw_mcu_update_status_report(mcu_update.file_info.file_len,
                            mcu_update.file_info.offset_size,
                            MW_UPDATE_ERROR_CRC);
            rt_thread_mdelay(200);
            mcu_update_msg_data_fail();
            break;

        default:
            break;
    }
}

static void state_idle_process(uint8_t *buffer) {
    if (!buffer) {
        rt_log_error("state_idle_process pointer is null!\n");
        return;
    }

    uint8_t msg_type = *buffer;
    switch (msg_type) {
        case SOC_READY: {
                if (!mcu_update.status.start_mcu_iap) {
                    mcu_update.status.start_mcu_iap = true;
                    if (!send_soc_ready_2_mcu()) {
                        rt_log_error("Send soc ready to mcu failed!\r\n");
                        mw_mcu_update_status_report(
                            mcu_update.file_info.file_len,
                            mcu_update.file_info.offset_size,
                            MW_UPDATE_ERROR_FLASH);
                    }
                }
            }
            break;

        case SEND_FILE: {
                if (mcu_update.status.start_mcu_iap
                    && !mcu_update.status.mcu_earse_ready) {
                      mcu_update.status.mcu_earse_ready = true;
                      ///< 接收到MCU擦除成功,发送的第一包
                    send_update_data_2_mcu();
                } else if (mcu_update.status.start_mcu_iap &&
                    mcu_update.status.mcu_earse_ready) {
                    ///< 继续发送数据
                    if (mcu_update.file_info.last_write_len > 0
                        && mcu_update.file_info.last_write_len
                        <= MCU_UPDATE_PACKAGE_LEN) {
                        mcu_update.file_info.offset_size +=
                        mcu_update.file_info.last_write_len;
                        mcu_update.file_info.remain_size -=
                        mcu_update.file_info.last_write_len;
                        mw_mcu_update_status_report(
                            mcu_update.file_info.file_len,
                            mcu_update.file_info.offset_size,
                            MW_UPDATE_ERROR_NONE);
                        send_update_data_2_mcu();
                    }
                }
            }
            break;

        case RESEND_FILE:
            mcu_update_msg_resend();
            break;

        case EXIT_UPDATE:
            send_exit_update_2_mcu();
            break;

        default:
            break;
    }
}

static void mcu_update_thread(void *param) {
    mcu_update.file_info.update_repeat++;
    mcu_update.file_info.remain_size = mcu_update.file_info.file_len;
    mcu_update.file_info.offset_size = 0;

    rt_log_info("Mcu update enter thread!\r\n");
    mcu_update.status.start_mcu_update = true;

    if (!mcu_update.status.mcu_req_start_mcu_update) {
        if (mcu_update.file_info.update_repeat == 1) {
            send_start_iap_2_mcu();
        } else if (mcu_update.file_info.update_repeat > 1) {
            ///< 重试从resart iap开始
            rt_log_info("Repeat mcu update start.....\r\n");
            send_restart_iap_2_mcu();
        }
    } else {
        if (mcu_update.file_info.update_repeat > 1) {
            ///< 重试从resart iap开始
            rt_log_info("Mcu req, Repeat mcu update start.....\r\n");
            send_restart_iap_2_mcu();
        }
    }

    if (mcu_update.status.mcu_req_start_mcu_update) {
        if (!mcu_update.status.enter_mcu_task) {
            mcu_update.status.enter_mcu_task = true;
        }
    }

    uint8_t *buffer;
    for (;;) {
        if (rt_mq_recv(mcu_update_queue, &buffer, sizeof(buffer),
                       RT_WAITING_FOREVER) != RT_EOK) {
            rt_log_error("mcu_update_thread rt_mq_recv error.\n");
            continue;
        }

        state_idle_process(buffer);
        rt_free(buffer);
        rt_thread_mdelay(1);
    }
}

static unsigned char start_mcu_update(void) {
    mcu_update_queue = rt_mq_create("mcu_update", sizeof(uint8_t *),
                                    MCU_UPDATE_QUEUE_LEN, RT_IPC_FLAG_PRIO);
    if (!mcu_update_queue) {
        rt_log_error("Create mcu_update_queue error!\n");
        return h_false;
    }

#if MCU_UPDATE_SIMULATE_ENABLE
    mcu_simulate_init();
#endif

    rt_thread_t tid = rt_thread_create("mcu_update", mcu_update_thread, RT_NULL,
                                       8192, 18, 10);
    if (tid == RT_NULL) {
        rt_mq_delete(mcu_update_queue);
        mcu_update_queue = NULL;
        rt_log_error("Create mcu_update_thread task fail!\n");
        return h_false;
    }
    mcu_update_task = tid;
    rt_thread_startup(tid);

    return h_true;
}

static unsigned char stop_mcu_update(void) {
    if (mcu_update_queue) {
        rt_mq_delete(mcu_update_queue);
        mcu_update_queue = NULL;
    }

    if (mcu_update_task) {
        rt_thread_delete(mcu_update_task);
        mcu_update_task = NULL;
    }

    return h_true;
}

static unsigned char mcu_update_md5_crc(void) {
    int file_len_tmp = mcu_update.file_info.file_len;
    if (file_len_tmp <= MCU_MD5_CRC_LEN) {
        return h_false;
    }

    uint8_t out_digest[MCU_MD5_CRC_LEN] = {0};
    rt_log_info("Mcu update file len:%d\r\n", file_len_tmp);
    mw_md5(mcu_update.file_info.update_buff,
           (size_t)(file_len_tmp - MCU_MD5_CRC_LEN), out_digest);
    hex_config_data_print(
        __FUNCTION__, ",src:(0x) ",
        &mcu_update.file_info.update_buff[file_len_tmp - MCU_MD5_CRC_LEN],
        MCU_MD5_CRC_LEN);
    hex_config_data_print(__FUNCTION__, ",md5:(0x) ", out_digest,
                             MCU_MD5_CRC_LEN);

    for (uint8_t index = 0; index < MCU_MD5_CRC_LEN; index++) {
        if (mcu_update.file_info.update_buff[file_len_tmp - MCU_MD5_CRC_LEN +
                                             index] != out_digest[index]) {
            rt_log_error("Mcu update file md5 crc error\r\n");
            return h_false;
        }
    }

    rt_log_info("Mcu update file md5 success\r\n");

    return h_true;
}

static unsigned char is_mcu_ver_same(char *mcu_ver) {
    ///< 未获取到 MCU 版本(空串)时不能判定相同, 否则会误跳过升级
    if (!mcu_ver || mcu_ver[0] == '\0') {
        return h_false;
    }

    int remain_size = mcu_update.file_info.file_len - strlen(mcu_ver);
    if (remain_size > 0) {
        for (int i = 0; i < mcu_update.file_info.file_len; i++) {
            if (mcu_update.file_info.update_buff[i] == 'M' &&
                mcu_update.file_info.update_buff[i + 1] == 'C' &&
                mcu_update.file_info.update_buff[i + 2] == 'U' &&
                mcu_update.file_info.update_buff[i + 3] == '-') {
                char mcu_ver_str[MCU_VER_MAX_LEN] = {0};
                memcpy(mcu_ver_str,
                       (void *)&mcu_update.file_info.update_buff[i],
                       strlen(mcu_ver));
                rt_log_info("Mcu file update ver:%s\r\n", mcu_ver_str);
                if (strcmp(mcu_ver_str, mcu_ver) == 0) {
                    rt_log_info("Mcu is same=> mcu_ver_str:%s , mcu_ver:%s\r\n", mcu_ver_str, mcu_ver);
                    return h_true;
                }
                break;
            }
        }
    } else {
        return h_true;
    }

    return h_false;
}

static bool is_force_mcu_update() {
    FILE *fp = fopen("/udisk/test_hv100_mcu.img", "rb");
    if (fp){
        fclose(fp);
        return true;
    } else {
        return false;
    }
}

#if MW_MCU_OTA_UPDATE_ENABLE
///< TODO: OTA(NOR flash)读固件路径需要接入本板 sfud/分区表后启用,
///< 参考原实现: read_mcu_file_header(MCU_FLASH_DATA 分支) +
///< mcu_update_init/mcu_req_update_init 的 OTA_UPDATE_MCU 分支
#endif

static bool read_mcu_file_header(mcu_update_t *update, FILE *file,
                    uint8_t read_mode, void *sflash) {
    if (!update || (!file && read_mode == MCU_FILE_DATA)
        || !update->file_info.update_buff
        || (read_mode == MCU_FLASH_DATA && !sflash)) {
        rt_log_info("Read mcu update file param is null!\r\n");
        return false;
    }

    if (read_mode == MCU_FILE_DATA) {
        int ret = fread(update->file_info.update_buff, 1, MCU_HEAD_INFO_LEN, file);
        if (ret <= 0) {
            rt_log_error("Read mcu update first byte error!\r\n");
            fclose(file);
            return false;
        }
    }
#if MW_MCU_OTA_UPDATE_ENABLE
    else if (read_mode == MCU_FLASH_DATA) {
        uint32_t size = FLASH_PRIV_TYPE_BYTE;
        if (sfud_read(sflash, MCU_OTA_FILE_OFFSET, size,
            (void *)update->file_info.update_buff) != SFUD_SUCCESS) {
            rt_log_error("Read mcu update first byte from flash error!\r\n");
            return false;
        }
    }
#endif

    update->file_info.file_crc = ((update->file_info.update_buff[0] << 8) +
                                    update->file_info.update_buff[1]);
    ///< offset默认为0x30
    printf("compare mcu update header..\r\n");
    ///< 判断字符串是否是mcu_update.bin
    if (strncmp((const char *)&update->file_info.update_buff[2], "mcu_update.bin",
            strlen("mcu_update.bin")) != 0) {
        rt_log_info("Mcu update file is invalid!\r\n");

        if (read_mode == MCU_FILE_DATA) {
            fclose(file);
        }
        mw_mcu_update_status_report(
                update->file_info.file_len,
                update->file_info.offset_size, MW_UPDATE_ERROR_FILE_TYPE);
        return false;
    }

#if MCU_UPDATE_SIMULATE_ENABLE
        mw_mcu_update_status_report(
                update->file_info.file_len,
                update->file_info.offset_size, MW_UPDATE_ERROR_NONE);
#endif

    return true;
}

static int mcu_file_length(FILE *file) {
    if (fseek(file, 0, SEEK_END) != 0) {
        return 0;
    }
    int len = (int)ftell(file);
    fseek(file, 0, SEEK_SET);
    return len;
}

void mcu_req_update_init(uint8_t method, FILE *mcu_file) {
    if ((method == 1) && !mcu_file) {
        rt_log_error("Mcu update file not open!\n");
        return;
    }

    if (mcu_update.file_info.update_type == 0) {
        mcu_update.file_info.update_type = method;
        if (mcu_update.file_info.update_type == USB_UPDATE_MCU) {
            mcu_update.file_info.file_len = mcu_file_length(mcu_file);
            mcu_update.file_info.update_buff =
                (uint8_t *)rt_malloc(mcu_update.file_info.file_len);
            if (mcu_update.file_info.update_buff) {
                int read_total_len = 0;
                uint8_t head_info_offset = MCU_HEAD_INFO_LEN;

                if (!read_mcu_file_header(&mcu_update, mcu_file,
                                        MCU_FILE_DATA, NULL)) {
                    if (mcu_update.file_info.update_buff) {
                        rt_free(mcu_update.file_info.update_buff);
                        mcu_update.file_info.update_buff = NULL;
                    }
                    rt_log_info("Mcu update file is invalid!\r\n");
                    return;
                }

                read_total_len += head_info_offset;

                while (1) {
                    rt_thread_mdelay(1);
                    int len = fread((void *)&mcu_update.file_info
                                           .update_buff[read_total_len],
                                       1, 1024, mcu_file);
                    if (len > 0) {
                        read_total_len += len;
                    } else {
                        fclose(mcu_file);
                        if (read_total_len ==  mcu_update.file_info.file_len) {
                             rt_log_info("Read mcu update file finish\r\n");
                            goto md5_crc;
                        } else {
                            rt_log_error("Read mcu update file length failed!\r\n");
                            return;
                        }
                    }
                }
            }
        }
#if MW_MCU_OTA_UPDATE_ENABLE
        else if (mcu_update.file_info.update_type == OTA_UPDATE_MCU) {
            ///< TODO: OTA 恢复升级路径, 待接入本板参数持久化 + sfud 后实现
            ///< (参考原实现 OTA_UPDATE_MCU 分支: get_hcn_usr_param
            ///<  HCN_PARAM_MCU_UPDATE_LEN 取固件长度, sfud_read 读 flash)
            rt_log_error("OTA mcu update not support on this board yet!\r\n");
        }
#endif
    md5_crc:
        if (mcu_update_md5_crc() &&
            ((mcu_update.file_info.update_type == USB_UPDATE_MCU) ||
            (mcu_update.file_info.update_type == OTA_UPDATE_MCU))) {
            ///< start mcu update
            if (!mcu_update.file_info.save_data_buff) {
                mcu_update.file_info.save_data_buff =
                    (uint8_t *)rt_malloc(MCU_UPDATE_MSG_MAX_LEN);
                if (mcu_update.file_info.save_data_buff) {
                    if (!mcu_update.status.start_mcu_update) {
                        ///< 移动buffer位置,去除头部信息0x30
                        size_t new_size = mcu_update.file_info.file_len -
                                            MCU_HEAD_INFO_LEN;
                        memmove(mcu_update.file_info.update_buff,
                            mcu_update.file_info.update_buff + MCU_HEAD_INFO_LEN,
                            new_size);
                        mcu_update.file_info.file_len -= MCU_HEAD_INFO_LEN;

                        ///< 再省略尾部16字节MD5校验
                        mcu_update.file_info.file_len -= 16;
                        mcu_update.status.mcu_req_start_mcu_update = true;
                        start_mcu_update();
                        rt_log_info("Mcu req update real start mcu update!\r\n");
                    } else {
                        rt_log_info("Please reboot mcu...\r\n");
                    }
                }
            }
        } else {
            if (mcu_update.file_info.update_buff) {
                rt_free(mcu_update.file_info.update_buff);
                mcu_update.file_info.update_buff = NULL;
            }

            if (mcu_update.file_info.save_data_buff) {
                rt_free(mcu_update.file_info.save_data_buff);
                mcu_update.file_info.save_data_buff = NULL;
            }

            mcu_update.file_info.file_len = 0;
            mcu_update.file_info.update_type = 0;
        }
    }
}

void mcu_update_init(uint8_t method, FILE *mcu_file) {
    if ((method == 1) && !mcu_file) {
        rt_log_error("Mcu update file not open!\n");
        return;
    }

    if (get_mcu_version() && get_mcu_version()[0] != '\0') {
        snprintf(mw_mcu_full_ver, MCU_VER_MAX_LEN, "%s", get_mcu_version());
    }

    if (mcu_update.file_info.update_type == 0) {
        mcu_update.file_info.update_type = method;
        if (mcu_update.file_info.update_type == USB_UPDATE_MCU) {
            mcu_update.file_info.file_len = mcu_file_length(mcu_file);
            if (mcu_update.file_info.file_len <= 0) {
                rt_log_error("Mcu update file len invalid:%d!\r\n",
                             mcu_update.file_info.file_len);
                fclose(mcu_file);
                mcu_update.file_info.file_len = 0;
                mcu_update.file_info.update_type = 0;
                return;
            }
            mcu_update.file_info.update_buff =
                (uint8_t *)rt_malloc(mcu_update.file_info.file_len);
            if (!mcu_update.file_info.update_buff) {
                rt_log_error("Mcu update file malloc failed!\r\n");
                fclose(mcu_file);
                mcu_update.file_info.file_len = 0;
                mcu_update.file_info.update_type = 0;
                return;
            }
            {
                int read_total_len = 0;
                uint8_t head_info_offset = MCU_HEAD_INFO_LEN;
                if (!read_mcu_file_header(&mcu_update, mcu_file,
                                        MCU_FILE_DATA, NULL)) {
                    rt_log_error("Read header error!\r\n");
                    if (mcu_update.file_info.update_buff) {
                        rt_free(mcu_update.file_info.update_buff);
                        mcu_update.file_info.update_buff = NULL;
                    }
                    mcu_update.file_info.file_len = 0;
                    mcu_update.file_info.update_type = 0;
                    return;
                }
                read_total_len += head_info_offset;

                while (1) {
                    rt_thread_mdelay(1);
                    int len = fread((void *)&mcu_update.file_info
                                           .update_buff[read_total_len],
                                       1, 1024, mcu_file);
                    if (len > 0) {
                        read_total_len += len;
                    } else {
                        fclose(mcu_file);
                        if (read_total_len ==  mcu_update.file_info.file_len) {
                             rt_log_info("Read mcu update file finish\r\n");
                            goto md5_crc;
                        } else {
                            rt_log_error("Read mcu update file length failed!\r\n");
                            if (mcu_update.file_info.update_buff) {
                                rt_free(mcu_update.file_info.update_buff);
                                mcu_update.file_info.update_buff = NULL;
                            }
                            mcu_update.file_info.file_len = 0;
                            mcu_update.file_info.update_type = 0;
                            return;
                        }
                    }
                }
            }
        }
#if MW_MCU_OTA_UPDATE_ENABLE
        else if (mcu_update.file_info.update_type == OTA_UPDATE_MCU) {
            ///< TODO: OTA 升级路径, 待接入本板参数持久化 + sfud 后实现
            rt_log_error("OTA mcu update not support on this board yet!\r\n");
        }
#endif
    md5_crc:
        if ((mcu_update_md5_crc() && ((!is_mcu_ver_same(mw_mcu_full_ver) ||
            is_force_mcu_update()) &&
            (mcu_update.file_info.update_type == USB_UPDATE_MCU))) ||
             (mcu_update.file_info.update_type == OTA_UPDATE_MCU)) {
            ///< start mcu update
            if (!mcu_update.file_info.save_data_buff) {
                mcu_update.file_info.save_data_buff =
                    (uint8_t *)rt_malloc(MCU_UPDATE_MSG_MAX_LEN);
                if (mcu_update.file_info.save_data_buff) {
                    if (!mcu_update.status.start_mcu_update) {
                        ///< 移动buffer位置,去除头部信息0x30
                        size_t new_size = mcu_update.file_info.file_len -
                                            MCU_HEAD_INFO_LEN;
                        memmove(mcu_update.file_info.update_buff,
                            mcu_update.file_info.update_buff + MCU_HEAD_INFO_LEN,
                            new_size);
                        mcu_update.file_info.file_len -= MCU_HEAD_INFO_LEN;

                        ///< 再省略尾部16字节MD5校验
                        mcu_update.file_info.file_len -= 16;
#if MW_MCU_UPDATE_TEST_ONLY
                        rt_log_info("just test usb detect function, mcu_update.file_info.file_len:%d\r\n",
                                    mcu_update.file_info.file_len);
                        /* 测试模式不启动升级: 释放缓冲并复位状态, 支持拔插 U 盘重复检测 */
                        if (mcu_update.file_info.update_buff) {
                            rt_free(mcu_update.file_info.update_buff);
                            mcu_update.file_info.update_buff = NULL;
                        }
                        if (mcu_update.file_info.save_data_buff) {
                            rt_free(mcu_update.file_info.save_data_buff);
                            mcu_update.file_info.save_data_buff = NULL;
                        }
                        mcu_update.file_info.file_len = 0;
                        mcu_update.file_info.update_type = 0;
                        return;
#else
                        start_mcu_update();
                        rt_log_info("Mcu real start mcu update!\r\n");
#endif
                    } else {
                        rt_log_info("Please reboot mcu...\r\n");
                    }
                }
            }
        } else {
            if (mcu_update.file_info.update_buff) {
                rt_free(mcu_update.file_info.update_buff);
                mcu_update.file_info.update_buff = NULL;
            }

            if (mcu_update.file_info.save_data_buff) {
                rt_free(mcu_update.file_info.save_data_buff);
                mcu_update.file_info.save_data_buff = NULL;
            }

            mcu_update.file_info.file_len = 0;
            mcu_update.file_info.update_type = 0;
        }
    }
}

uint8_t get_mcu_update_type(void) {
    return mcu_update.file_info.update_type;
}

static bool ota_mcu_first = true;
void ota_mcu_process(void) {
    if (get_check_self_state() == CHECK_SELF_STATE_SUCCESS) {
        int mcu_flag = mw_mcu_update_flag_get();
        if (mcu_flag == 2 && ota_mcu_first && !is_recv_mcu_req) {
            ota_mcu_first = false;
            rt_log_info("Flash update, no mcu req, init...\r\n");
            /* OTA 固件来源为 flash, 本仓库未接入 sfud/OTA 分区前不启动 */
#if MW_MCU_OTA_UPDATE_ENABLE
            mcu_update_init(OTA_UPDATE_MCU, NULL);
#endif
        } else if (mcu_flag == 2 && ota_mcu_first && is_recv_mcu_req) {
            ota_mcu_first = false;
            rt_log_info("Flash update, recv mcu req....\r\n");
#if MW_MCU_OTA_UPDATE_ENABLE
            mcu_req_update_init(2, NULL);
#endif
        }
    }
}

#endif
