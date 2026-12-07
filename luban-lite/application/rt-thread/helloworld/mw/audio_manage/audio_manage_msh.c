/* msh 命令:串口里直接验证声音,不用等 CAN 信号 / 按键。
 *   hmi_tone <1..10> [nav|phone|media]  播提示音(10 = 按键音,1 = 600Hz 一声,8 = 600Hz 3 遍,3 = 长鸣);
 *                         不带通路 = 本地提示音(跟媒体音量),带通路 = 用那一路的音量,可以听出三路各自的大小
 *   hmi_tone stop         停止        hmi_tone  列出所有 ID
 *   hmi_vol               查看三路音量
 *   hmi_vol <0..10>       三路一起设(0 = 静音)
 *   hmi_vol nav|phone|media <0..10>  只设一路,并用那一路的音量响一声示例音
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

static int parse_ch(const char *s)
{
    if (!strcmp(s, "nav"))   return AUDIO_CH_NAV;
    if (!strcmp(s, "phone")) return AUDIO_CH_PHONE;
    if (!strcmp(s, "media")) return AUDIO_CH_MEDIA;
    return -1;
}

static void hmi_tone_cmd(int argc, char **argv)
{
    if (argc >= 2 && !strcmp(argv[1], "stop")) {
        audio_manage_tone_stop();
        rt_kprintf("hmi_tone: stop\n");
        return;
    }
    if (argc >= 2) {
        int id = atoi(argv[1]);
        int ch = argc >= 3 ? parse_ch(argv[2]) : -1;
        if (id >= (int)AUDIO_TONE_600_1 && id <= (int)AUDIO_TONE_BTN_CHIME && (argc < 3 || ch >= 0)) {
            int r = ch >= 0 ? audio_manage_tone_src((uint16_t)id, (uint8_t)(AUDIO_SRC_NAV + ch)) : audio_manage_tone((uint16_t)id);
            audio_ch_e use = ch >= 0 ? (audio_ch_e)ch : AUDIO_TONE_FOLLOWS_CH;
            rt_kprintf("hmi_tone: %d (%s) -> %s, volume %s %d/%d\n", id, k_names[id],
                       r == 0 ? "queued" : "failed(audio not ready?)", audio_volume_ch_name(use), audio_volume_get_ch(use), AUDIO_VOL_MAX);
            return;
        }
    }
    rt_kprintf("usage: hmi_tone <id|stop> [nav|phone|media]   (default: follows media volume)\n");
    for (int i = (int)AUDIO_TONE_600_1; i <= (int)AUDIO_TONE_BTN_CHIME; i++)
        rt_kprintf("  %2d  %s\n", i, k_names[i]);
}
MSH_CMD_EXPORT_ALIAS(hmi_tone_cmd, hmi_tone, play a tone: hmi_tone <1..10|stop> [nav|phone|media]);

static void hmi_vol_show(void)
{
    rt_kprintf("hmi_vol: nav %d, phone %d, media %d (of %d)%s\n",
               audio_volume_get_ch(AUDIO_CH_NAV), audio_volume_get_ch(AUDIO_CH_PHONE), audio_volume_get_ch(AUDIO_CH_MEDIA),
               AUDIO_VOL_MAX, audio_manage_ready() ? "" : "  [audio not ready]");
}

static void hmi_vol_cmd(int argc, char **argv)
{
    if (argc == 2) {                                   /* hmi_vol <n>:三路一起 */
        if (audio_volume_set_all(atoi(argv[1])) != 0) { rt_kprintf("hmi_vol: out of range [0, %d]\n", AUDIO_VOL_MAX); return; }
    } else if (argc >= 3) {                            /* hmi_vol <nav|phone|media> <n> */
        int ch = parse_ch(argv[1]);
        if (ch < 0) { rt_kprintf("usage: hmi_vol [nav|phone|media] [0..%d]\n", AUDIO_VOL_MAX); return; }
        if (audio_volume_set_ch((audio_ch_e)ch, atoi(argv[2])) != 0) { rt_kprintf("hmi_vol: out of range [0, %d]\n", AUDIO_VOL_MAX); return; }
        audio_manage_volume_preview((audio_ch_e)ch);
    }
    hmi_vol_show();
}
MSH_CMD_EXPORT_ALIAS(hmi_vol_cmd, hmi_vol, show / set volume: hmi_vol [nav|phone|media] [0..10]);

static void hmi_audio_log_cmd(int argc, char **argv)
{
    if (argc >= 2)
        audio_log_set_level(atoi(argv[1]));
    rt_kprintf("hmi_audio_log: level %d (0 = off, 1 = volume + alarm tones, 2 = everything incl. key chime / pcm)\n",
               audio_log_get_level());
}
MSH_CMD_EXPORT_ALIAS(hmi_audio_log_cmd, hmi_audio_log, audio serial log level: hmi_audio_log [0|1|2]);

#endif /* MW_AUDIO_ENABLE */
