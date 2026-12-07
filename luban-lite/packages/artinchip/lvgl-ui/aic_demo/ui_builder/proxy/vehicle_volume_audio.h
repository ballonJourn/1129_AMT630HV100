#ifndef VEHICLE_VOLUME_AUDIO_H
#define VEHICLE_VOLUME_AUDIO_H

/* vehicle_volume 的真实后端:接中间层 mw/audio_manage 的音量(sound0 的硬件音量)。
 * 导航 / 电话 / 媒体三路在没有蓝牙音频通路之前共用一个音量,三条滑块同步显示。
 * 中间层没起来(audio_manage_ready() 为假)时仍是「不可用」,音量页显示 `--`。 */
void vehicle_volume_audio_register(void);

#endif
