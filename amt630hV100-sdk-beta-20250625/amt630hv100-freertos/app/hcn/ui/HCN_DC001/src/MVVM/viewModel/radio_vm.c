// src/MVVM/viewModel/radio_vm.c
#include "radio_vm.h"
#include "awtk.h"
#include "MVVM/model/radio_model.h"

static bool_t g_is_init = FALSE;

static mvvm_emitter_t g_emitter;
static radio_change_t g_pending;        // emit 同步期间复用的 payload（与 settings_vm 同构）
static radio_model_t g_last_seen;       // diff cache：避免 model emit 全量字段时重复通知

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

    if (cur->band != g_last_seen.band) {
        g_last_seen.band = cur->band;
        emit_field(RADIO_FIELD_BAND, &cur->band);
    }
    if (cur->freq != g_last_seen.freq) {
        g_last_seen.freq = cur->freq;
        emit_field(RADIO_FIELD_FREQ, &cur->freq);
    }
    // 列表内容以 (数量 + 频点校验和) 近似 diff：扫描入表/频段重灌都会改变二者之一
    if (cur->station_count != g_last_seen.station_count ||
        list_checksum(cur) != list_checksum(&g_last_seen)) {
        g_last_seen.station_count = cur->station_count;
        emit_field(RADIO_FIELD_LIST, &cur->station_count);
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

    g_is_init = TRUE;
    return RET_OK;
}

mvvm_emitter_t* radio_vm_get_emitter(void) {
    return &g_emitter;
}

ret_t radio_vm_set_band(radio_band_e band) {
    return_value_if_fail(band < RADIO_BAND_MAX, RET_BAD_PARAMS);
    return radio_model_set_band(band);
}

ret_t radio_vm_tune(uint16_t freq) {
    return radio_model_tune(freq);
}

ret_t radio_vm_scan_toggle(void) {
    return radio_model_scan_toggle();
}

ret_t radio_vm_play_toggle(void) {
    return radio_model_play_toggle();
}

ret_t radio_vm_station_select(int8_t index) {
    return radio_model_station_select(index);
}

ret_t radio_vm_station_step(int8_t dir) {
    return radio_model_station_step(dir);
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
