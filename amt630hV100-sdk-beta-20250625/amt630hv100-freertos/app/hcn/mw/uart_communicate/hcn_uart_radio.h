/**
*
* @file hcn_uart_radio.h
*
* @brief 串口收音协议(SOC与MCU通信协议V1.1 4.7/5.6节)
*
* @ingroup PackageName
*
* @date	2026/09/20
* @author och
*
* @note  具体定义见<<恒晨两轮车仪表soc与mcu通信协议V1.1(1)(1).docx>>
*        MCU上报: 0x1801-0x180A  SOC控制: 0x9401-0x9409
*        RDS子协议(0x1804-0x180A/0x9408-0x9409)受HCN_UART_RADIO_RDS_ENABLE
*        控制,默认关闭
*        V1.1(1)修订: Band仅FM1/AM1有效,预设台号1-18,TS新增Stop键
*/
#ifndef __HCN_UART_RADIO_H__
#define __HCN_UART_RADIO_H__

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>
#include <stdbool.h>
#include "config/hcn_config.h"

#ifdef HCN_UART_COMM_ENABLE
#ifdef HCN_UART_RADIO_ENABLE

/**
 * @brief 预设台号上限(V1.1(1)修订,原1-6)
 */
#define UART_RADIO_PRESET_NUM_MAX (18)

/**
 * @brief 预设频道表容量(协议Preset Num固定18,留余量至30)
 */
#define UART_RADIO_PRESET_FREQ_MAX (30)

/**
 * @brief 0x1801 Tuner状态位定义(Data4)
 */
#define UART_RADIO_ST_AS    (0x01)  ///< AS status: 0-No AS 1-In AS
#define UART_RADIO_ST_PS    (0x02)  ///< PS status: 0-No PS 1-In PS
#define UART_RADIO_ST_SCAN  (0x04)  ///< Scan status: 0-No Scan 1-In Scan
#define UART_RADIO_ST_SEEK  (0x08)  ///< Seek status: 0-No Seek 1-In Seek
#define UART_RADIO_ST_ST    (0x10)  ///< ST/Mono flag: 0-Mono 1-ST
#define UART_RADIO_ST_LOCAL (0x20)  ///< Local/DX flag: 0-DX 1-LOCAL
#define UART_RADIO_ST_MANUL (0x40)  ///< MANUL

/**
 * @brief 0x1801 Current Band(Data2)
 * @note  V1.1(1)修订:仅FM1/AM1有效,FM2/FM3/AM2已裁剪,
 *        枚举值保留仅作协议编号对照,收到其它值按非法帧拒收
 */
typedef enum {
    UART_RADIO_BAND_FM1 = 0,
    UART_RADIO_BAND_FM2 = 1,   ///< 协议已裁剪,不再使用
    UART_RADIO_BAND_FM3 = 2,   ///< 协议已裁剪,不再使用
    UART_RADIO_BAND_AM1 = 3,
    UART_RADIO_BAND_AM2 = 4,   ///< 协议已裁剪,不再使用
} uart_radio_band_t;

/**
 * @brief 0x9402 TS Event键值定义
 * @note  长按Manul Up/Down时MCU执行SEEK UP/DOWN语义
 */
typedef enum {
    UART_RADIO_KEY_SEEK_UP = 0x00,        ///< 向高频点搜台,搜到就停下
    UART_RADIO_KEY_SEEK_DOWN = 0x01,      ///< 向低频点搜台,搜到就停下
    UART_RADIO_KEY_AS = 0x02,             ///< 全频段搜台并存储,结束自动执行PS
    UART_RADIO_KEY_PS = 0x03,             ///< 播放存储的台,每台停留数秒
    UART_RADIO_KEY_SCAN = 0x04,           ///< 全频段浏览,搜到台每台停留数秒
    UART_RADIO_KEY_DX_LOC = 0x05,
    UART_RADIO_KEY_BAND = 0x06,
    UART_RADIO_KEY_MANUL_UP = 0x07,       ///< 频点增加一步(中国FM:8750+10)
    UART_RADIO_KEY_MANUL_DOWN = 0x08,     ///< 频点减少一步
    UART_RADIO_KEY_STOP = 0x09,           ///< 停止SEEK/AS/PS/SCAN(V1.1(1)新增)
    UART_RADIO_KEY_LONG_MANUL_UP = 0x0A,  ///< 长按,MCU执行SEEK UP
    UART_RADIO_KEY_LONG_MANUL_DOWN = 0x0B,///< 长按,MCU执行SEEK DOWN
    UART_RADIO_KEY_RELEASE = 0xFF,
} uart_radio_key_t;

/**
 * @brief 收音信息快照(UI经get_radio_info读取)
 */
typedef struct {
    uint16_t freq;      ///< 当前频率,10kHz单位(0x28BE=10430=FM104.3M)
    uint8_t band;       ///< 波段,uart_radio_band_t(仅FM1/AM1)
    uint8_t preset;     ///< 当前预设台号1-18
    uint8_t status;     ///< Tuner状态,UART_RADIO_ST_xxx位图
    uint8_t preset_num; ///< 预设频道数(0x1802,协议固定18,0=未获取)
    uint16_t preset_freq[UART_RADIO_PRESET_FREQ_MAX]; ///< 预设频率表
    uint16_t fm_min_freq; ///< FM最小频率(0x1803)
    uint16_t fm_max_freq; ///< FM最大频率
    uint16_t am_min_freq; ///< AM最小频率
    uint16_t am_max_freq; ///< AM最大频率
    uint8_t fm_step;    ///< FM手动步进(10kHz单位)
    uint8_t am_step;    ///< AM手动步进(1kHz单位)
    bool info_valid;    ///< 已收到0x1801
    bool range_valid;   ///< 已收到0x1803
} uart_radio_info_t;

#ifdef HCN_UART_RADIO_RDS_ENABLE

/**
 * @brief 0x1804 RDS设置位定义
 */
#define UART_RADIO_RDS_SET_AF  (0x01)
#define UART_RADIO_RDS_SET_TA  (0x02)
#define UART_RADIO_RDS_SET_REG (0x04)
#define UART_RADIO_RDS_SET_EON (0x08)

/**
 * @brief 0x180A RDS信息状态位定义
 */
#define UART_RADIO_RDS_ICON_TP  (0x01)
#define UART_RADIO_RDS_ICON_TA  (0x02)
#define UART_RADIO_RDS_ICON_RDS (0x04)

/**
 * @brief 0x9408 RDS设置项定义
 */
typedef enum {
    UART_RADIO_RDS_ITEM_AF = 0,   ///< value: 0-OFF 1-ON
    UART_RADIO_RDS_ITEM_TA = 1,   ///< value: 0-OFF 1-ON
    UART_RADIO_RDS_ITEM_REG = 2,  ///< value: 0-OFF 1-ON
    UART_RADIO_RDS_ITEM_EON = 3,  ///< value: 0-OFF 1-ON
    UART_RADIO_RDS_ITEM_PTY = 4,  ///< value: 0-31
} uart_radio_rds_item_t;

/**
 * @brief RDS信息快照(受HCN_UART_RADIO_RDS_ENABLE控制)
 */
typedef struct {
    uint8_t setting;   ///< 0x1804: AF/TA/REG/EON开关位图
    uint8_t pty_sel;   ///< 0x1805: PTY Setting Type
    uint8_t pty_type;  ///< 0x1805: PTY Type
    char ps[9];        ///< 0x1806: PS台名,8字节+'\0'
    uint16_t pi;       ///< 0x1807: PI码
    char rt[65];       ///< 0x1808: RT广播文本,64字节+'\0'
    uint8_t hour;      ///< 0x1809: CT时(24小时制)
    uint8_t minute;    ///< 0x1809: CT分
    uint8_t info;      ///< 0x180A: TP/TA/RDS ICON位图
} uart_radio_rds_info_t;

/**
 * @brief 获取RDS信息快照
 * @param  none
 * @return RDS信息指针
 */
const uart_radio_rds_info_t *get_radio_rds_info(void);

/**
 * @brief  发送RDS设置给MCU(0x9408)
 * @param  item 设置项,uart_radio_rds_item_t
 * @param  value 0-OFF 1-ON(PTY项为0-31)
 * @return 0:success -1:failed
 */
int send_mcu_radio_set_rds_setting(uint8_t item, uint8_t value);

/**
 * @brief  请求MCU当前RDS设置(0x9409,应答0x1804)
 * @param  none
 * @return 0:success -1:failed
 */
int send_mcu_radio_get_rds_setting(void);

#endif ///< HCN_UART_RADIO_RDS_ENABLE

/**
 * @brief 获取收音信息快照
 * @param  none
 * @return 收音信息指针
 */
const uart_radio_info_t *get_radio_info(void);

/**
 * @brief  MCU收音上报消息解析入口(0x1801-0x180A)
 * @param  data 完整帧缓冲(含帧头)
 * @return none
 */
void uart_mcu_radio_msg_process(uint8_t *data);

/**
 * @brief  发送设置频率给MCU(0x9401,跳跃式设频如滑动/数字选频)
 * @param  freq 频率,10kHz单位(10430=FM104.3M)
 * @return 0:success -1:failed
 */
int send_mcu_radio_set_freq(uint16_t freq);

/**
 * @brief  发送TS触摸按键事件给MCU(0x9402)
 * @param  key 键值,uart_radio_key_t
 * @return 0:success -1:failed
 */
int send_mcu_radio_ts_event(uint8_t key);

/**
 * @brief  存储当前频点为指定预设电台(0x9403)
 * @param  preset 预设台号1-18
 * @return 0:success -1:failed
 */
int send_mcu_radio_save_preset(uint8_t preset);

/**
 * @brief  取出指定预设电台为当前频点(0x9404)
 * @param  preset 预设台号1-18
 * @return 0:success -1:failed
 */
int send_mcu_radio_load_preset(uint8_t preset);

/**
 * @brief  主动获取Tuner频率信息(0x9405,应答0x1801)
 * @param  none
 * @return 0:success -1:failed
 */
int send_mcu_radio_get_tuner_info(void);

/**
 * @brief  主动获取Tuner预设频率信息(0x9406,应答0x1802)
 * @param  none
 * @return 0:success -1:failed
 */
int send_mcu_radio_get_preset_info(void);

/**
 * @brief  获取频率范围及步进信息(0x9407,应答0x1803)
 * @param  none
 * @return 0:success -1:failed
 */
int send_mcu_radio_get_range_info(void);

#endif ///< HCN_UART_RADIO_ENABLE
#endif ///< HCN_UART_COMM_ENABLE

#ifdef __cplusplus
}
#endif //__cplusplus

#endif // __HCN_UART_RADIO_H__
