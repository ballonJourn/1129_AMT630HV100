/*
 * bt_module_test.c — 经典蓝牙 MSH 测试命令 (第一阶段: 配对相关)
 *
 * 用法 (msh):
 *   bt_test                  同 bt_test status, 打印当前状态
 *   bt_test on               打开蓝牙 (AT#P1, 打开时自动恢复 BLE 胎压扫描)
 *   bt_test off              关闭蓝牙 (AT#P0)
 *   bt_test pair             进入配对模式 (AT#CA), 之后用手机搜索本机
 *   bt_test pair_exit        退出配对模式 (AT#CB)
 *   bt_test clear [idx]      清除全部配对记录 / 指定索引 (AT#CV[idx])
 *   bt_test connect [t]      HFP 连接: t 省略=最后配对设备, 或索引/12位地址 (AT#CC)
 *   bt_test disconnect       断开当前 HFP/A2DP 连接 (AT#CD)
 *   bt_test name [xxx]       查询/设置本机蓝牙名 (AT#MM[xxx])
 *   bt_test pin [xxxx]       查询/设置配对 PIN (AT#MN[xxxx])
 *   bt_test calllog          同步并打印手机通话记录 (AT#PK)
 *   bt_test pb               打印已同步的电话簿条目
 *
 * 状态由 rx 线程异步解析, 命令下发后最多等 1s 再打印, 让 II/IJ/P 等
 * 指示先被处理。
 */

#include <rtthread.h>
#include <stdlib.h>

#include "dev_config.h"

#if MW_BT_MODULE_ENABLE

#include "bt_module.h"
#include "vehicle_param.h"

#define BT_TEST_SETTLE_MS           (1000)
#define BT_TEST_CALLLOG_TIMEOUT_MS  (5000)

static const char *bt_test_hfp_str(int state)
{
    static const char *const names[] = {
        "init", "idle", "connecting", "connected", "outgoing", "incoming", "active"
    };

    if ((state < 0) || (state >= (int)(sizeof(names) / sizeof(names[0]))))
        return "unknown";

    return names[state];
}

static const char *bt_test_a2dp_str(int state)
{
    static const char *const names[] = {
        "none", "idle", "connected", "streaming"
    };

    if ((state < 0) || (state >= (int)(sizeof(names) / sizeof(names[0]))))
        return "unknown";

    return names[state];
}

static void bt_test_dump_state(void)
{
    bt_module_state_t st;
    bt_call_info_t call;
    bt_music_info_t music;

    bt_module_get_state(&st);
    bt_module_get_call(&call);
    bt_module_get_music(&music);

    rt_kprintf("[BT-TEST] stack:%s powered:%s pairing:%s connected:%s\n",
               st.stack_up ? "up" : "down",
               st.powered ? "on" : "off",
               st.pairing ? "yes" : "no",
               st.connected ? "yes" : "no");
    rt_kprintf("[BT-TEST] local  name:%s addr:%s ble:%s\n",
               st.local_name, st.local_addr, st.local_ble_addr);
    rt_kprintf("[BT-TEST] local  ver:%s pin:%s\n", st.version, st.pin);
    rt_kprintf("[BT-TEST] remote name:%s addr:%s\n", st.remote_name, st.remote_addr);
    rt_kprintf("[BT-TEST] link   hfp:%s a2dp:%s mic_mute:%d signal:%d battery:%d\n",
               bt_test_hfp_str(st.hfp_state), bt_test_a2dp_str(st.a2dp_state),
               st.mic_muted, st.signal, st.battery);
    rt_kprintf("[BT-TEST] call   state:%s number:%s name:%s\n",
               bt_test_hfp_str(call.state), call.number, call.name);
    rt_kprintf("[BT-TEST] pb     entries:%d\n", bt_module_phonebook_count());
    rt_kprintf("[BT-TEST] cl     entries:%d\n", bt_module_calllog_count());
    rt_kprintf("[BT-TEST] music  play:%d title:%s artist:%s pos:%u/%u track:%u/%u vol:%u\n",
               music.play_state, music.title, music.artist,
               (unsigned)music.cur_sec, (unsigned)music.total_sec,
               (unsigned)music.track_index, (unsigned)music.track_total,
               (unsigned)music.volume);
}

/* 下发命令后等指示回来再打印状态 (开关/清除这类无即时指示的也要回显结果) */
static void bt_test_dump_later(bool wait_calllog)
{
    int waited;

    if (wait_calllog) {
        /* 通话记录条数不定, 等到 "PE" 置 DONE 或超时再打印 */
        for (waited = 0; waited < BT_TEST_CALLLOG_TIMEOUT_MS; waited += 100) {
            if (vehicle_get_data(VEH_BT_CALLLOG_STATE) == BT_CALLLOG_STATE_DONE)
                break;
            rt_thread_mdelay(100);
        }
    } else {
        rt_thread_mdelay(BT_TEST_SETTLE_MS);
    }

    bt_test_dump_state();
}

static void bt_test_dump_calllog(void)
{
    bt_call_log_item_t item;
    int i;
    int count = bt_module_calllog_count();

    for (i = 0; i < count; i++) {
        if (!bt_module_calllog_get(i, &item))
            continue;
        rt_kprintf("[BT-TEST] cl[%d] type:%d number:%s name:%s time:%s\n",
                   i, item.type, item.number, item.name, item.datetime);
    }
}

static void bt_test_dump_phonebook(void)
{
    bt_phonebook_item_t item;
    int i;
    int count = bt_module_phonebook_count();

    for (i = 0; i < count; i++) {
        if (!bt_module_phonebook_get(i, &item))
            continue;
        rt_kprintf("[BT-TEST] pb[%d] number:%s name:%s\n",
                   i, item.number, item.name);
    }
}

static void bt_test_usage(void)
{
    rt_kprintf("Usage: bt_test <status|on|off|pair|pair_exit|clear [idx]|"
               "connect [idx|addr]|disconnect|name [xxx]|pin [xxxx]|"
               "calllog|pb>\n");
}

static int bt_test(int argc, char **argv)
{
    const char *sub = (argc >= 2) ? argv[1] : "status";
    int ret;
    int dump_cl = 0;

    rt_kprintf("\n===== Bluetooth Classic Test =====\n");

    if (rt_strcmp(sub, "status") == 0) {
        bt_test_dump_state();
        goto done;
    }

    if (rt_strcmp(sub, "on") == 0) {
        ret = bt_module_set_switch(true);
        rt_kprintf("[BT-TEST] power on  -> %s\n", ret ? "FAILED" : "sent");
    } else if (rt_strcmp(sub, "off") == 0) {
        ret = bt_module_set_switch(false);
        rt_kprintf("[BT-TEST] power off -> %s\n", ret ? "FAILED" : "sent");
    } else if (rt_strcmp(sub, "pair") == 0) {
        ret = bt_module_enter_pairing();
        rt_kprintf("[BT-TEST] enter pairing -> %s (用手机蓝牙搜索本机)\n",
                   ret ? "FAILED" : "sent");
    } else if (rt_strcmp(sub, "pair_exit") == 0) {
        ret = bt_module_exit_pairing();
        rt_kprintf("[BT-TEST] exit pairing -> %s\n", ret ? "FAILED" : "sent");
    } else if (rt_strcmp(sub, "clear") == 0) {
        int index = (argc >= 3) ? atoi(argv[2]) : 0;

        ret = bt_module_clear_pairlist(index);
        rt_kprintf("[BT-TEST] clear %s -> %s\n",
                   index > 0 ? "index record" : "all pair records",
                   ret ? "FAILED" : "sent");
    } else if (rt_strcmp(sub, "connect") == 0) {
        const char *target = (argc >= 3) ? argv[2] : RT_NULL;

        ret = bt_module_hfp_connect(target);
        rt_kprintf("[BT-TEST] hfp connect %s -> %s\n",
                   target ? target : "(last paired)", ret ? "FAILED" : "sent");
    } else if (rt_strcmp(sub, "disconnect") == 0) {
        ret = bt_module_hfp_disconnect();
        rt_kprintf("[BT-TEST] hfp disconnect -> %s\n", ret ? "FAILED" : "sent");
    } else if (rt_strcmp(sub, "name") == 0) {
        char cmd[48];

        rt_snprintf(cmd, sizeof(cmd), "AT#MM%s\r\n",
                    (argc >= 3) ? argv[2] : "");

        ret = (bt_module_send_at_cmd(cmd) == RT_EOK) ? 0 : -1;
        rt_kprintf("[BT-TEST] %s local name -> %s\n",
                   (argc >= 3) ? "set" : "get", ret ? "FAILED" : "sent");
    } else if (rt_strcmp(sub, "pin") == 0) {
        char cmd[32];

        rt_snprintf(cmd, sizeof(cmd), "AT#MN%s\r\n",
                    (argc >= 3) ? argv[2] : "");

        ret = (bt_module_send_at_cmd(cmd) == RT_EOK) ? 0 : -1;
        rt_kprintf("[BT-TEST] %s pin -> %s\n",
                   (argc >= 3) ? "set" : "get", ret ? "FAILED" : "sent");
    } else if (rt_strcmp(sub, "calllog") == 0) {
        ret = bt_module_calllog_sync();
        rt_kprintf("[BT-TEST] call log sync -> %s\n", ret ? "FAILED" : "sent");
        dump_cl = 1;
    } else if (rt_strcmp(sub, "pb") == 0) {
        bt_test_dump_phonebook();
        goto done;
    } else {
        bt_test_usage();
        goto done;
    }

    bt_test_dump_later(dump_cl);
    if (dump_cl)
        bt_test_dump_calllog();

done:
    rt_kprintf("===================================\n\n");

    return 0;
}
MSH_CMD_EXPORT(bt_test, Bluetooth classic test (pair/power/connect));

/* ---------------- 临时测试: 上电自动进入配对模式 ---------------- */

/*
 * 机器上电后, 等蓝牙协议栈完全拉起(收到 "IS", 即 AT#P1 处理完成) 再自动执行
 * 一次 "bt_test pair", 等价于串口手敲该命令; 测试完把 BT_TEST_AUTO_PAIR 置 0.
 */
#define BT_TEST_AUTO_PAIR           1

#if BT_TEST_AUTO_PAIR
#define BT_AUTO_PAIR_THREAD_STACK   4096
#define BT_AUTO_PAIR_THREAD_PRIO    9       /* 高于 btStack(10)/bt_rx(11), 不依赖 fscbt_run 是否阻塞 */
#define BT_AUTO_PAIR_POLL_MS        500
#define BT_AUTO_PAIR_TIMEOUT_MS     (90 * 1000)     /* 等 wlan 上电+固件下载的余量 */
#define BT_AUTO_PAIR_SETTLE_MS      1000    /* "IS" 之后再给控制器一点稳定时间 */

/* 与 json_param_parse.c 相同的用法: msh 命令表由 FSymTab 段直接提供 */
extern int msh_exec(char *cmd, rt_size_t length);

static void bt_auto_pair_entry(void *parameter)
{
    char cmd[] = "bt_test pair";        ///< msh_exec 原地切分参数, 必须可写
    bt_module_state_t st;
    rt_int32_t waited = 0;

    (void)parameter;

    for (;;) {
        bt_module_get_state(&st);

        if (!st.powered) {
            rt_kprintf("[BT-TEST] auto pair: bt switch is off, skip\n");
            return;
        }

        if (st.stack_up)
            break;

        if (waited >= BT_AUTO_PAIR_TIMEOUT_MS) {
            rt_kprintf("[BT-TEST] auto pair: timeout, bt stack not up\n");
            return;
        }

        rt_thread_mdelay(BT_AUTO_PAIR_POLL_MS);
        waited += BT_AUTO_PAIR_POLL_MS;
    }

    rt_thread_mdelay(BT_AUTO_PAIR_SETTLE_MS);

    rt_kprintf("[BT-TEST] auto pair: bt stack up, exec \"%s\"\n", cmd);

    msh_exec(cmd, rt_strlen(cmd));
}

static int bt_auto_pair_init(void)
{
    rt_thread_t tid;

    tid = rt_thread_create("bt_auto_pair", bt_auto_pair_entry, RT_NULL,
                           BT_AUTO_PAIR_THREAD_STACK, BT_AUTO_PAIR_THREAD_PRIO, 10);
    if (tid == RT_NULL) {
        rt_kprintf("[BT-TEST] auto pair: create thread failed\n");
        return -1;
    }
    rt_thread_startup(tid);

    return 0;
}
INIT_APP_EXPORT(bt_auto_pair_init);
#endif /* BT_TEST_AUTO_PAIR */

#endif /* MW_BT_MODULE_ENABLE */
