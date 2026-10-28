/**
 *******************************************************************************
 * @file    hcn_audio_priority.h
 * @brief   音源优先级管理(策略表源:《音源优先级(更新版).xlsx》)
 * @author  och
 *
 * 职责:集中管理音源启停策略(策略与执行解耦——执行在 hcn_audio_manage.c)。
 * 优先级矩阵(行=当前音源,列=目的音源):
 *                  | 多媒体(FM/本地/蓝牙音乐) | 蓝牙电话 | 车辆提示音 | 按键提示音 | 报警提示音 |
 * 多媒体           | 后输入优先              | 忽略     | 混音      | 混音      | 多媒体静音 |
 * 蓝牙电话         | 多媒体暂停,结束恢复     | /        | 混音      | 混音      | 电话优先   |
 * 车辆提示音       | 混音                   | 混音     | 同级      | 混音      | 报警后启动 |
 * 按键提示音       | 混音                   | 混音     | 混音      | /        | 按键静音   |
 * 报警提示音       | 多媒体静音,结束恢复     | 电话保持 | 静音,恢复 | 静音,恢复 | 报警优先   |
 *
 * 当前版本实现:多媒体 × 多媒体 = 后输入优先(FM↔蓝牙音乐互打);
 * 电话/报警进行中忽略多媒体;"暂停后恢复""混音""结束后开启"等延迟/叠加
 * 动作属后续版本(需恢复记录与混音通路)。
 *******************************************************************************
 */
#ifndef __HCN_AUDIO_PRIORITY_H__
#define __HCN_AUDIO_PRIORITY_H__

#include "config/hcn_config.h"

#if defined(HCN_AUDIO_MANAGE_ENABLE)

#include "audio_manage/hcn_audio_manage.h"
#include <stdbool.h>

typedef enum {
    AUDIO_PRIORITY_SWITCH = 0,   ///< 允许切换:后入优先/高优先级抢占(停旧起新)
    AUDIO_PRIORITY_IGNORE,       ///< 忽略:保持当前源,目的源不启动
} audio_priority_result_e;

/**
 * @brief  查询目的音源相对当前活跃源的处理策略(供 am_start_locked 判定)
 * @param  incoming 目的音源
 * @return AUDIO_PRIORITY_SWITCH:允许切换 / AUDIO_PRIORITY_IGNORE:忽略
 * @note   同源重复启动不经过本接口(由 am_start_locked 幂等保护先行处理)
 */
audio_priority_result_e audio_priority_check(audio_src_e incoming);

/**
 * @brief  多媒体音源互切(后入者优先):FM↔蓝牙音乐
 *         允许时内部完成"停旧源(含收音上行释放/mux 回 MIC)→起新源"。
 *         蓝牙音乐起播回调(am_bt_play_state_cb)与 UI 切源均走此接口。
 * @param  src 目的多媒体音源(仅 AUDIO_SRC_BT_MUSIC / AUDIO_SRC_RADIO)
 * @param  fmt 目的音源格式
 * @return 0:已切换;<0:被优先级忽略(-2)/参数错误(-1)
 */
int audio_priority_multimedia_switch(audio_src_e src, const audio_format_t *fmt);

/**
 * @brief  报警抢占多媒体时记录被抢占源(供结束后恢复)。仅多媒体有效。
 *         由 am_start_locked 在停旧源前调用(报警抢占场景)。
 */
void audio_priority_save_for_resume(audio_src_e victim, const audio_format_t *fmt);

/**
 * @brief  报警通道结束后恢复被抢占的多媒体源。
 *         条件:有记录且当前无活跃源(被其它源占用则放弃恢复);
 *         蓝牙音乐恢复时显式 AVRCP PLAY(抢占时已 AT+PAUSE)。
 *         由 am_tone_thread 在报警 stop 后调用(队列空时)。
 * @return 0:已恢复;<0:无记录/放弃/启动失败
 */
int  audio_priority_resume_if_pending(void);
int  audio_priority_resume_pending(void);   ///< 有待恢复记录(轮询触发用)

#endif /* HCN_AUDIO_MANAGE_ENABLE */
#endif /* __HCN_AUDIO_PRIORITY_H__ */
