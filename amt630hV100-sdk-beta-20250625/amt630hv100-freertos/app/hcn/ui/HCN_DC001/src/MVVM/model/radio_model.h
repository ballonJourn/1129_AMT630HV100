// src/MVVM/model/radio_model.h
#ifndef RADIO_MODEL_H
#define RADIO_MODEL_H

#include "MVVM/core/emitter.h"
#include <stdint.h>

BEGIN_C_DECLS

// 频段；数据领域枚举归属 model 层，VM 层 include 即可拿到。
typedef enum {
    RADIO_BAND_FM = 0,
    RADIO_BAND_AM,
    RADIO_BAND_MAX,
} radio_band_e;

// 模拟量纲：FM 以 0.01MHz(10kHz) 为单位，AM 以 1kHz 为单位。
// 例：FM 9005 = 90.05 MHz；AM 999 = 999 kHz。
#define RADIO_FM_MIN     8750    /* 87.50 MHz */
#define RADIO_FM_MAX     10800   /* 108.00 MHz */
#define RADIO_FM_STEP    5       /* 0.05 MHz */
#define RADIO_AM_MIN     531     /* 531 kHz */
#define RADIO_AM_MAX     1629    /* 1629 kHz */
#define RADIO_AM_STEP    9       /* 9 kHz */

#define RADIO_STATION_MAX 18

#define RADIO_FREQ_EMPTY 8750   /* 预设空槽标志：FM 下限 87.50（判台基准，见 radio_model_has_station）*/

typedef struct {
    uint16_t freq;  // 单位随频段：FM=0.01MHz，AM=1kHz
} radio_station_t;

// 变更字段标识，由 VM 层 diff 后转发给视图。
typedef enum {
    RADIO_FIELD_BAND = 0,
    RADIO_FIELD_FREQ,
    RADIO_FIELD_LIST,      // 电台列表内容/数量变化（含频段切换重灌）
    RADIO_FIELD_SCANNING,  // 自动搜索进行中
    RADIO_FIELD_PLAYING,   // 播放/停止态（播放键切换，与搜台无关）
    RADIO_FIELD_MAX,
} radio_field_e;

typedef struct {
    radio_band_e     band;
    uint16_t         freq;           // 当前频率
    radio_station_t  stations[RADIO_STATION_MAX];  // 预设台表（真机源自 0x1802，经 poll 回流）
    uint8_t          station_count;
    int8_t           station_index;  // 当前电台在列表中的索引，-1 表示无
    bool_t           scanning;       // 真机源自 0x1801 状态位（SCAN/SEEK/AS/PS 任一）
    bool_t           playing;        // 播放/停止态（UI 本地态，真机由 MCU 实际状态回流校正）
} radio_model_t;

ret_t                   radio_model_init(void);
mvvm_emitter_t*         radio_model_get_emitter(void);
const radio_model_t*    radio_model_get_data(void);
ret_t                   radio_model_set(radio_field_e field, const void* value);

// 轮询入口：读串口收音快照（经 proxy/vehicle_radio 适配）diff 后 emit。MCU 不会
// 主动告知 UI 何时变化，由 radio_vm 定时器周期调用。频率/列表/扫描态均以快照回流
// 为准；info_valid=FALSE（未收到 0x1801）时主动请求一次且不覆盖 UI 默认显示。
ret_t                   radio_model_poll(void);

// 领域动作：页面/VM 不直接改内部状态，统一走这些接口（真机动作直发协议帧，
// 模型频率/状态等 0x1801 快照经 poll 回流校正）。
ret_t radio_model_tune(uint16_t freq);            // 手动设频（滚轮/数字选频，0x9401，FM 夹 8750-10800）
ret_t radio_model_scan_toggle(void);              // 浏览搜台：进行中发 STOP(0x09)，否则发 SCAN(0x04)
ret_t radio_model_scan_start(void);               // 浏览搜台：直接发 SCAN（页签/搜索入口共用）
ret_t radio_model_as_start(void);                 // AS(0x02) 全频段搜台并存储，结束自动执行 PS（长按 rs_go）
ret_t radio_model_ps_start(void);                 // PS(0x03) 轮播存储台，每台停留数秒（短按 rs_go）
ret_t radio_model_play_toggle(void);              // 播放/停止（生效后经预留串口接口下发 MCU）
ret_t radio_model_mcu_play_cmd(bool_t play);      // 预留：播放态下发 MCU（串口协议定后实现）
ret_t radio_model_station_select(int8_t index);   // 点选列表中的电台（0x9404 取预设台）
ret_t radio_model_save_preset(uint8_t preset);    // 当前频点存为预设台（0x9403，长按列表项触发）
ret_t radio_model_station_step(int8_t dir);       // 上一台(dir<0)/下一台(dir>0)（0x9402 SEEK_DOWN/UP）
bool_t radio_model_has_station(void);             // 有台判定：预设表非空槽(≠8750)项 ≥2 视为有台
ret_t radio_model_freq_step(int8_t dir);          // 无台手动步进：freq ±0.1（dir>0 加 / <0 减，频段边界夹取，0x9401）

END_C_DECLS
#endif
