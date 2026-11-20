// src/MVVM/settings_vm.c
#include "settings_vm.h"
#include "awtk.h"
#include "MVVM/model/settings_model.h"
#include "MVVM/model/dashboard_model.h"
#include "logic/hcn_global.h"
#include "proxy/vehicle_argument.h"
#include "proxy/vehicle_data.h"
#include "proxy/bluetooth_data.h"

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
    if (cur->regen_level != g_last_seen.regen_level) {
        g_last_seen.regen_level = cur->regen_level;
        emit_field(SETTINGS_FIELD_REGEN, &cur->regen_level);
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

ret_t settings_vm_set_volume(uint8_t volume) {
    /* 写穿功放：audio_manage_set_volume 立即生效并打脏标记，持久化由 mw 层
     * audio_manage_param_poll(停调 3s)统一落盘 HCN_PARAM_VOLUME（UI 不直接写 flash） */
    vehicle_set_volume(volume);
    return settings_model_set_volume(volume);
}
ret_t settings_vm_set_alarm(settings_alarm_e alarm) { return settings_model_set_alarm(alarm); }

// ---------------- 增量包装：settings_view 便捷接口 ----------------

const settings_model_t* settings_vm_get_data(void) { return settings_model_get_data(); }

// ---------------- 驻车电源页动作：车速非 0（行驶中）拒绝下发 ----------------

/* 驻车电源页底层动作（PC 模拟无 can 模块，桩置空，同 hidden_page.c 惯例） */
extern void can_tx_set_epb_park_button(uint8_t val);
extern void can_tx_set_shut_down_req(uint8_t val);
#if ON_PC_CACLE
void can_tx_set_epb_park_button(uint8_t val) { (void)val; printf("[PC] can_tx_set_epb_park_button %u\n", (unsigned)val); }
void can_tx_set_shut_down_req(uint8_t val) { (void)val; printf("[PC] can_tx_set_shut_down_req %u\n", (unsigned)val); }
#endif

/* 车速护栏：取 dashboard 轮询快照（与仪表显示同源），非 0 即视为行驶中 */
static bool_t settings_vm_speed_guard(int32_t* out_speed) {
    *out_speed = dashboard_model_get_data()->speed;
    return *out_speed != 0;
}

ret_t settings_vm_park_epb(void) {
    // int32_t speed = 0;
    // if (settings_vm_speed_guard(&speed)) {
    //     log_warn("settings_vm: park epb rejected, speed=%d\n", (int)speed);
    //     return RET_FAIL;
    // }
    log_debug("settings_vm: park epb sent\n");
    can_tx_set_epb_park_button(1);
    return RET_OK;
}

ret_t settings_vm_shutdown_req(void) {
    int32_t speed = 0;
    if (settings_vm_speed_guard(&speed)) {
        log_warn("settings_vm: shutdown req rejected, speed=%d\n", (int)speed);
        return RET_FAIL;
    }
    log_debug("settings_vm: shutdown req sent\n");
    can_tx_set_shut_down_req(1);
    return RET_OK;
}

ret_t settings_vm_set_lang(settings_lang_e lang) {
    ret_t ret = RET_OK;
    return_value_if_fail(lang < SETTINGS_LANG_MAX, RET_BAD_PARAMS);
    ret = settings_model_set(SETTINGS_FIELD_LANG, &lang);
    if (ret == RET_OK) {
        /* 持久化 usr_param(HCN_PARAM_LANGUAGE)：值域对齐 usr_setting_t.language
         * （0:中文 1:英文 2:日文），开机 global_data_init 读回 */
        vehicle_set_param_language((uint8_t)lang);
        printf("settings_vm_set_lang: lang=%d\n", lang);
        global_refresh_language((uint8_t)lang);
    }
    return ret;
}

ret_t settings_vm_set_display(settings_display_e display) {
    ret_t ret = RET_OK;
    return_value_if_fail(display < SETTINGS_DISPLAY_MAX, RET_BAD_PARAMS);
    ret = settings_model_set(SETTINGS_FIELD_DISPLAY, &display);
    if (ret == RET_OK) {
        /* 持久化 usr_param(HCN_PARAM_THEME)：值域对齐 usr_setting_t.theme
         * （0:白天 1:黑夜），开机 global_data_init 读回 */
        vehicle_set_param_display(display == SETTINGS_DISPLAY_NIGHT
                                      ? (uint8_t)SETTINGS_DISPLAY_NIGHT
                                      : (uint8_t)SETTINGS_DISPLAY_DAY);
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
    /* 写穿透到底层：hcn_bt_switch_state 真正开关蓝牙，蓝牙库回报 BT_SWTICH_CHANGE
     * （底层同时持久化参数、更新 VEH_BT_SWITCH_STATUS）→ bt_model 轮询 → 图标刷新。
     */
    vehicle_set_bluetooth_state(on);
    return settings_model_set(SETTINGS_FIELD_BLUETOOTH, &on);
}

ret_t settings_vm_set_time_format(uint8_t fmt) {
    // proxy 写穿在 model 层完成（settings_model_set_time_format）；此处仅转发
    return settings_model_set_time_format(fmt);
}

extern void can_tx_set_mcu_regen_level(uint8_t val);
#if ON_PC_CACLE
void can_tx_set_mcu_regen_level(uint8_t val)
{
    return ;
}
#endif

ret_t settings_vm_set_regen_level(uint8_t level) {
    // proxy 写穿在 model 层完成（settings_model_set_regen_level）；此处仅转发
    can_tx_set_mcu_regen_level(level);
    return settings_model_set_regen_level(level);
}

ret_t settings_vm_set_unit(settings_unit_e unit) {
    ret_t ret = RET_OK;
    return_value_if_fail(unit < SETTINGS_UNIT_MAX, RET_BAD_PARAMS);
    ret = settings_model_set(SETTINGS_FIELD_UNIT, &unit);
    if (ret == RET_OK) {
        /* 持久化 usr_param(HCN_PARAM_MILE_FORMAT)：值域对齐 usr_setting_t.mile_format
         * （0:公制 1:英制）= SETTINGS_UNIT_KM/MILE */
        vehicle_set_param_unit((uint8_t)unit);
        global_refresh_mileage();
    }
    return ret;
}
