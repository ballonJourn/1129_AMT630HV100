#ifndef AUDIO_LOG_H
#define AUDIO_LOG_H

/* audio_manage 内部用的串口日志(printf,级别见 audio_tone.h 的 AUDIO_LOG_*)。 */
#include <stdio.h>

extern int g_audio_log_level;

#define AUDIO_LOG(lvl, fmt, ...) \
    do { if (g_audio_log_level >= (lvl)) printf("audio: " fmt "\n", ##__VA_ARGS__); } while (0)

#endif
