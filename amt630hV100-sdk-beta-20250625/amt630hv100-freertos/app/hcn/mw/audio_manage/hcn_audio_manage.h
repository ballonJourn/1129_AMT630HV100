/**
*
* @file hcn_audio_manage.h
*
* @brief 音频管理中间件:统一管控蓝牙音乐/通话下行(I2S1->AD82128B 功放)、
*        蓝牙通话上行 MIC 录音(ES7243E->I2S0->蓝牙)、收音环回采集
*        (收音 ES7243E->I2S0->环回写 I2S1->功放)、报警提示音 WAV 播放
*        (RomFS->I2S1->功放)。
*        上行链路 MIC/收音两颗 ES7243E 由 GPIO 硬件切换器选择,
*        优先级:通话 > 报警 > 音乐/收音(通话可打断收音)。
*
* @ingroup PackageName
* (note: this needs exactly one @defgroup somewhere)
*
* @date	2026/08/21
* @author och
*
*/
#ifndef __HCN_AUDIO_MANAGE_H__
#define __HCN_AUDIO_MANAGE_H__

#include <stdint.h>
#include <stdbool.h>
#include "config/hcn_config.h"

/* ========================================================================
 * 整个音频管理模块受 HCN_AUDIO_MANAGE_ENABLE 总开关控制。
 * 关闭时本头无任何类型/接口导出(类型与接口只在本模块内部及已受同一宏
 * 保护的调用方 hcn_mw_init 使用),对应实现文件 hcn_audio_manage.c 的
 * 全部函数体亦被同宏包裹为空,保证任意开关组合下均可编译。
 * ======================================================================== */
#if defined(HCN_AUDIO_MANAGE_ENABLE)

#ifdef __cplusplus
extern "C" {
#endif

///< 音频下行源(同一时刻只允许一条下行)
typedef enum {
    AUDIO_SRC_NONE = 0,     ///< 空闲
    AUDIO_SRC_BT_MUSIC,     ///< 蓝牙音乐下行(A2DP, 44100/48000, 2ch, I2S1),需 AUDIO_REPLAY
    AUDIO_SRC_BT_CALL,      ///< 蓝牙通话下行(HFP, 8000/16000, 1ch),含上行MIC(I2S0),需 AUDIO_REPLAY
    AUDIO_SRC_RADIO,        ///< 收音(ES7243E 采集->I2S0->环回写 I2S1->功放),需 AUDIO_REPLAY+AUDIO_RECORD
    AUDIO_SRC_ALARM,        ///< 报警/提示音 WAV 播放(RomFS->I2S1->功放),需 AUDIO_REPLAY
} audio_src_e;

///< 上行录音源(两颗 ES7243E 经 GPIO 硬件切换器共享 I2S0,同一时刻仅一路),仅 AUDIO_RECORD
typedef enum {
    UPLINK_SRC_NONE = 0,    ///< 空闲
    UPLINK_SRC_MIC,         ///< MIC 采集(蓝牙通话上行)
    UPLINK_SRC_RADIO,       ///< 收音采录(环回播放)
} audio_uplink_src_e;

///< 音频格式描述
typedef struct {
    uint32_t samplerate;    ///< 采样率 8000/16000/44100/48000
    uint16_t channels;      ///< 声道数 1 或 2
    uint16_t samplebits;     ///< 采样位数(固定 16)
} audio_format_t;

/**
 * @brief  音频管理模块初始化
 *         注册蓝牙 PCM 回调、初始化功放、切换器默认置 MIC 通道、
 *         创建提示音播放任务。
 *         由 hcn_mw_init() 调用。
 * @return 0:成功 -1:失败
 */
int  audio_manage_init(void);

/**
 * @brief  启动某下行源(配置 I2S1 播放并打开功放;收音源额外开 I2S0 环回采集)
 *         互斥:若已有其它源在播,先停旧源再起新源。
 *         优先级:通话 > 报警 > 音乐/收音(通话进行中收音/报警启动被拒绝)。
 * @param  src  音频源
 * @param  fmt  音频格式(采样率/声道/位深)
 * @return 0:成功 -1:失败
 */
int  audio_manage_start(audio_src_e src, const audio_format_t *fmt);

/**
 * @brief  停止某下行源(关闭 I2S1;收音源同时释放上行采集并把切换器恢复 MIC)
 * @return 0:成功 -1:失败
 */
int  audio_manage_stop(audio_src_e src);

/**
 * @brief  设置音量(AUDIO_REPLAY 关闭时本接口不导出)
 * @param  vol  0-40(2026-11-12 重刻度,0=静音;超界钳位)
 * @return 0:成功 -1:失败
 */
int  audio_manage_set_volume(uint8_t vol);

/**
 * @brief  静音/取消静音(AUDIO_REPLAY 关闭时本接口不导出)
 * @param  mute  1:静音 0:取消静音
 * @return 0:成功 -1:失败
 */
int  audio_manage_set_mute(int mute);

/**
 * @brief  分源响度 trim 在线标定(audio_manage.h 同版说明见 s_src_trim_db)。
 *         正值=该源偏响需多衰减, 负值=偏弱需增益, 单位 dB, FM 为 0 基准。
 *         设置后经异步应用任务立即生效; 定标后把值固化进 s_src_trim_db。
 * @param  src  audio_src_e(1=BT_MUSIC 2=BT_CALL 3=RADIO 4=ALARM)
 * @param  db   -24..24
 * @return 0:成功 -1:参数非法
 */
int  audio_manage_set_src_trim(int src, int db);

/**
 * @brief  查询当前分源 trim(dB)
 */
int  audio_manage_get_src_trim(int src);

/* ========================================================================
 * 提示音播放(报警蜂鸣 WAV, RomFS 内文件): 事件驱动, 经 AUDIO_SRC_ALARM
 * 下行源走标准 I2S+功放时序. 接口随总开关 HCN_AUDIO_MANAGE_ENABLE 导出,
 * 实现仅在 AUDIO_REPLAY 使能时编译(同 set_volume 等下行接口约定).
 * ======================================================================== */

/** 提示音播放请求(RomFS 内 WAV 文件); path 须指向静态存储区(字面量即可) */
typedef struct {
    const char *path;       ///< RomFS 内 wav 路径, 如 "audio/600hz_500ms_on_500ms_off.wav"
    uint8_t     loops;      ///< 0 = 循环直到 stop/max_ms 到; N = 播 N 遍
    uint32_t    max_ms;     ///< 单次请求播放时长上限(ms); 0 = 不限
    uint8_t     preemptible; ///< 1=占位提示音(按键音静默回退): 可被多媒体/通话抢占
} audio_tone_req_t;

/**
 * @brief  播放提示音(覆盖式: 新请求抢占当前播放与排队请求).
 *         非阻塞, 仅投递请求; 实际起播失败(文件缺失/通话占用)仅记日志.
 * @return 0:请求已受理 -1:参数非法/未初始化
 */
int  audio_manage_tone_play(const audio_tone_req_t *req);

/**
 * @brief  请求停止当前提示音(协作式, 最迟约一个 4096B 块≈50ms 生效);
 *         无播放进行时为空操作.
 * @return 0:成功
 */
int  audio_manage_tone_stop(void);

/**
 * @brief  提示音是否正在播放(含排队中), 调试用
 */
bool audio_manage_tone_playing(void);
bool audio_manage_tone_preemptible(void);   ///< 当前提示音是否为可抢占占位

/* ---- 音量标定覆盖(CLI audio volcal, 台架工具, RAM 不持久) ----
 * 逐格覆盖 PA 音量寄存器码, 万用表测 mV 凑曲线; 测完报回码值固化进
 * s_vol40_reg[]。实现仅 AUDIO_REPLAY 使能时编译。 */
int  audio_manage_volcal_set(uint8_t vol, uint8_t reg);   ///< 覆盖该格码值并切到该格 */
int  audio_manage_volcal_clear(uint8_t vol);              ///< 0xFF=清全部 */
void audio_manage_volcal_dump(char *buf, int buflen, int from, int to); ///< 分段输出: from..to(含), CLI 分 4 段(0-9/10-19/20-29/30-40) */
/**
 * @brief  获取当前活跃下行源
 * @return audio_src_e
 */
audio_src_e audio_manage_get_active_src(void);

/**
 * @brief  音量掉电记忆提交(周期调用,建议挂 common_io_thread)。
 *         audio_manage_set_volume 仅更新 RAM 并打脏标记,本接口在停调
 *         3s 后统一写入 usr_param,避免旋钮连拧高频擦写 flash。
 *         随 HCN_AUDIO_MANAGE_ENABLE 导出,无音量能力(关 AUDIO_REPLAY/
 *         NOR 参数)时为空操作。
 */
void audio_manage_param_poll(void);

/**
 * @brief  音量状态格式化(CLI "ad82128 dump" 附加打印)
 *         输出软件侧音量状态,与寄存器行(0x03=PA master vol)对照核对:
 *         "vol cur=<RAM音量> mute=<静音> src=<活跃源> dirty=<待持久化>
 *          stored=<usr_param存储值|n/a>"
 * @param  buf 输出缓冲,buflen 其长度
 */
void audio_manage_volume_dump(char *buf, int buflen);

/**
 * @brief  启动上行录音(ES7243E->I2S0),仅 AUDIO_RECORD 使能时可用。
 *         MIC 源:录音回调经 fscbt_push_mic_data 推给蓝牙通话;
 *         收音源:录音回调环回写 I2S1 播放设备(由 audio_manage_start
 *         (AUDIO_SRC_RADIO) 内部调用,外部一般无需直接指定)。
 *         若上行源发生变化,内部完成:切 ES7243E 实例 -> 切硬件 mux ->
 *         延时 HCN_AUDIO_MUX_SETTLE_MS 消抖 -> 重开录音设备。
 * @param  src  上行源(MIC/收音)
 * @param  fmt  上行音频格式(通话通常 8000/16000, 1ch, 16bit)
 * @return 0:成功 -1:失败
 */
int  audio_manage_uplink_start(audio_uplink_src_e src, const audio_format_t *fmt);

/**
 * @brief  停止上行录音并把切换器恢复默认 MIC 通道,仅 AUDIO_RECORD 使能时可用
 * @return 0:成功 -1:失败
 */
int  audio_manage_uplink_stop(void);


/**
 * @brief  查询/设置 MIC 上行数字增益(Q15 定点,运行时即时生效)。
 *         32768=1.0 倍,42598=1.3 倍;允许范围 3277(0.1)~131072(4.0);
 *         传 -1 只查询。增益 <=1.0 时软限幅自动旁路。CLI: audio micgain <0.1-4.0>
 * @return 当前增益 Q15 值;参数非法返回 -1
 */
int  audio_manage_mic_gain(int q15);

#ifdef __cplusplus
}
#endif //__cplusplus

#endif // HCN_AUDIO_MANAGE_ENABLE

#endif // __HCN_AUDIO_MANAGE_H__
