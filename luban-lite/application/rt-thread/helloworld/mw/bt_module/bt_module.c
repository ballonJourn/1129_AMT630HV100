/*
 * 蓝牙模块 (GOC BTstack / blueware)
 *
 * 预编译库 third/btstack/lib/libgoc_btstack.a 提供蓝牙协议栈主体, 应用侧的
 * 收发通过 bt_sw_cfg 里的两个 RT-Thread 消息队列完成:
 *
 *   tx_queue : 应用 -> blueware  (AT 指令,       "AT#xx\r\n")
 *   rx_queue : blueware -> 应用  (响应/指示,     "\r\nXX..\r\n")
 *
 * 队列每槽固定 AT_CMD_PAYLOAD_LEN(4096) 字节, 文本放在开头, 后面补 0,
 * 与栈内消费方(btstack_entry.c)的约定一致。
 *
 * 本文件负责:
 *   - 拉起 WiFi/蓝牙控制器与协议栈
 *   - rx 线程: 把指示交给 bt_module_parse.c 解析 (含 200ms 周期轮询)
 *   - 对外语义化 AT 指令封装 (bt_module.h)
 *
 * AT 指令集与指示码见供应商随库提供的《指令文档.md》; 个别描述与库内
 * 实际实现有出入时以库为准 (详见 bt_module_parse.c 文件头)。
 */

#include "dev_config.h"

#if MW_BT_MODULE_ENABLE

#include <rtthread.h>
#include <rtdevice.h>
#include <wlan_mgnt.h>
#include <aic_core.h>       /* aic_hal_clk.h 依赖其中的 u8/u32 等类型 */
#include <aic_hal_clk.h>
#include "aic_osal.h"
#include "dev_config.h"
#include "bt_module.h"
#include "bt_module_internal.h"
#include "mw_log.h"
#include "fscbt_interface.h"
#include "set_param.h"

///< BT/WiFi 模块供电开关脚(高有效, 低电平断电), 见 pinmux.c 的 BT_WIFI_PWR
///< 与 bsp/.../drv_sdmc.c::sys_pwr_init(); AIC_WIRELESS_PWR_GPIO(PD.3) 只是使能脚
#define MW_BT_WIFI_PWR_PIN  "PC.6"

/* aic8800 的 STA/AP 是同一颗芯片的两个虚拟接口(wlan0/wlan1, 见 rtconfig.h 的
 * RT_WLAN_DEVICE_STA_NAME/AP_NAME)。任一口做 set_mode 都会跑 aic8800_init()
 * -> wifi_if_sdio_init(), 蓝牙控制器(aicbt_init + BT 固件下载)正是在 WiFi
 * 驱动初始化里被拉起的, 所以必须先拉起 wlan, 否则 fscbt_init 拿到的控制器没上电。
 *
 * 这里用 AP 口(wlan1)而不是 STA 口: 蓝牙只需要芯片上电, 不需要 STA 功能;
 * 而亿连投屏也用 wlan1 AP。两边都是 AP 模式时, 亿连后来的 set_mode(wlan1, AP)
 * 会命中 "mode 相同" 的快路径, 不会 detach 已有的 AP netif/DHCP。 */
#define BT_WLAN_PWR_ON_DELAY_MS    4000    /* 等 aic8800 SDIO 上电稳定 */
#define BT_WLAN_UP_DELAY_MS        6000    /* 等 wlan 驱动 + BT 固件加载完成 */

#define BT_STACK_THREAD_NAME       "btStack_goc"
#define BT_STACK_THREAD_STACK      8192
#define BT_STACK_THREAD_PRIO       10
#define BT_STACK_THREAD_TICK       10

#define BT_RX_THREAD_NAME          "bt_rx"
#define BT_RX_THREAD_STACK         4096    /* 解析/日志需要比原来的 2048 余量 */
#define BT_RX_THREAD_PRIO          11
#define BT_RX_THREAD_TICK          10
#define BT_RX_POLL_PERIOD_MS       200     /* 电话簿同步状态机轮询周期 */

/* 蓝牙控制器挂在 uart2 上, 由 blueware 自己配置 uart, 这里只告诉它设备名 */
#define BT_UART_DEV_NAME           "uart2"

/* 协议特性掩码: 与库内默认值一致 (A2DP | AVRCP CT/TG | 0x400)
 * 0x20=A2DP, 0x80=AVRCP Controller, 0x100=AVRCP Target, 0x200=HID */
#define BT_PROFILE_MASK_DEFAULT    0x5A0u

/*
 * 两个 AT 队列的消息池合计 480KB(rx 100 条 + tx 20 条), 用 rt_mq_create()
 * 会从默认堆(heap_sys, 只有 1MB SRAM)里拿, 会把 SRAM 堆吃紧; 这里改用
 * rt_mq_init() 自带池, 池从 heap_psram_sw 申请。
 *
 * 槽大小按 rt_mq_init() 的算法算: (RT_ALIGN(msg_size) + 一个链表指针),
 * 与 rt_mq_create() 完全一致, 所以队列深度不变
 * (见 kernel/rt-thread/src/ipc.c 的 rt_mq_init/rt_mq_create)。
 */
#define BT_MQ_SLOT_SIZE  (RT_ALIGN(AT_CMD_PAYLOAD_LEN, RT_ALIGN_SIZE) + sizeof(void *))
#define BT_TX_POOL_SIZE  (BT_MQ_SLOT_SIZE * AT_CMD_TX_QUEUE_LEN)
#define BT_RX_POOL_SIZE  (BT_MQ_SLOT_SIZE * AT_CMD_RX_QUEUE_LEN)

/* 队列控制块留在 SRAM(访问频繁), 只有消息池放 PSRAM */
static struct rt_messagequeue tx_mq;
static struct rt_messagequeue rx_mq;

static rt_mq_t tx_queue = RT_NULL;
static rt_mq_t rx_queue = RT_NULL;

/* 逻辑开关状态: 由 bt_module_set_switch() 维护; 协议栈 init 后按持久化参数下发一次 */
static volatile int g_bt_powered = 1;

/*
 * bt_module_send_at_cmd() - 应用 -> blueware, 走 bt_sw_cfg.tx_queue。
 *
 * 把 "AT#xx\r\n" 按队列槽大小(AT_CMD_PAYLOAD_LEN)补齐后入队。栈自己会去取
 * (scooter_hfp_app.c 里的 AT-command 轮询定时器), 响应异步从 rx_queue 回来。
 */
rt_err_t bt_module_send_at_cmd(const char *atcmd)
{
    rt_err_t ret;
    char *buf;

    /* 协议栈还没拉起时队列为空, 直接返回, 避免上层抢跑导致空指针 */
    if (tx_queue == RT_NULL)
        return -RT_ERROR;

    buf = rt_malloc(AT_CMD_PAYLOAD_LEN);
    if (buf == RT_NULL) {
        mw_loge("bt send at cmd: out of memory\n");
        return -RT_ENOMEM;
    }

    rt_memset(buf, 0, AT_CMD_PAYLOAD_LEN);
    rt_strncpy(buf, atcmd, AT_CMD_PAYLOAD_LEN - 1);

    ret = rt_mq_send(tx_queue, buf, AT_CMD_PAYLOAD_LEN);
    rt_free(buf);

    if (ret != RT_EOK) {
        mw_loge("bt --> {%s} FAILED (tx_queue full, %d)\n", atcmd, (int)ret);
        return ret;
    }

    mw_logd("bt --> {%s}\n", atcmd);
    return RT_EOK;
}

/* 固定格式指令的发送包装: 成功返回 0, 失败返回 -1 */
static int send_at(const char *cmd)
{
    return (bt_module_send_at_cmd(cmd) == RT_EOK) ? 0 : -1;
}

/*
 * bt_rx_entry() - blueware -> 应用, 走 bt_sw_cfg.rx_queue。
 *
 * 收到一条指示就交给 bt_module_parse_urc() 解析; 接收超时 200ms, 用于
 * 轮询电话簿自动同步状态机 (连接后延迟 1.5s 发 AT#PB, 等 "PC" 结束)。
 */
static void bt_rx_entry(void *parameter)
{
    char *buf = rt_malloc(AT_CMD_PAYLOAD_LEN);

    (void)parameter;
    if (buf == RT_NULL) {
        rt_kprintf("bt rx: out of memory\n");
        return;
    }

    while (1) {
        rt_memset(buf, 0, AT_CMD_PAYLOAD_LEN);

        if (rt_mq_recv(rx_queue, buf, AT_CMD_PAYLOAD_LEN,
                       rt_tick_from_millisecond(BT_RX_POLL_PERIOD_MS)) == RT_EOK) {
            buf[AT_CMD_PAYLOAD_LEN - 1] = '\0';
            bt_module_parse_urc(buf);
        }

        bt_module_parse_poll();
    }
}

/* ---------------- 对外语义接口 ---------------- */

int bt_module_set_switch(bool on)
{
    int ret;
    int keep_scanning;

#if MW_BT_MODULE_HAS_CLASSIC
    g_bt_powered = on ? 1 : 0;
    bt_module_parse_set_powered(g_bt_powered);

    ret = send_at(on ? "AT#P1\r\n" : "AT#P0\r\n");
    keep_scanning = on;
#else
    /*
     * BLE-only 模组 (D40L): 经典蓝牙开关不能关断 BLE 控制器, 否则库的
     * ON_CLOSE_BT 会调用 scooter_ble_tpms_switch_scanner(0) 停掉胎压扫描.
     * 这里始终发 AT#P1, 保证 BLE 扫描常开; 开关只对经典功能有意义.
     */
    (void)on;
    g_bt_powered = 1;
    bt_module_parse_set_powered(1);

    ret = send_at("AT#P1\r\n");
    keep_scanning = 1;
#endif

#if MW_BT_TPMS_ENABLE
    /* 需要扫描时恢复 BLE 胎压扫描参数并启动 */
    if (keep_scanning) {
        bt_module_send_at_cmd("AT#LS5,64,64\r\n");
        bt_module_send_at_cmd("AT#LS61\r\n");
    }
#endif

    return ret;
}

int bt_module_get_switch(void)
{
    return g_bt_powered;
}

int bt_module_enter_pairing(void)
{
    return send_at("AT#CA\r\n");
}

int bt_module_exit_pairing(void)
{
    return send_at("AT#CB\r\n");
}

int bt_module_clear_pairlist(int index)
{
    char cmd[16];

    if (index > 0) {
        rt_snprintf(cmd, sizeof(cmd), "AT#CV%d\r\n", index);
        return send_at(cmd);
    }

    return send_at("AT#CV\r\n");
}

int bt_module_hfp_connect(const char *target)
{
    char cmd[32];

    if ((target == RT_NULL) || (target[0] == '\0'))
        return send_at("AT#CC\r\n");

    rt_snprintf(cmd, sizeof(cmd), "AT#CC%s\r\n", target);

    return send_at(cmd);
}

int bt_module_hfp_disconnect(void)
{
    return send_at("AT#CD\r\n");
}

int bt_module_call_answer(void)
{
    return send_at("AT#CE\r\n");
}

int bt_module_call_reject(void)
{
    return send_at("AT#CF\r\n");
}

int bt_module_call_hangup(void)
{
    return send_at("AT#CG\r\n");
}

int bt_module_call_redial(void)
{
    return send_at("AT#CH\r\n");
}

int bt_module_call_dial(const char *number)
{
    char cmd[48];

    if ((number == RT_NULL) || (number[0] == '\0'))
        return -1;

    rt_snprintf(cmd, sizeof(cmd), "AT#CW%s\r\n", number);

    return send_at(cmd);
}

int bt_module_call_dtmf(char key)
{
    char cmd[16];

    if (((key >= '0') && (key <= '9')) ||
        (key == '*') || (key == '#') ||
        ((key >= 'A') && (key <= 'D')) || ((key >= 'a') && (key <= 'd'))) {
        rt_snprintf(cmd, sizeof(cmd), "AT#CX%c\r\n", key);
        return send_at(cmd);
    }

    return -1;
}

int bt_module_call_mute_toggle(void)
{
    return send_at("AT#CM\r\n");
}

int bt_module_call_set_volume(uint8_t vol)
{
    char cmd[16];

    if (vol > 15)
        vol = 15;

    rt_snprintf(cmd, sizeof(cmd), "AT#CK%d\r\n", vol);

    return send_at(cmd);
}

int bt_module_call_set_mic_gain(uint8_t gain)
{
    char cmd[16];

    if (gain > 15)
        gain = 15;

    rt_snprintf(cmd, sizeof(cmd), "AT#CL%d\r\n", gain);

    return send_at(cmd);
}

int bt_module_music_toggle(void)
{
    return send_at("AT#MA\r\n");
}

int bt_module_music_play(void)
{
    return send_at("AT#MS\r\n");
}

int bt_module_music_pause(void)
{
    return send_at("AT#MB\r\n");
}

int bt_module_music_stop(void)
{
    return send_at("AT#MC\r\n");
}

int bt_module_music_prev(void)
{
    return send_at("AT#ME\r\n");
}

int bt_module_music_next(void)
{
    return send_at("AT#MD\r\n");
}

int bt_module_a2dp_connect_last(void)
{
    return send_at("AT#MI\r\n");
}

int bt_module_a2dp_disconnect(void)
{
    return send_at("AT#DA\r\n");
}

/* 查询本机经典蓝牙地址: 模块以 "DB<addr>" 指示返回, 解析后存入 state.local_addr */
int bt_module_query_local_addr(void)
{
    return send_at("AT#DB\r\n");
}

int bt_module_music_set_volume(uint8_t vol)
{
    char cmd[16];

    if (vol > 100)
        vol = 100;

    rt_snprintf(cmd, sizeof(cmd), "AT#VF%03d\r\n", vol);

    return send_at(cmd);
}

int bt_module_music_volume_up(void)
{
    return send_at("AT#VP\r\n");
}

int bt_module_music_volume_down(void)
{
    return send_at("AT#VD\r\n");
}

int bt_module_phonebook_sync(void)
{
    return bt_module_parse_phonebook_sync_start();
}

int bt_module_phonebook_sync_stop(void)
{
    return send_at("AT#PS\r\n");
}

int bt_module_calllog_sync(void)
{
    return bt_module_parse_calllog_sync_start();
}

/* ---------------- 协议栈/线程 ---------------- */

/*
 * bt_stack_entry() - 蓝牙栈主线程。
 *
 * wlan 拉起和固件加载都比较慢(秒级), 所以初始化不放在 mw_init() 里同步做,
 * 而是整个搬进本线程, 避免阻塞 app 初始化阶段(会拖慢开机动画)。
 */
static void bt_stack_entry(void *parameter)
{
    bt_hw_cfg_t bt_hw_cfg = {0, BT_UART_DEV_NAME, 2, 0, 0, 0};
    /* 必须零初始化: 库会按 28 字节读取本结构, 未显式赋值的字段(尤其
     * profile_mask)必须是 0, 否则库会读到栈上残留值 */
    bt_sw_cfg_t bt_sw_cfg = {0};
    void *tx_pool, *rx_pool;
    rt_thread_t rx_thread;

    (void)parameter;

    /* aic8800 上电稳定后再拉起 wlan 驱动 */
    rt_thread_mdelay(BT_WLAN_PWR_ON_DELAY_MS);
    if (rt_wlan_set_mode(RT_WLAN_DEVICE_AP_NAME, RT_WLAN_AP) != RT_EOK) {
        mw_loge("bt wlan set mode failed!\n");
        return;
    }
    rt_thread_mdelay(BT_WLAN_UP_DELAY_MS);

    /* 消息池从 heap_psram_sw 申请, 不占 SRAM 的 heap_sys */
    tx_pool = aicos_malloc(BT_MQ_POOL_MEM, BT_TX_POOL_SIZE);
    rx_pool = aicos_malloc(BT_MQ_POOL_MEM, BT_RX_POOL_SIZE);
    if ((tx_pool == RT_NULL) || (rx_pool == RT_NULL)) {
        mw_loge("bt mq pool alloc error (tx %d, rx %d bytes)\n",
                BT_TX_POOL_SIZE, BT_RX_POOL_SIZE);
        aicos_free(BT_MQ_POOL_MEM, tx_pool);
        aicos_free(BT_MQ_POOL_MEM, rx_pool);
        return;
    }

    /* 应用 -> blueware 的 AT 指令队列 */
    rt_mq_init(&tx_mq, "bt_tx_mq", tx_pool, AT_CMD_PAYLOAD_LEN,
               BT_TX_POOL_SIZE, RT_IPC_FLAG_FIFO);
    /* blueware -> 应用的响应队列 */
    rt_mq_init(&rx_mq, "bt_rx_mq", rx_pool, AT_CMD_PAYLOAD_LEN,
               BT_RX_POOL_SIZE, RT_IPC_FLAG_FIFO);
    tx_queue = &tx_mq;
    rx_queue = &rx_mq;

    bt_sw_cfg.tx_queue            = tx_queue;
    bt_sw_cfg.rx_queue            = rx_queue;
    bt_sw_cfg.a2dp_resampler      = 1;
    bt_sw_cfg.debug_mode          = 0;
    bt_sw_cfg.ble_connection_type = BLE_ERYA_CONNECTION;
    bt_sw_cfg.ancs_enable         = 0;
    bt_sw_cfg.absvol_enable       = 0;   /* 1: 使能 AT+ABSVOL */
    bt_sw_cfg.module_type         = FSC_MODULE_BW121;
    bt_sw_cfg.profile_mask        = BT_PROFILE_MASK_DEFAULT;

    /* 用 rt_kprintf 而不是 mw_logi: MW_LOGL_DEFAULT=ERROR, info 级默认被编掉 */
    rt_kprintf("bt profile_mask=0x%x\n", bt_sw_cfg.profile_mask);

    /* 注意: 与源工程 main.c 一致 —— 返回 0 视为失败 */
    if (fscbt_init(&bt_hw_cfg, &bt_sw_cfg) == 0) {
        mw_loge("fscbt_init error\n");
        return;
    }

    /* 起 rx 线程: 解析指示 + 驱动电话簿同步状态机 */
    rx_thread = rt_thread_create(BT_RX_THREAD_NAME, bt_rx_entry, RT_NULL,
                                 BT_RX_THREAD_STACK, BT_RX_THREAD_PRIO,
                                 BT_RX_THREAD_TICK);
    if (rx_thread != RT_NULL)
        rt_thread_startup(rx_thread);
    else
        mw_loge("create bt_rx thread failed!\n");

    {
        uint8_t sw = 1;

        if (!get_usr_param(USR_PARAM_BT_SWITCH, &sw))
            sw = 1;

        bt_module_set_switch(sw ? true : false);
    }

    /* 主动取一次本机蓝牙地址: 亿连热点 SSID 用它做唯一后缀 */
    bt_module_query_local_addr();

    while (1) {
        fscbt_run();
    }
}

int bt_module_init(void)
{
    rt_thread_t bt_thread;

    bt_thread = rt_thread_create(BT_STACK_THREAD_NAME, bt_stack_entry, RT_NULL,
                                 BT_STACK_THREAD_STACK, BT_STACK_THREAD_PRIO,
                                 BT_STACK_THREAD_TICK);
    if (bt_thread == RT_NULL) {
        mw_loge("create bt stack thread failed!\n");
        return -1;
    }
    rt_thread_startup(bt_thread);

    return 0;
}

///< 下电低功耗: 停蓝牙栈/队列线程, 关 UART2, 并断开 BT/WiFi 模块供电.
///< 栈没有 deinit 接口(fscbt_interface.h 只有 init/run), 唤醒靠复位重启,
///< 因此线程直接删; 芯片不会自己停 —— 线程停了它仍在跑 BT 固件、持续扫描,
///< 必须断电才能真正省掉这部分功耗.
void bt_module_sleep(void)
{
    rt_thread_t tid;
    rt_device_t uart;
    rt_base_t pwr_pin, en_pin;
    rt_object_t obj;

    ///< 1. 先删栈线程(数据生产者), 再删 rx 线程.
    ///<    用 rt_thread_find 而非保存句柄: 线程创建失败时不会留下野句柄.
    tid = rt_thread_find(BT_STACK_THREAD_NAME);
    if (tid != RT_NULL)
        rt_thread_delete(tid);

    tid = rt_thread_find(BT_RX_THREAD_NAME);
    if (tid != RT_NULL)
        rt_thread_delete(tid);

    ///< 释放电话簿/通话记录缓存 (PSRAM)
    bt_module_phonebook_reset();
    bt_module_calllog_reset();
    g_bt_powered = 0;

    ///< 2. 关 UART2 并停时钟: 栈已删, 残留数据不应再触发 RX 中断;
    ///<    蓝牙芯片断电后 RX 引脚悬空, 关时钟彻底杜绝噪声中断
    uart = rt_device_find(BT_UART_DEV_NAME);
    if (uart != RT_NULL)
        rt_device_close(uart);
    hal_clk_disable(CLK_UART2);

    ///< 3. 断 BT/WiFi 模块供电. 先把 SDIO 控制器保持复位, 避免卡断电后
    ///<    SDIO 中断反复触发; 唤醒复位后由 boot 重新拉起
    hal_clk_disable_assertrst(CLK_SDMC0);

    ///< PD.2(BT_WIFI_PWR) 才是模块电源开关, 低电平断电
    pwr_pin = rt_pin_get(MW_BT_WIFI_PWR_PIN);
    if (pwr_pin >= 0) {
        rt_pin_mode(pwr_pin, PIN_MODE_OUTPUT);
        rt_pin_write(pwr_pin, PIN_LOW);
    } else {
        mw_loge("get bt/wifi pwr pin %s failed\n", MW_BT_WIFI_PWR_PIN);
    }

    ///< PD.3(AIC_WIRELESS_PWR_GPIO) 是模块使能脚, 断电后一并拉低,
    ///< 避免 SoC 引脚经使能脚给已断电的模块倒灌
    en_pin = rt_pin_get(AIC_WIRELESS_PWR_GPIO);
    if (en_pin >= 0) {
        rt_pin_mode(en_pin, PIN_MODE_OUTPUT);
        rt_pin_write(en_pin, PIN_LOW);
    }

    ///< 4. 停掉 WiFi 驱动的 30ms 总线功耗控制定时器及其任务.
    ///<    LIGHT 档下任何 <50ms 周期的定时器都会让 PM 把睡眠档降级成 IDLE
    ///<    (pm_get_sleep_threshold_mode 的 PM_LIGHT_THRESHOLD_TIME=5 tick),
    ///<    表现为休眠电流从 24mA 回升到 35mA. 芯片已断电, 不会再产生总线
    ///<    活动来重装定时器; 复位重启后驱动会重新初始化.
    ///<    先删任务(重装来源), 再停定时器; 任务名被 RT_NAME_MAX(16) 截断.
    tid = rt_thread_find("aicwf_sdio_bus_");
    if (tid != RT_NULL)
        rt_thread_delete(tid);

    obj = rt_object_find("bus_pwrctl", RT_Object_Class_Timer);
    if (obj != RT_NULL)
        rt_timer_stop((rt_timer_t)obj);
}

#endif /* MW_BT_MODULE_ENABLE */
