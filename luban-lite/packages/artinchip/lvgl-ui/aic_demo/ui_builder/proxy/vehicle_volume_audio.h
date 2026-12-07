#ifndef VEHICLE_VOLUME_AUDIO_H
#define VEHICLE_VOLUME_AUDIO_H

/* vehicle_volume 的真实后端:接中间层 mw/audio_manage 的音量(sound0 的硬件音量)。
 * 导航 / 电话 / 媒体三路各自独立(audio_volume.h):现在只有本地提示音能发声,三路的声源还没有,
 * 但接口按「每路都有声源」做好了;调某一路会用那一路的音量响一声示例音。
 * 中间层没起来(audio_manage_ready() 为假)时仍是「不可用」,音量页显示 `--`。 */
void vehicle_volume_audio_register(void);

#endif
