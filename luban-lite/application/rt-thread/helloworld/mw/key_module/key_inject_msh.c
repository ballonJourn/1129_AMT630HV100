/* msh 命令 hmi_key：串口里模拟按键，验证界面逻辑用。
 *   hmi_key down        下一页 / 下一项
 *   hmi_key set         确认
 *   hmi_key down 3      连按 3 次（每次间隔 KEY_INJECT_GAP_MS）
 * 事件走 send_key_event()，和 gpio / adc / can 三种按键来源完全同一条路径；
 * 开机自检结束前按键会被 button_manager 忽略，命令会照常返回。 */
#include <rtthread.h>
#include <rtdevice.h>
#include <stdlib.h>
#include "key_common.h"
#include "key_inject.h"

/* 界面每 50ms 轮询一次按键，处理前再来的事件会被丢掉，所以连按要留间隔 */
#define KEY_INJECT_GAP_MS   120
#define KEY_INJECT_MAX_REP  20

static void hmi_key_cmd(int argc, char **argv)
{
    uint8_t event = 0;
    int count = 1, i;

    if (argc < 2) {
        rt_kprintf("%s\n", key_inject_usage());
        return;
    }
    if (key_inject_parse(argv[1], &event) != 0) {
        rt_kprintf("unknown key '%s'\n%s\n", argv[1], key_inject_usage());
        return;
    }
    if (argc >= 3) {
        count = atoi(argv[2]);
        if (count < 1 || count > KEY_INJECT_MAX_REP) {
            rt_kprintf("count %s out of range [1, %d]\n", argv[2], KEY_INJECT_MAX_REP);
            return;
        }
    }
    for (i = 0; i < count; i++) {
        send_key_event(event);
        if (i + 1 < count)
            rt_thread_mdelay(KEY_INJECT_GAP_MS);
    }
    rt_kprintf("hmi_key: %s x%d -> event 0x%02X\n", argv[1], count, event);
}
MSH_CMD_EXPORT_ALIAS(hmi_key_cmd, hmi_key, simulate a key press: hmi_key <up|down|set|back|home|setl|backl> [count]);
