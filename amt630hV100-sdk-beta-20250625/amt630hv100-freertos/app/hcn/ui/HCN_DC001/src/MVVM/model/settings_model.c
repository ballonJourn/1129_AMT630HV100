// src/model/settings_model.c
#include "MVVM/model/settings_model.h"
#include "awtk.h"
#include "proxy/vehicle_argument.h"
#include "proxy/vehicle_data.h"

#if  !ON_PC_CACLE
#include "audio_manage/hcn_audio_manage.h"
#endif

// static 变量不能用函数调用初始化（C 不允许 static-storage initializer 含非常量表达式），
// 所有初值搬到 init() 里从 proxy 读取。
static settings_model_t g_state;
static mvvm_emitter_t   g_em;
static bool_t           g_is_init = FALSE;
static uint32_t         g_param_poll_timer = 0;  // usr_param 就绪轮询定时器（就绪后自移除）


static void load_from_usr_param(void) {
    g_state.lang       = (settings_lang_e)vehicle_get_param_language();
    g_state.unit       = (settings_unit_e)vehicle_get_param_unit();
    g_state.brightness = vehicle_get_param_brightness();
    g_state.display    = (settings_display_e)vehicle_get_param_display();
    g_state.bluetooth  = vehicle_get_param_bluetooth();
    g_state.time_format = vehicle_get_param_time_format();
    g_state.volume     = vehicle_get_param_volume();
    g_state.regen_level = vehicle_get_param_regen_level();
}


static ret_t on_param_ready_poll(const timer_info_t* timer) {
    (void)timer;
    if (!vehicle_get_param_recovery()) return RET_REPEAT;
    g_param_poll_timer = 0;
    load_from_usr_param();
    mvvm_emitter_emit(&g_em, &g_state);
    return RET_REMOVE;
}

ret_t settings_model_init(void) {
    if (g_is_init) return RET_OK;

    if (vehicle_get_param_recovery()) {
        load_from_usr_param();
    } else {
        g_param_poll_timer = timer_add(on_param_ready_poll, NULL, 300);
        if (g_param_poll_timer == 0) {
            log_warn("settings_model: param ready poll timer_add failed\n");
        }
    }
    mvvm_emitter_init(&g_em, "settings.model");

    g_is_init = TRUE;
    return RET_OK;
}

mvvm_emitter_t* settings_model_get_emitter(void) { return &g_em; }

const settings_model_t* settings_model_get_data(void) { return &g_state; }

static bool_t field_changed(settings_field_e f, const void* v) {
    switch (f) {
    case SETTINGS_FIELD_LANG:       return *(settings_lang_e*)v    != g_state.lang;
    case SETTINGS_FIELD_UNIT:       return *(settings_unit_e*)v    != g_state.unit;
    case SETTINGS_FIELD_BRIGHTNESS: return *(uint8_t*)v            != g_state.brightness;
    case SETTINGS_FIELD_DISPLAY:    return *(settings_display_e*)v != g_state.display;
    case SETTINGS_FIELD_BLUETOOTH:  return *(bool_t*)v             != g_state.bluetooth;
    case SETTINGS_FIELD_VOLUME:     return *(uint8_t*)v            != g_state.volume;
    case SETTINGS_FIELD_ALARM:      return *(settings_alarm_e*)v   != g_state.alarm;
    case SETTINGS_FIELD_TIME_FORMAT: return *(uint8_t*)v           != g_state.time_format;
    case SETTINGS_FIELD_REGEN:      return *(uint8_t*)v            != g_state.regen_level;
    default:                        return FALSE;
    }
}

static void apply_field(settings_field_e f, const void* v) {
    switch (f) {
    case SETTINGS_FIELD_LANG:       g_state.lang       = *(settings_lang_e*)v;    break;
    case SETTINGS_FIELD_UNIT:       g_state.unit       = *(settings_unit_e*)v;    break;
    case SETTINGS_FIELD_BRIGHTNESS: g_state.brightness = *(uint8_t*)v;            break;
    case SETTINGS_FIELD_DISPLAY:    g_state.display    = *(settings_display_e*)v; break;
    case SETTINGS_FIELD_BLUETOOTH:  g_state.bluetooth  = *(bool_t*)v;             break;
    case SETTINGS_FIELD_VOLUME:     g_state.volume     = *(uint8_t*)v;            break;
    case SETTINGS_FIELD_ALARM:      g_state.alarm      = *(settings_alarm_e*)v; break;
    case SETTINGS_FIELD_TIME_FORMAT: g_state.time_format = *(uint8_t*)v;         break;
    case SETTINGS_FIELD_REGEN:      g_state.regen_level = *(uint8_t*)v;          break;
    default:                        break;
    }
}

ret_t settings_model_set(settings_field_e field, const void* value) {
    return_value_if_fail(value != NULL, RET_BAD_PARAMS);
    return_value_if_fail(field < SETTINGS_FIELD_MAX, RET_BAD_PARAMS);
    if (!field_changed(field, value)) return RET_OK;
    apply_field(field, value);
    //printf("settings_model_set: field=%d, value=%d\n", field, *(uint8_t*)value);
    mvvm_emitter_emit(&g_em, &g_state);
    return RET_OK;
}

ret_t settings_model_set_volume(uint8_t volume) {
    if (volume > 40) volume = 40;   /* 2026-11-12 重刻度 0-40 */
    return settings_model_set(SETTINGS_FIELD_VOLUME, &volume);
}

ret_t settings_model_set_alarm(settings_alarm_e alarm) {
    return_value_if_fail(alarm < SETTINGS_ALARM_MAX, RET_BAD_PARAMS);
    return settings_model_set(SETTINGS_FIELD_ALARM, &alarm);
}

ret_t settings_model_set_time_format(uint8_t fmt) {
    // 写穿到车辆参数：time_vm 500ms 轮询缓存了 fmt（last_time_fmt），检测到变化会
    // 强制重发时间事件 → 顶栏 12/24h 显示跟随刷新（与旧 timer_refresh_500_ms 同策略）
    if (fmt > 1) fmt = 1;
    vehicle_set_param_time_format(fmt);
    return settings_model_set(SETTINGS_FIELD_TIME_FORMAT, &fmt);
}

ret_t settings_model_set_regen_level(uint8_t level) {
    if (level < 0) level = 0;
    if (level > 1) level = 1;
    vehicle_set_param_regen_level(level);
    return settings_model_set(SETTINGS_FIELD_REGEN, &level);
}
