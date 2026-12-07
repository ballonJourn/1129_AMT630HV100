/* 最小的 RT-Thread 配置,只用来让 SDK 真实的 rtthread.h / rtdevice.h 能在主机上编过(test_audio_cfg.sh 用)。
 * 板子的实际配置由 scons 从 .config 生成;这里只放用到的开关。 */
#ifndef RT_CONFIG_H__
#define RT_CONFIG_H__
#define RT_NAME_MAX 16
#define RT_ALIGN_SIZE 8
#define RT_THREAD_PRIORITY_32
#define RT_THREAD_PRIORITY_MAX 32
#define RT_TICK_PER_SECOND 1000
#define RT_USING_DEVICE
#define RT_USING_SMALL_MEM
#define RT_USING_HEAP
#define RT_USING_MUTEX
#define RT_USING_SEMAPHORE
#define RT_USING_EVENT
#define RT_USING_MAILBOX
#define RT_USING_MESSAGEQUEUE
#define RT_USING_AUDIO
#define RT_USING_CONSOLE
#define RT_USING_FINSH
#define RT_USING_MSH
#define FINSH_USING_MSH
#define FINSH_USING_DESCRIPTION
#define RT_USING_DEVICE_IPC
#define ARCH_CPU_64BIT
#define RT_AUDIO_REPLAY_MP_BLOCK_SIZE 4096
#define RT_AUDIO_RECORD_PIPE_SIZE 2048
#define RT_AUDIO_REPLAY_MP_BLOCK_COUNT 2
#endif
