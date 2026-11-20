// src/MVVM/viewModel/radio_vm.c
#include "radio_vm.h"
#include "awtk.h"
#include "MVVM/model/radio_model.h"

static bool_t g_is_init = FALSE;

static mvvm_emitter_t g_emitter;
static radio_change_t g_pending;        // emit 同步期间复用的 payload（与 settings_vm 同构）
static radio_model_t g_last_seen;       // diff cache：避免 model emit 全量字段时重复通知

// 快照轮询周期：MCU 不主动告知 UI 数据变化，model 侧状态全部由轮询快照 diff 回流
#define RADIO_VM_POLL_MS (300)
static uint32_t g_poll_timer = TK_INVALID_ID;

static ret_t on_poll_timer(const timer_info_t* info) {
    (void)info;
    radio_model_poll();
    return RET_REPEAT;
}

static void emit_field(radio_field_e f, const void* v) {
    g_pending.field = f;
    g_pending.value = v;
    mvvm_emitter_emit(&g_emitter, &g_pending);
}

static uint32_t list_checksum(const radio_model_t* m) {
    uint32_t sum = 0;
    uint8_t i = 0;
    for (i = 0; i < m->station_count; i++) {
        sum += m->stations[i].freq;
    }
    return sum + m->station_count;
}

static void on_radio_model_changed(void* ctx, const void* value) {
    (void)ctx;
    if (value == NULL) return;
    const radio_model_t* cur = (const radio_model_t*)value;
    bool_t freq_emitted = FALSE;

    if (cur->band != g_last_seen.band) {
        g_last_seen.band = cur->band;
        emit_field(RADIO_FIELD_BAND, &cur->band);
    }
    if (cur->freq != g_last_seen.freq) {
        g_last_seen.freq = cur->freq;
        emit_field(RADIO_FIELD_FREQ, &cur->freq);
        freq_emitted = TRUE;
    }
    // 列表内容以 (数量 + 频点校验和) 近似 diff：预设表重灌/频段换算变化都会改变二者之一
    if (cur->station_count != g_last_seen.station_count ||
        list_checksum(cur) != list_checksum(&g_last_seen)) {
        g_last_seen.station_count = cur->station_count;
        emit_field(RADIO_FIELD_LIST, &cur->station_count);
    }
    // 台号（高亮索引）变化补发 FREQ：PS 轮播等场景 freq 与台号同变已被上面覆盖，
    // 仅高亮移动（freq 相同）时也要驱动行样式刷新
    if (!freq_emitted && cur->station_index != g_last_seen.station_index) {
        emit_field(RADIO_FIELD_FREQ, &cur->freq);
    }
    if (cur->scanning != g_last_seen.scanning) {
        g_last_seen.scanning = cur->scanning;
        emit_field(RADIO_FIELD_SCANNING, &cur->scanning);
    }
    if (cur->playing != g_last_seen.playing) {
        g_last_seen.playing = cur->playing;
        emit_field(RADIO_FIELD_PLAYING, &cur->playing);
    }

    g_last_seen = *cur;  // 同步剩余字段，保持快照一致
}

ret_t radio_vm_init(void) {
    if (g_is_init) return RET_OK;

    mvvm_emitter_init(&g_emitter, "radio.vm");

    radio_model_init();
    // 同步初始快照，避免 init 后 model 第一次 emit 触发一遍 VM 全字段通知。
    g_last_seen = *radio_model_get_data();

    mvvm_emitter_on(radio_model_get_emitter(), on_radio_model_changed, NULL);

    // 轮询快照（全局 model 定时器不随窗口销毁停止，与 time_vm 同策略）
    g_poll_timer = timer_add(on_poll_timer, NULL, RADIO_VM_POLL_MS);

    g_is_init = TRUE;
    return RET_OK;
}

mvvm_emitter_t* radio_vm_get_emitter(void) {
    return &g_emitter;
}

ret_t radio_vm_tune(uint16_t freq) {
    return radio_model_tune(freq);
}

ret_t radio_vm_scan_toggle(void) {
    return radio_model_scan_toggle();
}

ret_t radio_vm_as_start(void) {
    return radio_model_as_start();
}

ret_t radio_vm_ps_start(void) {
    return radio_model_ps_start();
}

ret_t radio_vm_scan_start(void) {
    return radio_model_scan_start();
}

ret_t radio_vm_play_toggle(void) {
    return radio_model_play_toggle();
}

ret_t radio_vm_station_select(int8_t index) {
    return radio_model_station_select(index);
}

ret_t radio_vm_save_preset(uint8_t preset) {
    return radio_model_save_preset(preset);
}

ret_t radio_vm_station_step(int8_t dir) {
    return radio_model_station_step(dir);
}

bool_t radio_vm_has_station(void) {
    return radio_model_has_station();
}

ret_t radio_vm_freq_step(int8_t dir) {
    return radio_model_freq_step(dir);
}

radio_band_e         radio_vm_get_band(void) { return radio_model_get_data()->band; }
uint16_t             radio_vm_get_freq(void) { return radio_model_get_data()->freq; }
const radio_model_t* radio_vm_get_data(void) { return radio_model_get_data(); }

const char* radio_vm_format_freq(uint16_t freq, radio_band_e band) {
    static char buf[16];
    if (band == RADIO_BAND_FM) {
        tk_snprintf(buf, sizeof(buf), "%d.%02d", (int)(freq / 100), (int)(freq % 100));
    } else {
        tk_snprintf(buf, sizeof(buf), "%d", (int)freq);
    }
    return buf;
}

const char* radio_vm_format_unit(radio_band_e band) {
    return (band == RADIO_BAND_FM) ? "MHz" : "kHz";
}
