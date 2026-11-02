/**
*
* @file hcn_alarm_audio.c
*
* @brief 报警蜂鸣 sink 适配层实现 —— alarm_manage 的 emit_tone 回调转
*        audio_manage 提示音接口(audio_manage_tone_play/stop).
*        wav_id -> RomFS 路径映射表集中在此, 资源随 UI rom.bin 打包
*        (rommaker, 包内路径即打包目录相对路径).
*
* @ingroup PackageName
* (note: this needs exactly one @defgroup somewhere)
*
* @date	2026/09/23
* @author och
*
*/
#include <string.h>
#include "config/hcn_config.h"

#if defined(HCN_ALARM_MANAGE_ENABLE) && defined(HCN_AUDIO_MANAGE_ENABLE)

#include "alarm_manage/hcn_alarm_manage.h"
#include "audio_manage/hcn_audio_manage.h"
#include "log/hcn_log.h"

/* wav_id -> RomFS 路径映射表(与 res 打包目录 audio/ 下文件对齐).
 * 标注[未打包]的资源落盘后在此补表, 并对齐 alarm_manage 的 DUR_* 宏. */
static const struct {
    uint16_t    id;
    const char *path;
} g_tone_map[] = {
    { ALARM_WAV_600_1,      "audio/600hz_500ms_on_500ms_off.wav" },
    { ALARM_WAV_TURN,       "audio/click_turn_500ms_on.wav" },   /* 转向第一次亮 */
    { ALARM_WAV_TURN_CLACK, "audio/clack_turn_500ms_on.wav" },   /* 转向第二次亮(交替) */
    /* 2026-10-23 补齐(app/hcn/ui/audio 资源,rom.bin 随固件生成) */
    { ALARM_WAV_744_6,     "audio/744hz_500ms_on_500ms_off.wav" },
    { ALARM_WAV_LONG,      "audio/2.25hz_1s_keep_alarm.wav" },
    { ALARM_WAV_SEATBELT,  "audio/2hz_500ms_on_500ms_off.wav" },
    { ALARM_WAV_195_6,     "audio/1.95hz_400ms_0n_400ms_off.wav" },
    { ALARM_WAV_600_6,     "audio/600hz_500ms_on_500ms_off.wav" },  /* 与 600_1 同文件,loops 区分 */
    { ALARM_WAV_600_3,     "audio/600hz_500ms_on_500ms_off.wav" },
    { ALARM_WAV_BTN_CHIME, "audio/car_button_chime.wav" },   /* 按键操作音 */
};

/**
 * @brief  wav_id -> RomFS 路径; 无该资源返回 NULL
 */
const char *alarm_tone_id_to_path(uint16_t wav_id)
{
    uint32_t i;

    for (i = 0; i < sizeof(g_tone_map) / sizeof(g_tone_map[0]); i++) {
        if (g_tone_map[i].id == wav_id)
            return g_tone_map[i].path;
    }
    return NULL;
}

/* 蜂鸣 sink: alarm_manage 已做单通道仲裁(换顶时同拍先 stop 后 play),
 * 此处不按 rule_id 维护状态; start=false 一律停当前提示音.
 * 交替音(click/clack)的选用已在 alarm_manage 内完成, 本层只按 spec.wav_id 播. */
static void alarm_tone_sink(const alarm_tone_spec_t *spec, alarm_prio_e prio,
                            uint8_t rule_id, bool start)
{
    const char *path;

    (void)prio;

    if (!start) {
        audio_manage_tone_stop();
    /* [占位] 车辆提示音(预留): 本产品暂无独立车辆提示音源(转向灯 click/clack
     *  不属于车辆提示音), 接入后按矩阵在媒体/通话激活时改走混音通道叠加;
     *  无主源时回退抢占通道单独播(同按键音处理)。当前不处理。 */
        return;
    }

    path = alarm_tone_id_to_path(spec->wav_id);
    if (path == NULL) {
        hcn_log_warn("tone wav %u not packed, rule %u skipped", spec->wav_id, rule_id);
        return;
    }

    audio_tone_req_t req = {0};
    req.path   = path;
    req.loops  = spec->loops;
    req.max_ms = spec->max_ms;
    if (audio_manage_tone_play(&req) < 0) {
        hcn_log_error("tone play req fail, rule %u", rule_id);
    } else {
        hcn_log_info("tone start rule=%u wav=%u loops=%u max_ms=%u",
                     rule_id, spec->wav_id, spec->loops, spec->max_ms);
    }
}

/* 蜂鸣压制查询(矩阵: 蓝牙电话保持, 通话结束后条件仍在则播):
 * 通话进行中 alarm_manage 冻结蜂鸣仲裁, 由本回调告知当前是否压制 */
static bool alarm_tone_defer_active(void)
{
    return audio_manage_get_active_src() == AUDIO_SRC_BT_CALL;
}

void alarm_tone_adapter_register(void)
{
    alarm_sinks_t s = {0};

    s.emit_tone = alarm_tone_sink;
    s.tone_deferred = alarm_tone_defer_active;
    alarm_manage_register_sinks(&s);
    hcn_log_info("alarm tone adapter registered");
}

#endif /* HCN_ALARM_MANAGE_ENABLE && HCN_AUDIO_MANAGE_ENABLE */
