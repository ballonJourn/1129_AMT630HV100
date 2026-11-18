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
#include "audio_manage/hcn_audio_mixer.h"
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

/* 蜂鸣 sink: 报警音域(S10 编号 1-14)走抢占通道(audio_manage_tone_play,
 * AUDIO_SRC_ALARM 静音媒体); 车辆提示音域(编号 15-32)按主源状态路由:
 *   主源(媒体/通话)在播 → audio_mixer_tone_play 混音叠加(不打断主源,
 *   矩阵"车辆提示音×多媒体/电话=混音"); 无主源 → 回退抢占通道且标
 *   preemptible(媒体起播可抢占, 被抢占/主源消失后经 prompt_active 查询
 *   为假, alarm_manage 重发并迁回混音通道)。
 * 交替音(click/clack)的选用已在 alarm_manage 内完成, 本层只按 spec.wav_id 播. */
static uint8_t s_prompt_rule = 0xFFu;   /* 当前提示音 rule_id; 0xFF = 无 */
static bool     s_prompt_mixer;        /* 当前路由: true=混音通道 false=抢占通道 */
static bool     s_prompt_seen_active;  /* 抢占通道播放已被观察到在播(区分排队/被抢占) */

static bool alarm_prompt_main_active(void)
{
    audio_src_e cur = audio_manage_get_active_src();

    return (cur == AUDIO_SRC_BT_MUSIC || cur == AUDIO_SRC_RADIO ||
            cur == AUDIO_SRC_BT_CALL);
}

static void alarm_prompt_start(const alarm_tone_spec_t *spec, uint8_t rule_id)
{
    const char *path = alarm_tone_id_to_path(spec->wav_id);
    bool want_mixer = alarm_prompt_main_active();

    if (path == NULL) {
        hcn_log_warn("tone wav %u not packed, rule %u skipped", spec->wav_id, rule_id);
        return;
    }

    if (s_prompt_rule == rule_id && want_mixer == s_prompt_mixer) {
        /* 同规则同路由重发(播放链丢失恢复): 混音通道数据仍在喂, 跳过重启;
         * 抢占通道仅当上次播放已实际结束(seen_active 且已停)才重发,
         * 排队等待期跳过, 防重复入队 */
        if (s_prompt_mixer)
            return;
        if (!s_prompt_seen_active || audio_manage_tone_playing())
            return;
    } else if (s_prompt_rule != 0xFFu) {
        /* 路由迁移: 停旧路由发声(换规则/换通道) */
        if (s_prompt_mixer)
            audio_mixer_tone_stop();
        else
            audio_manage_tone_stop();
    }

    if (want_mixer) {
        if (audio_mixer_tone_play(path, (int)spec->loops, spec->max_ms) < 0) {
            hcn_log_error("prompt mixer play fail, rule %u", rule_id);
            return;
        }
        s_prompt_mixer = true;
        hcn_log_info("prompt start rule=%u wav=%u (mixer, loops=%u max_ms=%u)",
                     rule_id, spec->wav_id, spec->loops, spec->max_ms);
    } else {
        audio_tone_req_t req = {0};
        req.path       = path;
        req.loops      = spec->loops;
        req.max_ms     = spec->max_ms;
        req.preemptible = 1;    /* 无主源回退: 媒体/通话起播可抢占, 之后迁混音通道 */
        if (audio_manage_tone_play(&req) < 0) {
            hcn_log_error("prompt tone play req fail, rule %u", rule_id);
            return;
        }
        s_prompt_mixer = false;
        hcn_log_info("prompt start rule=%u wav=%u (fallback, loops=%u max_ms=%u)",
                     rule_id, spec->wav_id, spec->loops, spec->max_ms);
    }
    s_prompt_rule = rule_id;
    s_prompt_seen_active = false;
}

static void alarm_prompt_stop(uint8_t rule_id)
{
    if (s_prompt_rule != rule_id)
        return;                 /* 非当前提示音(已被换顶停止), 无操作 */
    if (s_prompt_mixer)
        audio_mixer_tone_stop();
    else
        audio_manage_tone_stop();
    s_prompt_rule = 0xFFu;
    s_prompt_seen_active = false;
}

/* 车辆提示音可闻查询: alarm_manage 提示音域仲裁据此检测"已下发 start 但
 * 播放链丢失"并重发(自动迁移路由). 判定:
 *   规则不符 → 假(已换规则); 混音路由 → 主源仍在且混音器数据在播;
 *   抢占通道 → tone_playing 即真; 已排队未起播(pending)也报真,
 *   给播放线程启动留时间, 防重发重复入队. */
static bool alarm_prompt_active(uint8_t rule_id)
{
    if (s_prompt_rule != rule_id)
        return false;
    if (s_prompt_mixer)
        return alarm_prompt_main_active() && audio_mixer_tone_active();
    if (audio_manage_tone_playing()) {
        s_prompt_seen_active = true;
        return true;
    }
    return !s_prompt_seen_active;   /* pending 期视为可闻(冻结计时), 起播后转真 */
}

/* 蜂鸣 sink: alarm_manage 已做两域单通道仲裁(换顶时同拍先 stop 后 play),
 * 交替音(click/clack)的选用已在 alarm_manage 内完成, 本层只按 spec.wav_id 播. */
static void alarm_tone_sink(const alarm_tone_spec_t *spec, alarm_prio_e prio,
                            uint8_t rule_id, bool start, bool is_prompt)
{
    const char *path;

    (void)prio;

    if (is_prompt) {
        if (start)
            alarm_prompt_start(spec, rule_id);
        else
            alarm_prompt_stop(rule_id);
        return;
    }

    if (!start) {
        audio_manage_tone_stop();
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
    s.prompt_active = alarm_prompt_active;
    alarm_manage_register_sinks(&s);
    hcn_log_info("alarm tone adapter registered");
}

#endif /* HCN_ALARM_MANAGE_ENABLE && HCN_AUDIO_MANAGE_ENABLE */
