// src/proxy/vehicle_radio.c — 收音数据适配层实现
#include "vehicle_radio.h"
#include <string.h>

#if !ON_PC_CACLE

const uart_radio_info_t* vehicle_radio_get_info(void) {
    return get_radio_info();
}

int vehicle_radio_set_freq(uint16_t freq) {
    return send_mcu_radio_set_freq(freq);
}

int vehicle_radio_ts_event(uint8_t key) {
    return send_mcu_radio_ts_event(key);
}

int vehicle_radio_load_preset(uint8_t preset) {
    return send_mcu_radio_load_preset(preset);
}

int vehicle_radio_save_preset(uint8_t preset) {
    // 长按列表项存台：当前频点写入指定预设位（0x9403），新表由快照回流
    return send_mcu_radio_save_preset(preset);
}

int vehicle_radio_request_info(void) {
    // 主动获取 Tuner 频率与预设表（应答 0x1801/0x1802）
    int ret = send_mcu_radio_get_tuner_info();
    if (ret == 0) ret = send_mcu_radio_get_preset_info();
    return ret;
}

#else /* ON_PC_CACLE：本地模拟 */

static uart_radio_info_t g_sim;
static bool g_sim_inited = false;
static bool g_sim_scan = false;       // SCAN 进行中
static uint8_t g_sim_scan_calls = 0;  // 轮询计数：两询步进一台（model 300ms 一询 ≈ 600ms/台）

static const uint16_t s_sim_presets[] = {
    8750, 9005, 9310, 9810, 10230, 10610,  // 87.50/90.05/93.10/98.10/102.30/106.10 MHz
};
#define SIM_PRESET_NUM ((uint8_t)(sizeof(s_sim_presets) / sizeof(s_sim_presets[0])))

static void sim_init(void) {
    uint8_t i = 0;
    memset(&g_sim, 0, sizeof(g_sim));
    g_sim.freq = 9005;                    // 90.05 MHz，与参考图一致
    g_sim.band = UART_RADIO_BAND_FM1;
    g_sim.preset = 2;                     // 台号 1-18
    g_sim.status = UART_RADIO_ST_ST;
    g_sim.preset_num = SIM_PRESET_NUM;
    for (i = 0; i < SIM_PRESET_NUM; i++) {
        g_sim.preset_freq[i] = s_sim_presets[i];
    }
    g_sim.fm_min_freq = 8750;
    g_sim.fm_max_freq = 10800;
    g_sim.fm_step = 10;
    g_sim.info_valid = true;
    g_sim.range_valid = true;
    g_sim_inited = true;
}

// 从当前频率就近定位预设表位置后 ±1 环绕
static void sim_seek(int dir) {
    uint8_t i = 0;
    uint8_t count = g_sim.preset_num;
    while (i < count && g_sim.preset_freq[i] != g_sim.freq) i++;
    if (i >= count) i = 0;
    i = (uint8_t)((i + count + dir) % count);
    g_sim.freq = g_sim.preset_freq[i];
    g_sim.preset = (uint8_t)(i + 1);
}

const uart_radio_info_t* vehicle_radio_get_info(void) {
    if (!g_sim_inited) sim_init();
    if (g_sim_scan) {
        // 扫描步进由轮询驱动（model 300ms 一询）；绕回首台视为扫完一轮自停
        if (++g_sim_scan_calls >= 2) {
            g_sim_scan_calls = 0;
            sim_seek(1);
            if (g_sim.preset == 1) {
                g_sim_scan = false;
                g_sim.status = UART_RADIO_ST_ST;
            }
        }
    }
    return &g_sim;
}

int vehicle_radio_set_freq(uint16_t freq) {
    if (!g_sim_inited) sim_init();
    if (freq <= g_sim.fm_min_freq) freq = g_sim.fm_min_freq;
    if (freq >= g_sim.fm_max_freq) freq = g_sim.fm_max_freq;
    g_sim_scan = false;
    g_sim.status = UART_RADIO_ST_ST;
    g_sim.freq = freq;
    g_sim.preset = 0;   // 手动设频脱离预设台
    return 0;
}

int vehicle_radio_ts_event(uint8_t key) {
    if (!g_sim_inited) sim_init();
    switch (key) {
    case UART_RADIO_KEY_SEEK_UP:
        g_sim_scan = false;
        sim_seek(1);
        g_sim.status = UART_RADIO_ST_ST;
        break;
    case UART_RADIO_KEY_SEEK_DOWN:
        g_sim_scan = false;
        sim_seek(-1);
        g_sim.status = UART_RADIO_ST_ST;
        break;
    case UART_RADIO_KEY_SCAN:
        g_sim_scan = true;
        g_sim_scan_calls = 0;
        g_sim.status |= UART_RADIO_ST_SCAN;
        break;
    case UART_RADIO_KEY_AS:
        // PC 简化：AS/PS 均按预设表逐台轮播演示（AS 的搜存以预设表已有台代替）
        g_sim_scan = true;
        g_sim_scan_calls = 0;
        g_sim.status = (uint8_t)((g_sim.status & ~UART_RADIO_ST_PS) | UART_RADIO_ST_AS);
        break;
    case UART_RADIO_KEY_PS:
        g_sim_scan = true;
        g_sim_scan_calls = 0;
        g_sim.status = (uint8_t)((g_sim.status & ~UART_RADIO_ST_AS) | UART_RADIO_ST_PS);
        break;
    case UART_RADIO_KEY_STOP:
        g_sim_scan = false;
        g_sim.status = UART_RADIO_ST_ST;
        break;
    default:
        break;
    }
    return 0;
}

int vehicle_radio_load_preset(uint8_t preset) {
    if (!g_sim_inited) sim_init();
    if (preset < 1 || preset > g_sim.preset_num) return -1;
    g_sim_scan = false;
    g_sim.status = UART_RADIO_ST_ST;
    g_sim.freq = g_sim.preset_freq[preset - 1];
    g_sim.preset = preset;
    return 0;
}

int vehicle_radio_save_preset(uint8_t preset) {
    // 模拟 0x9403：当前频点写入指定预设位；存到现有台数之外的空位时预设表扩到该台号
    // （等价 MCU 行为：0x9403 存台后 0x1802 上报的 preset_num/preset_freq 更新）
    if (!g_sim_inited) sim_init();
    if (preset < 1 || preset > UART_RADIO_PRESET_NUM_MAX) return -1;
    g_sim_scan = false;
    g_sim.status = UART_RADIO_ST_ST;
    if (preset > g_sim.preset_num) {
        g_sim.preset_num = preset;
    }
    g_sim.preset_freq[preset - 1] = g_sim.freq;
    g_sim.preset = preset;
    return 0;
}

int vehicle_radio_request_info(void) {
    return 0;   // PC 桩快照恒有效，无需请求
}

#endif
