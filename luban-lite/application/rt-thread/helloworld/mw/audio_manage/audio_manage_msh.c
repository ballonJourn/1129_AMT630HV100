/* msh 命令:串口里直接验证声音,不用等 CAN 信号 / 按键。
 *   hmi_tone <1..10>      播提示音(AUDIO_TONE_*;10 = 按键音,1 = 600Hz 一声,8 = 600Hz 3 遍,3 = 长鸣)
 *   hmi_tone stop         停止
 *   hmi_tone              列出所有 ID
 *   hmi_vol               查看音量
 *   hmi_vol <0..10>       设置音量(和音量设置页同一个音量,0 = 静音)
 *   hmi_audio_log [0|1|2] 串口日志级别:1 = 音量变化 + 报警音(默认),2 = 全部(含按键音、声卡开关)
 * 没声音时先看这里的输出,再看串口里有没有 "tone: cannot open" / "audio: device sound0 not found"。 */
#include <rtthread.h>
#include <rtdevice.h>
#include <stdlib.h>
#include <string.h>
#include "audio_manage.h"

#if MW_AUDIO_ENABLE

static const char *const k_names[] = {
    NULL, "600Hz 一声", "744Hz 6 遍", "长鸣(连续,要 stop)", "安全带(30s 上限)", "转向 click",
    "1.95Hz 6 遍", "600Hz 6 遍", "600Hz 3 遍", "转向 clack", "按键音",
};

static void hmi_tone_cmd(int argc, char **argv)
{
    if (argc >= 2 && !strcmp(argv[1], "stop")) {
        audio_manage_tone_stop();
        rt_kprintf("hmi_tone: stop\n");
        return;
    }
    if (argc >= 2) {
        int id = atoi(argv[1]);
        if (id >= (int)AUDIO_TONE_600_1 && id <= (int)AUDIO_TONE_BTN_CHIME) {
            int r = audio_manage_tone((uint16_t)id);
            rt_kprintf("hmi_tone: %d (%s) -> %s, volume %d/%d\n", id, k_names[id],
                       r == 0 ? "queued" : "failed(audio not ready?)", audio_volume_get(), AUDIO_VOL_MAX);
            return;
        }
    }
    rt_kprintf("usage: hmi_tone <id|stop>\n");
    for (int i = (int)AUDIO_TONE_600_1; i <= (int)AUDIO_TONE_BTN_CHIME; i++)
        rt_kprintf("  %2d  %s\n", i, k_names[i]);
}
MSH_CMD_EXPORT_ALIAS(hmi_tone_cmd, hmi_tone, play a tone: hmi_tone <1..10|stop>);

static void hmi_vol_cmd(int argc, char **argv)
{
    if (argc >= 2) {
        int v = atoi(argv[1]);
        if (audio_volume_set(v) != 0) {
            rt_kprintf("hmi_vol: %s out of range [0, %d]\n", argv[1], AUDIO_VOL_MAX);
            return;
        }
    }
    rt_kprintf("hmi_vol: level %d/%d (hardware %d%%)%s\n", audio_volume_get(), AUDIO_VOL_MAX,
               audio_volume_level_to_pct(audio_volume_get()), audio_manage_ready() ? "" : "  [audio not ready]");
}
MSH_CMD_EXPORT_ALIAS(hmi_vol_cmd, hmi_vol, show / set volume: hmi_vol [0..10]);

static void hmi_audio_log_cmd(int argc, char **argv)
{
    if (argc >= 2)
        audio_log_set_level(atoi(argv[1]));
    rt_kprintf("hmi_audio_log: level %d (0 = off, 1 = volume + alarm tones, 2 = everything incl. key chime / pcm)\n",
               audio_log_get_level());
}
MSH_CMD_EXPORT_ALIAS(hmi_audio_log_cmd, hmi_audio_log, audio serial log level: hmi_audio_log [0|1|2]);

#endif /* MW_AUDIO_ENABLE */
