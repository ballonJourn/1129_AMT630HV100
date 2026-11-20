// src/MVVM/model/radio_model.c — 收音领域模型：真机数据源自串口收音协议快照
// （mw/uart_communicate/hcn_uart_radio 经 src/proxy/vehicle_radio 适配）。
// MCU 不会主动告知 UI 何时变化，由 radio_vm 定时器驱动 radio_model_poll 轮询
#include "MVVM/model/radio_model.h"
#include "proxy/vehicle_radio.h"
#include "audio_manage/hcn_audio_manage.h"
#include "awtk.h"

extern int audio_priority_multimedia_switch(audio_src_e src, audio_format_t *fmt);

static radio_model_t g_state;
static mvvm_emitter_t g_em;
static bool_t g_is_init = FALSE;
static uint32_t g_list_checksum = 0;  // 预设表 diff：数量+频点和（0=未获取态与空表区分开）
static uint8_t g_last_preset = 0;     // MCU 当前台号 diff（1-18，0=无）

static void model_notify(void) {
    mvvm_emitter_emit(&g_em, &g_state);
}

static bool_t field_changed(radio_field_e f, const void* v) {
    switch (f) {
    case RADIO_FIELD_BAND:     return *(radio_band_e*)v != g_state.band;
    case RADIO_FIELD_FREQ:     return *(uint16_t*)v != g_state.freq;
    case RADIO_FIELD_LIST:     return TRUE;   // 列表为引用语义，由调用方保证（poll 内已 diff）
    case RADIO_FIELD_SCANNING: return *(bool_t*)v != g_state.scanning;
    case RADIO_FIELD_PLAYING:  return *(bool_t*)v != g_state.playing;
    default:                   return FALSE;
    }
}

static void apply_field(radio_field_e f, const void* v) {
    switch (f) {
    case RADIO_FIELD_BAND:     g_state.band = *(radio_band_e*)v; break;
    case RADIO_FIELD_FREQ:     g_state.freq = *(uint16_t*)v; break;
    case RADIO_FIELD_SCANNING: g_state.scanning = *(bool_t*)v; break;
    case RADIO_FIELD_PLAYING:  g_state.playing = *(bool_t*)v; break;
    default:                   break;
    }
}

ret_t radio_model_set(radio_field_e field, const void* value) {
    return_value_if_fail(value != NULL, RET_BAD_PARAMS);
    return_value_if_fail(field < RADIO_FIELD_MAX, RET_BAD_PARAMS);
    if (!field_changed(field, value)) return RET_OK;
    apply_field(field, value);
    model_notify();
    return RET_OK;
}

ret_t radio_model_init(void) {
    if (g_is_init) return RET_OK;

    // 上电默认：0x1801 未到（info_valid=FALSE）前 UI 先显示这份，快照到后 poll 覆盖
    g_state.band = RADIO_BAND_FM;
    g_state.freq = 8750;         
    g_state.station_index = -1;
    g_state.scanning = FALSE;
    g_state.playing = FALSE;

    mvvm_emitter_init(&g_em, "radio.model");
    g_is_init = TRUE;
    return RET_OK;
}

mvvm_emitter_t* radio_model_get_emitter(void) { return &g_em; }

const radio_model_t* radio_model_get_data(void) { return &g_state; }

// 预设表校验和：数量+频点和（数量与内容任一变化都会改变）
static uint32_t preset_checksum(const uart_radio_info_t* info) {
    uint32_t sum = 0;
    uint8_t i = 0;
    uint8_t n = info->preset_num;   // 协议默认固定18
    if (n > UART_RADIO_PRESET_FREQ_MAX) n = UART_RADIO_PRESET_FREQ_MAX;
    for (i = 0; i < n; i++) {
        sum += info->preset_freq[i];
    }
    return sum + info->preset_num;
}

ret_t radio_model_poll(void) {
    const uart_radio_info_t* info = vehicle_radio_get_info();
    radio_band_e band;
    uint16_t freq;
    bool_t scanning;
    bool_t playing;
    uint32_t csum;
    uint8_t i = 0;
    uint8_t n = 0;

    if (info == NULL) return RET_OK;
    if (!info->info_valid) {
        // 尚未收到 0x1801：主动请求一次（0x9405/0x9406，PC 桩恒有效不会走到），
        // 不覆盖 UI 默认显示
        (void)vehicle_radio_request_info();
        return RET_OK;
    }

    // 波段：V1.1 仅 FM1/AM1 有效，其余协议值按 FM 兜底
    band = (info->band == UART_RADIO_BAND_AM1) ? RADIO_BAND_AM : RADIO_BAND_FM;
    // 频率量纲：协议统一 10kHz；模型 FM 直接同量纲（0.01MHz），AM 显示用 kHz 故 ×10
    freq = (band == RADIO_BAND_AM) ? (uint16_t)(info->freq * 10) : info->freq;
    radio_model_set(RADIO_FIELD_BAND, &band);
    radio_model_set(RADIO_FIELD_FREQ, &freq);

    // 播放态回流：以音频管理活跃下行源为准（播放键切 audio_manage 源，
    playing = (audio_manage_get_active_src() == AUDIO_SRC_RADIO) ? TRUE : FALSE;
    radio_model_set(RADIO_FIELD_PLAYING, &playing);
    
    
    // 预设表（0x1802）：数量或任一频点变化才重灌+通知
    csum = preset_checksum(info);
    if (csum != g_list_checksum) {
        g_list_checksum = csum;
        n = info->preset_num;   // 默认18 
        if (n > RADIO_STATION_MAX) n = RADIO_STATION_MAX;
        g_state.station_count = 0;
        for (i = 0; i < n; i++) {
            uint16_t f = info->preset_freq[i];
            g_state.stations[g_state.station_count++].freq =
                (band == RADIO_BAND_AM) ? (uint16_t)(f * 10) : f;
        }
        radio_model_set(RADIO_FIELD_LIST, &g_state.station_count);
    }

    // 当前台号（1-18，0=无）→ 列表高亮索引；无独立 FIELD，由 vm 对 station_index
    // diff 后转发 FREQ 事件驱动行样式刷新
    if (info->preset != g_last_preset) {
        g_last_preset = info->preset;
        if (info->preset == 0 || g_state.station_count == 0) {
            g_state.station_index = -1;
        } else {
            int8_t idx = (int8_t)(info->preset - 1);
            if (idx >= (int8_t)g_state.station_count) {
                idx = (int8_t)(g_state.station_count - 1);
            }
            g_state.station_index = idx;
        }
        model_notify();
    }

    // 扫描态聚合：SCAN 浏览 / SEEK 搜台 / AS 搜存 / PS 轮播 任一进行中即视为扫描
    scanning = (info->status & (UART_RADIO_ST_SCAN | UART_RADIO_ST_SEEK |
                                UART_RADIO_ST_AS | UART_RADIO_ST_PS)) ? TRUE : FALSE;
    radio_model_set(RADIO_FIELD_SCANNING, &scanning);

    return RET_OK;
}

ret_t radio_model_tune(uint16_t freq) {
    uint16_t wire = freq;
    // 手动设频（滚轮/数字选频）：跳跃式设频直发 0x9401，模型频率等快照回流校正。
    // FM 夹取 8750-10800（10kHz 量纲，超界收敛到边界）；AM 模型 kHz → 协议 10kHz
    if (g_state.band == RADIO_BAND_AM) {
        if (wire <= RADIO_AM_MIN) wire = RADIO_AM_MIN;
        if (wire >= RADIO_AM_MAX) wire = RADIO_AM_MAX;
        wire = (uint16_t)(wire / 10);
    } else {
        if (wire <= RADIO_FM_MIN) wire = RADIO_FM_MIN;
        if (wire >= RADIO_FM_MAX) wire = RADIO_FM_MAX;
    }
    return (vehicle_radio_set_freq(wire) == 0) ? RET_OK : RET_FAIL;
}

ret_t radio_model_scan_start(void) {
    return (vehicle_radio_ts_event(UART_RADIO_KEY_AS) == 0) ? RET_OK : RET_FAIL;
}

ret_t radio_model_scan_toggle(void) {
    if (g_state.playing) { //搜索时，先暂停收音机播放
        audio_manage_stop(AUDIO_SRC_RADIO); 
    }
    uint8_t key = g_state.scanning ? (uint8_t)UART_RADIO_KEY_STOP
                                   : (uint8_t)UART_RADIO_KEY_AS;
    return (vehicle_radio_ts_event(key) == 0) ? RET_OK : RET_FAIL;
}

ret_t radio_model_as_start(void) {
    // AS(0x02) 全频段搜台并存储（协议：结束自动执行 PS），状态经状态位回流
    return (vehicle_radio_ts_event(UART_RADIO_KEY_AS) == 0) ? RET_OK : RET_FAIL;
}

ret_t radio_model_ps_start(void) {
    // PS(0x03) 轮播存储台，每台停留数秒，状态经状态位回流
    return (vehicle_radio_ts_event(UART_RADIO_KEY_PS) == 0) ? RET_OK : RET_FAIL;
}

// 预留接口：播放/停止态下发 MCU 的串口指令（播放语义对应的协议键待定，
// 协议有 PS(0x03 轮播存储台)/STOP(0x09)，确认映射前仅打日志）。
ret_t radio_model_mcu_play_cmd(bool_t play) {
    // TODO(串口接入): 按协议组帧发送播放/停止指令到 MCU
    log_debug("radio: play cmd -> MCU (%s)\n", play ? "PLAY" : "STOP");
    return RET_OK;
}

ret_t radio_model_play_toggle(void) {
    audio_format_t fmt = {44100, 2, 16};

    if (g_state.scanning) { // 搜索中按播放键，先发 STOP 停止搜索
        vehicle_radio_ts_event(UART_RADIO_KEY_STOP);
    } 

    if (g_state.playing) {
        return (audio_manage_stop(AUDIO_SRC_RADIO) == 0) ? RET_OK : RET_FAIL;
    }
    return (audio_priority_multimedia_switch(AUDIO_SRC_RADIO, &fmt) == 0) ? RET_OK : RET_FAIL;
}

ret_t radio_model_station_select(int8_t index) {
    // 取预设台 0x9404：台号协议 1-18，列表索引从 0 起
    if (index < 0 || index >= (int8_t)g_state.station_count) return RET_BAD_PARAMS;
    return (vehicle_radio_load_preset((uint8_t)(index + 1)) == 0) ? RET_OK : RET_FAIL;
}

ret_t radio_model_save_preset(uint8_t preset) {
    // 存预设台 0x9403：长按列表项把当前频点写入该台号
    if (preset < 1 || preset > RADIO_STATION_MAX) return RET_BAD_PARAMS;
    return (vehicle_radio_save_preset(preset) == 0) ? RET_OK : RET_FAIL;
}

ret_t radio_model_station_step(int8_t dir) {
    // SEEK 语义由 MCU 执行（向高/低频点搜到台停），模型频率经轮询回流
    uint8_t key = (dir > 0) ? (uint8_t)UART_RADIO_KEY_SEEK_UP
                            : (uint8_t)UART_RADIO_KEY_SEEK_DOWN;
    return (vehicle_radio_ts_event(key) == 0) ? RET_OK : RET_FAIL;
}

bool_t radio_model_has_station(void) {
    // 判台：预设表（0x1802 回流）中非空槽（≠8750）的项 ≥2 视为"有台"，否则"无台"
    uint8_t i = 0;
    uint8_t n = 0;
    for (i = 0; i < g_state.station_count; i++) {
        if (g_state.stations[i].freq != RADIO_FREQ_EMPTY) n++;
    }
    return n >= 2;
}

ret_t radio_model_freq_step(int8_t dir) {
    // 无台时的手动步进调频：freq ±0.1（FM 0.01MHz 量纲 ±10 / AM kHz 量纲 ±100），
    // 频段边界夹取走 radio_model_tune（0x9401），新频率经快照回流校正
    uint16_t step = (g_state.band == RADIO_BAND_AM) ? 100 : 10;
    uint16_t wire = g_state.freq;
    wire = (dir >= 0) ? (uint16_t)(wire + step) : (uint16_t)(wire - step);
    if(wire > RADIO_FM_MAX) wire = RADIO_FM_MAX;
    if(wire < RADIO_FM_MIN) wire = RADIO_FM_MIN;
    return radio_model_tune(wire);
}
