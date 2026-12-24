#ifndef __MW_UART_MCU_UPDATE_H__
#define __MW_UART_MCU_UPDATE_H__

#ifdef __cplusplus
extern "C" {
#endif

#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include "dev_config.h"
#include "mw_mcu_update_def.h"
#include "dev_state.h"

#if defined(MW_UART_MCU_UPDATE_ENABLE) && defined(MW_MCU_PROTOCOL_UPDATE_ENABLE)

#define MCU_UPDATE_QUEUE_LEN (10)

typedef enum {
    NO_MCU_UPDATE,
    USB_UPDATE_MCU,
    OTA_UPDATE_MCU
} mcu_update_type_e;
typedef enum {
    SOC_READY,
    SEND_FILE,
    RESEND_FILE,
    EXIT_UPDATE,
} mcu_update_step_e;

typedef enum {
    MCU_FILE_DATA = 1,  ///< U盘或者SD卡是的mcu_update.bin文件
    MCU_FLASH_DATA = 2, ///< OTA升级时，flash中的mcu文件
} mcu_update_data_tyep_e;

typedef struct {
    unsigned char start_mcu_update;
    unsigned char mcu_ver_same;
    unsigned char start_mcu_iap;  ///< MCU进入IAP模式
    unsigned char mcu_earse_ready; ///< MCU擦除完成
    unsigned char mcu_req_start_mcu_update; ///< MCU端请求时，启动任务状态
    unsigned char enter_mcu_task; ///< 真正进入了mcu_task
} mcu_update_status_t;

typedef struct {
    uint8_t *update_buff;
    uint8_t *save_data_buff;
    int file_len;
    int remain_size;
    int offset_size;
    int last_write_len;  ///< 上次文件写入地址，从0x00开始
    uint16_t file_crc;
    uint8_t update_type;
    uint8_t update_repeat;
} mcu_update_file_t;

typedef struct {
    mcu_update_status_t status;
    mcu_update_file_t file_info;
} mcu_update_t;

///< 升级进度上报错误码(原工程 UPDATE_ERROR_* 枚举平移)
typedef enum {
    MW_UPDATE_ERROR_NONE = 0,
    MW_UPDATE_ERROR_FLASH,
    MW_UPDATE_ERROR_CRC,
    MW_UPDATE_ERROR_FILE_TYPE,
} mw_mcu_update_err_e;

void parse_mcu_update_msg(uint8_t ack_code);
void mcu_update_init(uint8_t method, FILE *mcu_file);
void mcu_req_update_init(uint8_t method, FILE *mcu_file);
uint8_t get_mcu_update_type(void);

#endif

#ifdef __cplusplus
}
#endif //__cplusplus

#endif // __MW_UART_MCU_UPDATE_H__
