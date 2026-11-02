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
        /* 真报警进行中: 蓝牙电话优先抢占(矩阵"报警×电话"=电话优先; 通话
         * 结束后报警条件仍在则由 alarm_manage 重发); 多媒体忽略(报警压媒体) */
        if (incoming == AUDIO_SRC_BT_CALL)
            return AUDIO_PRIORITY_SWITCH;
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
        /* 真报警进行中被拒: 按矩阵"多媒体静音, 报警提示音结束后恢复/启动",
         * 记录待启动源, 报警通道结束后由 param_poll 恢复路径统一起播
         * (此前直接丢弃, 若 UI 与 A2DP 回调两次请求都落在报警窗口内,
         * 媒体再也不会启动——run_dev 2026-11-02 实锤: 手机在播、本机无声)。
         * 蓝牙电话进行中的忽略不记录(矩阵: 通话中媒体请求直接丢弃) */
        if (audio_manage_get_active_src() == AUDIO_SRC_ALARM) {
            audio_priority_save_for_resume(src, fmt);
        }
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
    audio_src_e cur = audio_manage_get_active_src();
    audio_src_e src;
    audio_format_t fmt;

    if (!s_resume_valid)
        return -1;

    /* 压制链上的源仍活跃(蓝牙电话/报警): 保持记录等待其结束, 不清记录。
     * 本接口由 param_poll 周期调用, 原实现先清记录再查占用, 通话/长报警
     * 期间记录即被"占用放弃"误丢, 结束后多媒体无法恢复 */
    if (cur == AUDIO_SRC_BT_CALL || cur == AUDIO_SRC_ALARM)
        return -2;

    /* 静默期未到: 距最近一次报警抢占/通话结束太近(连续短报警, 如转向灯
     * 每秒一次), 报警条件大概率仍活跃, 恢复会立刻被再次抢占形成乒乓 */
    if ((uint32_t)(xTaskGetTickCount() - s_resume_request_tick) < AMX_RESUME_QUIET_MS)
        return -3;

    src = s_resume_src;
    fmt = s_resume_fmt;
    s_resume_valid = 0;

    /* 空闲期被其它多媒体占用(UI 在此间隙切了源): 放弃恢复 */
    if (cur != AUDIO_SRC_NONE) {
        hcn_log_warn("priority: resume dropped (active=%d)", cur);
        return -4;
    }

    hcn_log_info("priority: resume src=%d after alarm", src);
    if (audio_manage_start(src, &fmt) != 0)
        return -5;
    if (src == AUDIO_SRC_BT_MUSIC) {
        /* 抢占时已 AT+PAUSE 手机, 恢复需显式播放 */
        hcn_send_music_cmd(BT_MUSIC_CMD_PLAY);
    }
    return 0;
}

void audio_priority_resume_rearm(void)
{
    /* 蓝牙电话结束: 刷新恢复静默期计时起点(记录保持不清)。
     * 通话结束时报警条件可能仍在: alarm_manage 会在下拍(<=100ms)重发
     * 报警并再次抢占(刷新记录), 2s 无新抢占后由 param_poll 恢复多媒体——
     * 避免"音乐恢复闪现一瞬又被报警打断"+手机 PLAY/PAUSE 抖动 */
    if (s_resume_valid) {
        s_resume_request_tick = xTaskGetTickCount();
        hcn_log_info("priority: call end, resume rearm (src=%d)", s_resume_src);
    }
}

void audio_priority_resume_postpone(void)
{
    /* 真报警新请求(audio_manage_tone_play 入口): 报警序列仍未结束,
     * 刷新恢复静默期计时起点。save_for_resume 仅在报警抢占"正在播放的"
     * 多媒体时打时间戳——连续短报警(转向灯)第一声后 active=NONE, 后续
     * 各声不再 save, 若不在此刷新, 2s 静默期自第一声起算, 期间误恢复
     * 多媒体又被下一声抢占, 形成每 ~2.8s 一轮的 PLAY/PAUSE 乒乓。 */
    if (s_resume_valid)
        s_resume_request_tick = xTaskGetTickCount();
}

#endif /* HCN_AUDIO_MANAGE_ENABLE */
