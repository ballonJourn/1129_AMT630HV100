/**
 *******************************************************************************
 * @file    hcn_audio_mixer.h
 * @brief   提示音混音通道(时域线性混音 + Ducking + 软限幅)
 * @author  och
 *
 * 职责(《音源优先级与报警音频混音设计方案》第 5/6 章):
 *  - 车辆/按键提示音(car_button_chime 等)作为"叠加层"与主源
 *    (蓝牙音乐/FM 环回,44100Hz/16bit/2ch)同时输出,不打断主源——
 *    对应优先级矩阵的"混音播放"项;
 *  - 报警蜂鸣保持现有抢占通道(audio_manage AUDIO_SRC_ALARM),不经本模块;
 *  - 同一时刻只有一个提示音,新请求打断旧请求。
 *
 * 参数(设计方案 5.3 节,Q14 定点):
 *  Ducking -8dB(attack 10ms / release ~200ms),单声道提示音 -3dB 扩双声道,
 *  软限幅 knee=0.75FS(与 MIC 上行软限幅同款曲线)。
 *******************************************************************************
 */
#ifndef __HCN_AUDIO_MIXER_H__
#define __HCN_AUDIO_MIXER_H__

#include "config/hcn_config.h"

#if defined(HCN_AUDIO_MANAGE_ENABLE)

#include <stdint.h>

/**
 * @brief  播放提示音(异步,立即返回;同一时刻仅一个,新请求打断旧请求)
 * @param  path    RomFS WAV 路径(44100Hz/16bit/单声道),如 "audio/car_button_chime.wav"
 * @param  loops   播放次数;0 表示循环直到 audio_mixer_tone_stop
 * @param  max_ms 总时长上限(ms),0 表示不限
 * @return 0:已受理;<0:参数错误/未初始化
 */
int  audio_mixer_tone_play(const char *path, int loops, uint32_t max_ms);

/**
 * @brief  停止当前提示音(无提示音时无害)
 */
void audio_mixer_tone_stop(void);

/**
 * @brief  是否有提示音正在播放(含数据在播)
 * @return 1:播放中 0:空闲
 */
int  audio_mixer_tone_active(void);

/**
 * @brief  设置提示音混音补偿增益(Q14, 16384=1.0x)
 *         audio_manage 按用户音量 vs 固定音量格的衰减比值换算写入,
 *         使混音通道提示音(按键音/车辆提示音)响度不随用户音量漂移
 * @param  gain_q14 增益(建议钳位 [256, 32768], 即 0.016x~2.0x)
 */
void audio_mixer_set_tone_gain(uint32_t gain_q14);

/**
 * @brief  混音入口:主源写播放设备前调用,在立体声 16bit 帧上原位叠加
 *         提示音(单声道 -3dB 扩展)+ Ducking + 软限幅。
 *         非 44100Hz/2ch(如电话 8k)跳过不混(一期策略)。
 * @param  buf        主源帧缓冲(interleaved 16bit,可写)
 * @param  bytes      缓冲字节数
 * @param  samplerate 主源采样率(取 g_cur_fmt)
 * @param  channels   主源声道数
 */
void audio_mixer_mix_into(int16_t *buf, uint32_t bytes,
                         uint32_t samplerate, uint32_t channels);

/**
 * @brief  初始化(创建提示音供给任务)。由 audio_manage_init 末尾调用。
 * @return 0:成功 <0:失败(任务创建失败等)
 */
int  audio_mixer_init(void);

#endif /* HCN_AUDIO_MANAGE_ENABLE */
#endif /* __HCN_AUDIO_MIXER_H__ */
