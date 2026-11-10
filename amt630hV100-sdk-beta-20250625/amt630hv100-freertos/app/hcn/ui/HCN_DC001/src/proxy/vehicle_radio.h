// src/proxy/vehicle_radio.h — 收音数据适配层
// 设备：转发串口收音协议（mw/uart_communicate/hcn_uart_radio.h，0x1801-0x180A 上报 /
// 0x9401-0x9409 控制）；PC（ON_PC_CACLE=1）：协议头被 HCN_UART_*_ENABLE 门控为空，
// 本地镜像类型并模拟 MCU 最小行为，保证 AWTK Windows 工程可编译可演示。
// 设备侧要求 mw/uart_communicate 在头文件搜索路径（固件工程 SConscript 配置）。
#ifndef VEHICLE_RADIO_H
#define VEHICLE_RADIO_H

#include <stdint.h>
#include <stdbool.h>
#include "vehicle_data.h"   // ON_PC_CACLE 开关所在（与 vehicle_time 同约定）

#if !ON_PC_CACLE
#include "uart_communicate/hcn_uart_radio.h"
#else
/* ---- PC 桩：镜像协议头中 UI 用到的类型/常量（逐项与 hcn_uart_radio.h 一致） ---- */
#define UART_RADIO_PRESET_NUM_MAX (18)
#define UART_RADIO_PRESET_FREQ_MAX (18)
#define UART_RADIO_ST_AS    (0x01)  ///< AS status: 0-No AS 1-In AS
#define UART_RADIO_ST_PS    (0x02)  ///< PS status: 0-No PS 1-In PS
#define UART_RADIO_ST_SCAN  (0x04)  ///< Scan status: 0-No Scan 1-In Scan
#define UART_RADIO_ST_SEEK  (0x08)  ///< Seek status: 0-No Seek 1-In Seek
#define UART_RADIO_ST_ST    (0x10)  ///< ST/Mono flag: 0-Mono 1-ST
typedef enum {
    UART_RADIO_BAND_FM1 = 0,
    UART_RADIO_BAND_AM1 = 3,
} uart_radio_band_t;
typedef enum {
    UART_RADIO_KEY_SEEK_UP = 0x00,   ///< 向高频点搜台,搜到就停下
    UART_RADIO_KEY_SEEK_DOWN = 0x01, ///< 向低频点搜台,搜到就停下
    UART_RADIO_KEY_AS = 0x02,        ///< 全频段搜台并存储
    UART_RADIO_KEY_PS = 0x03,        ///< 播放存储的台
    UART_RADIO_KEY_SCAN = 0x04,      ///< 全频段浏览
    UART_RADIO_KEY_STOP = 0x09,      ///< 停止SEEK/AS/PS/SCAN
} uart_radio_key_t;
typedef struct {
    uint16_t freq;      ///< 当前频率,10kHz单位(10430=FM104.3M)
    uint8_t  band;      ///< 波段,uart_radio_band_t(仅FM1/AM1)
    uint8_t  preset;    ///< 当前预设台号1-18,0=无
    uint8_t  status;    ///< Tuner状态,UART_RADIO_ST_xxx位图
    uint8_t  preset_num;///< 预设频道数(0=未获取)
    uint16_t preset_freq[UART_RADIO_PRESET_FREQ_MAX]; ///< 预设频率表
    uint16_t fm_min_freq; uint16_t fm_max_freq;       ///< FM 频率范围(10kHz)
    uint16_t am_min_freq; uint16_t am_max_freq;       ///< AM 频率范围
    uint8_t  fm_step; uint8_t am_step;                ///< 手动步进
    bool     info_valid;  ///< 已收到0x1801
    bool     range_valid; ///< 已收到0x1803
} uart_radio_info_t;
#endif

// ---- 统一适配接口（设备转发协议层，PC 走本地模拟，实现见 vehicle_radio.c） ----
const uart_radio_info_t* vehicle_radio_get_info(void);      // 收音信息快照(0x1801/0x1802/0x1803)
int vehicle_radio_set_freq(uint16_t freq);                  // 0x9401 设频(10kHz,FM 8750-10800)
int vehicle_radio_ts_event(uint8_t key);                    // 0x9402 TS键(SEEK/SCAN/STOP...)
int vehicle_radio_load_preset(uint8_t preset);              // 0x9404 取预设台(1-18)
int vehicle_radio_save_preset(uint8_t preset);              // 0x9403 存当前频点到预设台(1-18)
int vehicle_radio_request_info(void);                       // 0x9405+0x9406 主动请求快照(未收到上报时)

#endif // VEHICLE_RADIO_H
