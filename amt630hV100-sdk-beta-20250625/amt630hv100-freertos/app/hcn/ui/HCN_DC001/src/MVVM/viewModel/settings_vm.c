// src/MVVM/settings_vm.c
#include "settings_vm.h"
#include "awtk.h"
#include "MVVM/model/settings_model.h"
#include "logic/hcn_global.h"
#include "proxy/vehicle_argument.h"
#include "proxy/vehicle_data.h"

static bool_t            g_is_init = FALSE;

static mvvm_emitter_t    g_emitter;
static settings_change_t g_pending;       // emit 同步期间复用的 payload（与 dashboard_vm 同构）
static settings_model_t  g_last_seen;     // diff cache：避免 model emit 全量字段时重复通知

static void emit_field(settings_field_e f, const void* v) {
    g_pending.field = f;
    g_pending.value = v;
    mvvm_emitter_emit(&g_emitter, &g_pending);
}

static void on_settings_model_changed(void* ctx, const void* value) {
    (void)ctx;
    if (value == NULL) return;
    const settings_model_t* cur = (const settings_model_t*)value;

    if (cur->lang != g_last_seen.lang) {
        g_last_seen.lang = cur->lang;
        emit_field(SETTINGS_FIELD_LANG, &cur->lang);
    }
    if (cur->unit != g_last_seen.unit) {
        g_last_seen.unit = cur->unit;
        emit_field(SETTINGS_FIELD_UNIT, &cur->unit);
    }
    if (cur->brightness != g_last_seen.brightness) {
        g_last_seen.brightness = cur->brightness;
        emit_field(SETTINGS_FIELD_BRIGHTNESS, &cur->brightness);
    }
    if (cur->display != g_last_seen.display) {
        g_last_seen.display = cur->display;
        emit_field(SETTINGS_FIELD_DISPLAY, &cur->display);
    }
    if (cur->bluetooth != g_last_seen.bluetooth) {
        g_last_seen.bluetooth = cur->bluetooth;
        emit_field(SETTINGS_FIELD_BLUETOOTH, &cur->bluetooth);
    }
    if (cur->volume != g_last_seen.volume) {
        g_last_seen.volume = cur->volume;
        emit_field(SETTINGS_FIELD_VOLUME, &cur->volume);
    }
    if (cur->alarm != g_last_seen.alarm) {
        g_last_seen.alarm = cur->alarm;
        emit_field(SETTINGS_FIELD_ALARM, &cur->alarm);
    }
    if (cur->time_format != g_last_seen.time_format) {
        g_last_seen.time_format = cur->time_format;
        emit_field(SETTINGS_FIELD_TIME_FORMAT, &cur->time_format);
    }
}

ret_t settings_vm_init(void) {
    if (g_is_init) return RET_OK;

    mvvm_emitter_init(&g_emitter, "settings.vm");

    settings_model_init();
    // 同步初始快照，避免 init 后 model 第一次 emit 触发一遍 VM 全字段通知。
    g_last_seen = *settings_model_get_data();

    mvvm_emitter_on(settings_model_get_emitter(),
                    on_settings_model_changed, NULL);

    g_is_init = TRUE;
    return RET_OK;
}

mvvm_emitter_t* settings_vm_get_emitter(void) {
    return &g_emitter;
}

ret_t settings_vm_set(settings_field_e field, const void* value) {
    return_value_if_fail(field < SETTINGS_FIELD_MAX, RET_BAD_PARAMS);
    return_value_if_fail(value != NULL, RET_BAD_PARAMS);
    return settings_model_set(field, value);
}

settings_lang_e    settings_vm_get_language(void)   { return settings_model_get_data()->lang; }
settings_unit_e    settings_vm_get_unit(void)       { return settings_model_get_data()->unit; }
uint8_t            settings_vm_get_brightness(void) { return settings_model_get_data()->brightness; }
settings_display_e settings_vm_get_display(void)    { return settings_model_get_data()->display; }
bool_t             settings_vm_get_bluetooth(void)  { return settings_model_get_data()->bluetooth; }

ret_t settings_vm_set_volume(uint8_t volume) { return settings_model_set_volume(volume); }
ret_t settings_vm_set_alarm(settings_alarm_e alarm) { return settings_model_set_alarm(alarm); }

// ---------------- 增量包装：settings_view 便捷接口 ----------------

const settings_model_t* settings_vm_get_data(void) { return settings_model_get_data(); }

ret_t settings_vm_set_lang(settings_lang_e lang) {
    ret_t ret = RET_OK;
    return_value_if_fail(lang < SETTINGS_LANG_MAX, RET_BAD_PARAMS);
    ret = settings_model_set(SETTINGS_FIELD_LANG, &lang);
    // 切语言副作用：settings 枚举与数据层语言序一致（0=zh_CN 1=en_US，见 hcn_global.c
    // country_language_str）。locale_info_change → EVT_LOCALE_CHANGED → window_manager
    // 对全树 widget_re_translate_text，XML tr_text 控件整体重查词——与旧设置页点击
    // 路径（global_refresh_language）同效果
    if (ret == RET_OK) {
        global_refresh_language((uint8_t)lang);
    }
    return ret;
}

ret_t settings_vm_set_display(settings_display_e display) {
    ret_t ret = RET_OK;
    return_value_if_fail(display < SETTINGS_DISPLAY_MAX, RET_BAD_PARAMS);
    ret = settings_model_set(SETTINGS_FIELD_DISPLAY, &display);
    // 切主题副作用：settings 枚举映射到数据层 display_option_e
    // （proxy/vehicle_data.h，旧 view/set_view/display.h 已删）。
    // AUTO 新 UI 不支持（无对应选项），映射为 DAY，与 global_refresh_display 对 0/AUTO 不动作的
    // 旧语义不同——调用方传 AUTO 视同 DAY 立即切主题
    if (ret == RET_OK) {
        global_refresh_display(display == SETTINGS_DISPLAY_NIGHT
                                   ? (uint8_t)DISPLAY_NIGHT_OPTION
                                   : (uint8_t)DISPLAY_DAY_OPTION);
    }
    return ret;
}

ret_t settings_vm_set_brightness(uint8_t level) {
    ret_t ret = RET_OK;
    if (level < 1) level = 1;
    if (level > 3) level = 3;
    ret = settings_model_set(SETTINGS_FIELD_BRIGHTNESS, &level);
    if (ret == RET_OK) {
        vehicle_set_param_brightness(level);  // 背光档位 1-5，新 UI 三档直接透传（void 返回）
    }
    return ret;
}

ret_t settings_vm_set_bluetooth(bool_t on) {
    return settings_model_set(SETTINGS_FIELD_BLUETOOTH, &on);
}

ret_t settings_vm_set_time_format(uint8_t fmt) {
    // proxy 写穿在 model 层完成（settings_model_set_time_format）；此处仅转发
    return settings_model_set_time_format(fmt);
}
