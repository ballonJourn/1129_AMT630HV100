
/* 板子上 AIC_AUDIO_DRV 会 select RT_USING_AUDIO,dev_config.h 据此打开 MW_AUDIO_ENABLE;模拟器同样定义,走一模一样的开关路径
 * (KERNEL_RTTHREAD 不定义,所以 audio_manage.c 里 sound0 那段不编,用 pc_audio.c 的假声卡) */
#define RT_USING_AUDIO 1
