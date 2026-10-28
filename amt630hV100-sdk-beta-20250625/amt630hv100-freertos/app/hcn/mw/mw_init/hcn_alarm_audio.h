/**
*
* @file hcn_alarm_audio.h
*
* @brief 报警蜂鸣 sink 适配层 —— alarm_manage 与 audio_manage 的桥接:
*        alarm_tone_spec_t(wav_id) 转为 audio_manage 提示音接口,
*        wav_id -> RomFS 路径映射表集中在本模块(新增 WAV 资源只改映射表
*        + rom.bin 重打包).
*
* @ingroup PackageName
* (note: this needs exactly one @defgroup somewhere)
*
* @date	2026/09/23
* @author och
*
*/
#ifndef __HCN_ALARM_AUDIO_H__
#define __HCN_ALARM_AUDIO_H__

#include "config/hcn_config.h"

#if defined(HCN_ALARM_MANAGE_ENABLE) && defined(HCN_AUDIO_MANAGE_ENABLE)

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief  注册蜂鸣 sink 到 alarm_manage(emit_prompt/emit_lamp 留空,
 *         由 alarm_manage 静默丢弃). 须在 alarm_manage_init 与
 *         audio_manage_init 之后调用, 由 hcn_mw_init() 调用.
 */
void alarm_tone_adapter_register(void);

/**
 * @brief  wav_id -> RomFS 路径; 无该资源返回 NULL(UI 按键音等外部调用方使用)
 */
const char *alarm_tone_id_to_path(uint16_t wav_id);

#ifdef __cplusplus
}
#endif

#endif /* HCN_ALARM_MANAGE_ENABLE && HCN_AUDIO_MANAGE_ENABLE */

#endif /* __HCN_ALARM_AUDIO_H__ */