// src/model/settings_model.h
#ifndef SETTINGS_MODEL_H
#define SETTINGS_MODEL_H

#include "MVVM/core/emitter.h"
#include <stdbool.h>
#include <stdint.h>

BEGIN_C_DECLS

// 数据领域枚举归属 model 层；VM 层通过 include model.h 即可拿到。
typedef enum {
    SETTINGS_LANG_ZH = 0,
    SETTINGS_LANG_EN,
    SETTINGS_LANG_JA,
    SETTINGS_LANG_MAX,
} settings_lang_e;

typedef enum {
    SETTINGS_UNIT_KM = 0,
    SETTINGS_UNIT_MILE,
    SETTINGS_UNIT_MAX,
} settings_unit_e;

typedef enum {
    SETTINGS_DISPLAY_DAY = 0,
    SETTINGS_DISPLAY_NIGHT,
    SETTINGS_DISPLAY_AUTO,
    SETTINGS_DISPLAY_MAX,
} settings_display_e;

typedef enum {
    SETTINGS_ALARM_OFF = 0,
    SETTINGS_ALARM_LOW,
    SETTINGS_ALARM_HIGH,
    SETTINGS_ALARM_MAX,
} settings_alarm_e;

// settings_field_e 正式定义在 model 层（Task 3）。
typedef enum {
    SETTINGS_FIELD_LANG = 0,
    SETTINGS_FIELD_UNIT,
    SETTINGS_FIELD_BRIGHTNESS,
    SETTINGS_FIELD_DISPLAY,
    SETTINGS_FIELD_BLUETOOTH,
    SETTINGS_FIELD_VOLUME,      // 音量 0-40(2026-11-12 重刻度)
    SETTINGS_FIELD_ALARM,       // 防盗报警器
    SETTINGS_FIELD_TIME_FORMAT, // 时间制式 0=24h 1=12h
    SETTINGS_FIELD_REGEN,       // 能量回馈等级 1-2
    SETTINGS_FIELD_MAX,
} settings_field_e;

typedef struct {
    settings_lang_e    lang;
    settings_unit_e    unit;
    uint8_t            brightness;
    settings_display_e display;
    bool_t             bluetooth;
    uint8_t            volume;      // 音量 0-40(2026-11-12 重刻度)
    settings_alarm_e   alarm;       // 防盗报警器档位
    uint8_t            time_format; // 时间制式 0=24h 1=12h（与 vehicle 参数同量纲）
    uint8_t            regen_level; // 能量回馈等级 1-2（与 vehicle 参数同量纲）
} settings_model_t;

ret_t                   settings_model_init(void);
mvvm_emitter_t*         settings_model_get_emitter(void);
ret_t                   settings_model_set(settings_field_e field,
                                          const void* value);
const settings_model_t* settings_model_get_data(void);

ret_t                   settings_model_set_volume(uint8_t volume);
ret_t                   settings_model_set_alarm(settings_alarm_e alarm);
ret_t                   settings_model_set_time_format(uint8_t fmt);
ret_t                   settings_model_set_regen_level(uint8_t level);

END_C_DECLS
#endif