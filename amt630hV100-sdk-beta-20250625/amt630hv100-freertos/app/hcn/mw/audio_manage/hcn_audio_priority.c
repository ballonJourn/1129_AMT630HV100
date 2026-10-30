/**
 *******************************************************************************
 * @file    hcn_audio_priority.c
 * @brief   音源优先级管理实现(策略表源:《音源优先级(更新版).xlsx》)
 * @author  och
 *
 * 策略与执行解耦:本文件只做策略判定(audio_priority_check)与多媒体
 * 互切调度(audio_priority_multimedia_switch),实际的停旧源/起新源/
 * 功放/mux/ES7243E 时序全部在 hcn_audio_manage.c。
 * 优先级矩阵见 hcn_audio_priority.h 文件头。
 *******************************************************************************
 */
#include "audio_manage/hcn_audio_priority.h"

#if defined(HCN_AUDIO_MANAGE_ENABLE)

#include "log/hcn_log.h"
#include "FreeRTOS.h"
#include "task.h"
#include "carlink_cb/hcn_carlink_cb.h"

/**
 * @brief  查询目的音源相对当前活跃源的处理策略
 * @note   当前版本实现矩阵中与"多媒体"相关的行/列(本任务范围):
 *          多媒体×多媒体 = 后输入优先(SWITCH)
 *          蓝牙电话进行中 = 多媒体/报警忽略(IGNORE)
 *          报警进行中     = 多媒体忽略(IGNORE)
 *          多媒体进行中   = 报警/蓝牙电话抢占(SWITCH,由 start 停旧起新)
 *         其余(混音/暂停恢复/结束后开启)待后续版本扩展。
 */
audio_priority_result_e audio_priority_check(audio_src_e incoming)
{
    audio_src_e cur = audio_manage_get_active_src();
    bool cur_mm = (cur == AUDIO_SRC_BT_MUSIC) || (cur == AUDIO_SRC_RADIO);
    bool in_mm  = (incoming == AUDIO_SRC_BT_MUSIC) ||
                  (incoming == AUDIO_SRC_RADIO);

    if (cur == AUDIO_SRC_NONE) {
        return AUDIO_PRIORITY_SWITCH;
    }

    /* 同源重入(格式变化重配,如蓝牙音乐 44.1k/48k):放行,
     * 由 am_start_locked 停旧起新完成格式重配 */
    if (cur == incoming) {
        return AUDIO_PRIORITY_SWITCH;
    }

    /* 多媒体 × 多媒体:后输入优先(FM↔蓝牙音乐互打,后起者赢) */
    if (cur_mm && in_mm) {
        return AUDIO_PRIORITY_SWITCH;
    }

    /* 蓝牙电话进行中:多媒体/报警一律忽略(矩阵"蓝牙电话"列;
     * "多媒体暂停,电话结束后恢复""电话结束后开启报警"等延迟动作待扩展) */
    if (cur == AUDIO_SRC_BT_CALL) {
        return AUDIO_PRIORITY_IGNORE;
    }

    if (cur == AUDIO_SRC_ALARM) {
        /* [CARBACK] 按键音占位(静默回退,可抢占): 媒体/通话请求直接让位切换 */
        if (audio_manage_tone_preemptible() &&
            (incoming == AUDIO_SRC_BT_MUSIC || incoming == AUDIO_SRC_RADIO ||
             incoming == AUDIO_SRC_BT_CALL))
            return AUDIO_PRIORITY_SWITCH;
        /* 真报警进行中: 多媒体忽略(报警压多媒体); 蓝牙电话保持 */
        return AUDIO_PRIORITY_IGNORE;
    }

    /* 多媒体进行中:报警提示音抢占("多媒体音频静音")/蓝牙电话抢占
     * ("多媒体暂停")——均由 audio_manage_start 停旧起新完成 */
    return AUDIO_PRIORITY_SWITCH;
}

/**
 * @brief  多媒体音源互切(后入者优先):FM↔蓝牙音乐
 * @note   调用方:蓝牙音乐起播回调(am_bt_play_state_cb)、UI/CLI 切源。
 *         audio_manage_start 内部:停旧源(收音会释放上行并回 mux 到 MIC)
 *         → 打开新源(下行设备+功放,收音另含采集环回)。
 */
int audio_priority_multimedia_switch(audio_src_e src, const audio_format_t *fmt)
{
    if ((src != AUDIO_SRC_BT_MUSIC) && (src != AUDIO_SRC_RADIO)) {
        hcn_log_warn("multimedia switch: src=%d not multimedia", src);
        return -1;
    }

    if (audio_priority_check(src) != AUDIO_PRIORITY_SWITCH) {
        hcn_log_warn("multimedia switch ignored by priority (incoming=%d active=%d)",
                     src, audio_manage_get_active_src());
        return -2;
    }

    return audio_manage_start(src, fmt);
}

/* ---------- 报警结束后恢复被抢占的多媒体(矩阵"结束后恢复") ---------- */
static audio_src_e     s_resume_src = AUDIO_SRC_NONE;
static audio_format_t  s_resume_fmt;
static volatile int    s_resume_valid;
static volatile TickType_t s_resume_request_tick;  /* 最近一次报警抢占时刻 */
#define AMX_RESUME_QUIET_MS   2000u   /* 报警通道静默该时长才恢复(防连续短报警乒乓) */

void audio_priority_save_for_resume(audio_src_e victim, const audio_format_t *fmt)
{
    if (victim != AUDIO_SRC_BT_MUSIC && victim != AUDIO_SRC_RADIO)
        return;
    s_resume_src = victim;
    if (fmt)
        s_resume_fmt = *fmt;
    s_resume_valid = 1;
    s_resume_request_tick = xTaskGetTickCount();   /* 静默期计时起点 */
    hcn_log_info("priority: src=%d saved for resume after alarm", victim);
}

/* 是否有待恢复记录(供轮询触发点判断, 避免无谓调用) */
int audio_priority_resume_pending(void)
{
    return s_resume_valid;
}

int audio_priority_resume_if_pending(void)
{
    audio_src_e src;
    audio_format_t fmt;

    if (!s_resume_valid)
        return -1;
    /* 静默期未到: 最近一次报警抢占太近(连续短报警, 如转向灯每秒一次),
     * 此时报警条件大概率仍活跃, 恢复会立刻被再次抢占形成乒乓 */
    if ((uint32_t)(xTaskGetTickCount() - s_resume_request_tick) < AMX_RESUME_QUIET_MS)
        return -4;
    src = s_resume_src;
    fmt = s_resume_fmt;
    s_resume_valid = 0;

    /* 报警期间/结束后被其它源(电话等)占用: 放弃恢复 */
    if (audio_manage_get_active_src() != AUDIO_SRC_NONE) {
        hcn_log_warn("priority: resume dropped (active=%d)",
                     audio_manage_get_active_src());
        return -2;
    }

    hcn_log_info("priority: resume src=%d after alarm", src);
    if (audio_manage_start(src, &fmt) != 0)
        return -3;
    if (src == AUDIO_SRC_BT_MUSIC) {
        /* 抢占时已 AT+PAUSE 手机, 恢复需显式播放 */
        hcn_send_music_cmd(BT_MUSIC_CMD_PLAY);
    }
    return 0;
}

#endif /* HCN_AUDIO_MANAGE_ENABLE */
