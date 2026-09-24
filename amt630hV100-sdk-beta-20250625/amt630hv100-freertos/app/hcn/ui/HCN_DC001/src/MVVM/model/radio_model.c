// src/MVVM/model/radio_model.c
#include "MVVM/model/radio_model.h"
#include "awtk.h"

// 模拟数据：各频段预设的有效电台频点（真机替换为 tuner 驱动写入）。
static const uint16_t s_fm_presets[] = {
    8750, 9005, 9310, 9810, 10230, 10610, 10800,  // 87.50/90.05/93.10/98.10/102.30/106.10/108.00 MHz
};
static const uint16_t s_am_presets[] = {
    531, 603, 810, 999, 1134, 1287, 1476, 1629,   // kHz，9kHz 栅格
};

// 模拟搜台参数：每 tick 步进与周期（仅扫描模拟用）。
#define RADIO_SCAN_TICK_MS   100
#define RADIO_FM_SCAN_STEP   50    /* 0.50 MHz / tick */
#define RADIO_AM_SCAN_STEP   90    /* 90 kHz / tick   */

static radio_model_t g_state;
static mvvm_emitter_t g_em;
static bool_t g_is_init = FALSE;
static uint32_t g_scan_timer = TK_INVALID_ID;
static uint16_t g_band_freq[RADIO_BAND_MAX];  // 各频段记忆频率

static const uint16_t* band_presets(radio_band_e band, uint8_t* count) {
    if (band == RADIO_BAND_AM) {
        *count = (uint8_t)(sizeof(s_am_presets) / sizeof(s_am_presets[0]));
        return s_am_presets;
    }
    *count = (uint8_t)(sizeof(s_fm_presets) / sizeof(s_fm_presets[0]));
    return s_fm_presets;
}

static uint16_t band_min(radio_band_e band) {
    return (band == RADIO_BAND_AM) ? RADIO_AM_MIN : RADIO_FM_MIN;
}

static uint16_t band_max(radio_band_e band) {
    return (band == RADIO_BAND_AM) ? RADIO_AM_MAX : RADIO_FM_MAX;
}

static uint16_t band_step(radio_band_e band) {
    return (band == RADIO_BAND_AM) ? RADIO_AM_STEP : RADIO_FM_STEP;
}

static void model_notify(void) {
    mvvm_emitter_emit(&g_em, &g_state);
}

// 把列表重灌为该频段的模拟预置台（模拟"已存台"数据）。
static void seed_station_list(void) {
    const uint16_t* presets = NULL;
    uint8_t count = 0;
    uint8_t i = 0;

    g_state.station_count = 0;
    presets = band_presets(g_state.band, &count);
    for (i = 0; i < count && g_state.station_count < RADIO_STATION_MAX; i++) {
        g_state.stations[g_state.station_count++].freq = presets[i];
    }
}

static int8_t find_station(uint16_t freq) {
    uint8_t i = 0;
    for (i = 0; i < g_state.station_count; i++) {
        if (g_state.stations[i].freq == freq) return (int8_t)i;
    }
    return -1;
}

static uint16_t clamp_snap(uint16_t freq) {
    uint16_t min = band_min(g_state.band);
    uint16_t max = band_max(g_state.band);
    uint16_t step = band_step(g_state.band);

    if (freq <= min) return min;
    if (freq >= max) return max;
    // 就近吸附到调谐栅格上
    return min + (uint16_t)(((freq - min) + step / 2) / step * step);
}

ret_t radio_model_init(void) {
    if (g_is_init) return RET_OK;

    g_state.band = RADIO_BAND_FM;
    g_band_freq[RADIO_BAND_FM] = 9005;  // 90.05 MHz，与参考图一致
    g_band_freq[RADIO_BAND_AM] = 999;   // 999 kHz
    g_state.freq = g_band_freq[RADIO_BAND_FM];
    seed_station_list();
    g_state.station_index = find_station(g_state.freq);
    g_state.scanning = FALSE;
    g_state.playing = FALSE;

    mvvm_emitter_init(&g_em, "radio.model");
    g_is_init = TRUE;
    return RET_OK;
}

mvvm_emitter_t* radio_model_get_emitter(void) { return &g_em; }

const radio_model_t* radio_model_get_data(void) { return &g_state; }

static bool_t field_changed(radio_field_e f, const void* v) {
    switch (f) {
    case RADIO_FIELD_BAND:     return *(radio_band_e*)v != g_state.band;
    case RADIO_FIELD_FREQ:     return *(uint16_t*)v != g_state.freq;
    case RADIO_FIELD_LIST:     return TRUE;   // 列表为引用语义，由调用方保证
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

static ret_t scan_stop_internal(void) {
    if (g_scan_timer != TK_INVALID_ID) {
        timer_remove(g_scan_timer);
        g_scan_timer = TK_INVALID_ID;
    }
    if (g_state.scanning) {
        g_state.scanning = FALSE;
        model_notify();
    }
    return RET_OK;
}

// 模拟搜台 tick：按步进扫频，命中预设频点即入列表。
static ret_t on_scan_tick(const timer_info_t* timer) {
    (void)timer;
    const uint16_t* presets = NULL;
    uint8_t preset_count = 0;
    uint8_t i = 0;
    uint16_t prev = g_state.freq;
    uint16_t step = (g_state.band == RADIO_BAND_AM) ? RADIO_AM_SCAN_STEP : RADIO_FM_SCAN_STEP;
    uint16_t max = band_max(g_state.band);
    bool_t list_dirty = FALSE;

    g_state.freq = (uint16_t)tk_min(max, prev + step);

    presets = band_presets(g_state.band, &preset_count);
    for (i = 0; i < preset_count; i++) {
        uint16_t f = presets[i];
        // 命中 (prev, cur] 区间内的预设频点（起始频点已在 scan_start 入表）
        if (f > prev && f <= g_state.freq && g_state.station_count < RADIO_STATION_MAX &&
            (g_state.station_count == 0 || g_state.stations[g_state.station_count - 1].freq != f)) {
            g_state.stations[g_state.station_count++].freq = f;
            g_state.station_index = (int8_t)(g_state.station_count - 1);
            list_dirty = TRUE;
        }
    }

    if (list_dirty) model_notify();
    else if (g_state.freq != prev) model_notify();

    if (g_state.freq >= max) {
        // 扫完整个频段：停表并回选第一个台
        scan_stop_internal();
        if (g_state.station_count > 0) {
            radio_model_station_select(0);
        }
    }
    return RET_REPEAT;
}

ret_t radio_model_set_band(radio_band_e band) {
    return_value_if_fail(band < RADIO_BAND_MAX, RET_BAD_PARAMS);
    scan_stop_internal();
    if (band == g_state.band) return RET_OK;

    g_band_freq[g_state.band] = g_state.freq;
    g_state.band = band;
    g_state.freq = g_band_freq[band];
    seed_station_list();
    g_state.station_index = find_station(g_state.freq);
    model_notify();
    return RET_OK;
}

ret_t radio_model_tune(uint16_t freq) {
    uint16_t snapped = 0;
    scan_stop_internal();  // 拖动刻度尺视为手动调谐，终止自动搜索

    snapped = clamp_snap(freq);
    if (snapped == g_state.freq) return RET_OK;
    g_state.freq = snapped;
    g_state.station_index = find_station(snapped);
    model_notify();
    return RET_OK;
}

ret_t radio_model_scan_toggle(void) {
    if (g_state.scanning) {
        return scan_stop_internal();
    }

    g_state.station_count = 0;
    g_state.station_index = -1;
    g_state.freq = band_min(g_state.band);
    g_state.scanning = TRUE;

    // 起始频点本身有效则先入表
    {
        const uint16_t* presets = NULL;
        uint8_t preset_count = 0;
        uint8_t i = 0;
        presets = band_presets(g_state.band, &preset_count);
        for (i = 0; i < preset_count; i++) {
            if (presets[i] == g_state.freq) {
                g_state.stations[g_state.station_count++].freq = presets[i];
                g_state.station_index = 0;
                break;
            }
        }
    }

    model_notify();
    g_scan_timer = timer_add(on_scan_tick, NULL, RADIO_SCAN_TICK_MS);
    return RET_OK;
}

// 预留接口：播放/停止态下发 MCU 的串口指令（协议帧格式确定后替换本实现）。
// 模拟阶段仅打日志，无其它副作用；调用时机由 radio_model_play_toggle 保证状态已生效。
ret_t radio_model_mcu_play_cmd(bool_t play) {
    // TODO(串口接入): 按协议组帧发送播放/停止指令到 MCU
    log_debug("radio: play cmd -> MCU (%s)\n", play ? "PLAY" : "STOP");
    return RET_OK;
}

ret_t radio_model_play_toggle(void) {
    bool_t play = !g_state.playing;
    ret_t ret = radio_model_set(RADIO_FIELD_PLAYING, &play);

    if (ret == RET_OK) {
        radio_model_mcu_play_cmd(g_state.playing);   // 状态生效后下发（预留串口接口）
    }
    return ret;
}

ret_t radio_model_station_select(int8_t index) {
    if (index < 0 || index >= (int8_t)g_state.station_count) return RET_BAD_PARAMS;
    scan_stop_internal();

    g_state.station_index = index;
    g_state.freq = g_state.stations[index].freq;
    model_notify();
    return RET_OK;
}

ret_t radio_model_station_step(int8_t dir) {
    int8_t count = (int8_t)g_state.station_count;
    int8_t next = 0;

    if (count <= 0) return RET_OK;
    scan_stop_internal();

    if (g_state.station_index < 0) {
        next = (dir > 0) ? 0 : (int8_t)(count - 1);
    } else {
        next = (int8_t)((g_state.station_index + dir + count) % count);
    }
    return radio_model_station_select(next);
}
