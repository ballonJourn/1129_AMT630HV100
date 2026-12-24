/*
 * mw_usbhost.c
 *
 * 强符号 override：覆盖 cherryusb 自带 demo/usbh_msc_template.c 的
 * __WEAK usbh_msc_run / usbh_msc_stop。U 盘插入后自动注册 RT-Thread
 * 块设备 "udisk" 并挂载到 /udisk；拔出时反向清理。
 *
 * 关键约束：
 * - usbh_msc_run  在 cherryusb 枚举线程里被调用（持 hport mutex），必须非阻塞。
 * - usbh_msc_stop 在 cherryusb 断开线程里被调用（持 hport mutex），必须非阻塞。
 * - 所有阻塞操作（scsi_init、读 MBR、dfs_mount/unmount）都在单实例
 *   worker 线程里串行执行：
 *     · 插入事件 → 静默 500ms 后挂载（合并快速插拔的多条事件）；
 *     · 拔出事件 → 立即卸载（先等 DVR 线程关闭 elene，再 unmount）。
 *
 * Copyright (c) 2026, ArtInChip Technology Co., Ltd
 * SPDX-License-Identifier: Apache-2.0
 */
#include "dev_config.h"

#if MW_CHEERYUSB_ENABLE

#include <rtthread.h>
#include <dfs_fs.h>
#include <rtdevice.h>
#include <string.h>
#include <stdio.h>
#include <dirent.h>
#include <sys/stat.h>

#include "usbh_core.h"
#include "usbh_msc.h"
#include "usb_osal.h"
#include "mw_usbhost.h"

#define DEV_NAME  "udisk"
#define MNT_NAME  "/udisk"

///< USB 5V 使能脚（高有效），必须在 usbh_init 之前拉高
#if defined(AIC_CHIP_D13X)
#define MW_USB_VBUS_PIN "PD.6"
#endif

/* 插入后等待链路稳定的防抖动窗口；拔出不延时，立即卸载 */
#define USBH_MOUNT_DELAY_MS   500
/* 卸载前等待 DVR 线程收尾的上限。必须大于 MSC 单次传输超时
 * （CONFIG_USBHOST_MSC_TIMEOUT = 1500ms），否则会在 DVR 还持有 elene
 * 时强制卸载，释放 FATFS 后仍被 f_read/f_close 使用。 */
#define USBH_STOP_WAIT_MS     3000

static struct rt_device   s_udisk_dev;
static struct usbh_msc   *s_active_msc;      /* 已挂载、供块设备 IO 使用 */
static rt_off_t           s_part_offset;     /* 第一个分区的 LBA 偏移 */
static rt_off_t           s_part_size;       /* 分区大小，0 = 整盘 */
static rt_mutex_t         s_lock;
static rt_bool_t          s_dev_registered;
static rt_bool_t          s_mounted;         /* /udisk 当前已挂载 */

/* 事件驱动的挂载/卸载 worker：插入/拔出回调只更新时间戳状态并唤醒它，
 * 所有 DFS / USB 阻塞操作都在 worker 线程里串行执行。 */
static rt_sem_t           s_event_sem;
static volatile struct usbh_msc *s_pending_msc;  /* 最近一次插入的 MSC */
static volatile rt_bool_t s_removed;             /* 最近一次事件是拔出 */
static volatile rt_uint32_t s_stop_seq;          /* 拔出事件计数 */
static rt_uint32_t        s_mounted_stop_seq;    /* 本次挂载时的 stop_seq */

/* -------------------- RT 块设备 ops -------------------- */

/* 拔盘开始后（usbh_hubport_release 会把 connected 置 false，早于 kill URB /
 * class_free）不再提交新的 URB，避免 DVR 线程在已断开的端口上又排一次
 * 最长 1.5s 的传输，拖住卸载时机。 */
static rt_bool_t udisk_link_alive(struct usbh_msc *msc)
{
    if (msc == RT_NULL || msc->hport == RT_NULL || !msc->hport->connected)
        return RT_FALSE;
    return RT_TRUE;
}

static rt_size_t udisk_read(rt_device_t dev, rt_off_t pos, void *buf, rt_size_t size)
{
    struct usbh_msc *msc = s_active_msc;
    int ret;
    if (!udisk_link_alive(msc))
        return 0;
    ret = usbh_msc_scsi_read10(msc, s_part_offset + pos, (rt_uint8_t *)buf, size);
    return (ret == 0) ? size : 0;
}

static rt_size_t udisk_write(rt_device_t dev, rt_off_t pos, const void *buf, rt_size_t size)
{
    struct usbh_msc *msc = s_active_msc;
    int ret;
    if (!udisk_link_alive(msc))
        return 0;
    ret = usbh_msc_scsi_write10(msc, s_part_offset + pos, (rt_uint8_t *)buf, size);
    return (ret == 0) ? size : 0;
}

static rt_err_t udisk_control(rt_device_t dev, int cmd, void *args)
{
    struct usbh_msc *msc = s_active_msc;
    if (!udisk_link_alive(msc))
        return -RT_ERROR;
    if (cmd == RT_DEVICE_CTRL_BLK_GETGEOME) {
        struct rt_device_blk_geometry *geo = (struct rt_device_blk_geometry *)args;
        if (geo == RT_NULL)
            return -RT_ERROR;
        geo->bytes_per_sector = msc->blocksize;
        geo->block_size       = msc->blocksize;
        geo->sector_count     = s_part_size ? s_part_size : msc->blocknum;
        return RT_EOK;
    }
    return RT_EOK;
}

#ifdef RT_USING_DEVICE_OPS
static const struct rt_device_ops udisk_ops = {
    RT_NULL,        /* init    */
    RT_NULL,        /* open    */
    RT_NULL,        /* close   */
    udisk_read,
    udisk_write,
    udisk_control,
};
#endif

/* -------------------- U 盘自动升级检测 -------------------- */

#if defined(MW_USB_UDISK_UPGRADE_ENABLE) && MW_USB_UDISK_UPGRADE_ENABLE

#include "aic_reboot_reason.h"

/*
 * U 盘升级整体链路:
 *   app(本文件): 挂载成功 -> 根目录发现 bootcfg.txt + 平台前缀 .img
 *              -> aic_set_reboot_reason(REBOOT_REASON_BL_UDISK_UPGRADE) + 复位
 *   bootloader: aicupg_detect.c 识别该重启原因 -> "aicupg fat udisk 0"
 *              -> 读 bootcfg.txt 的 boot0=/image= 指定镜像 -> 整包烧写
 *              -> 烧写成功后循环等 U 盘拔出复位
 *
 * bootcfg.txt 格式(config_parse.c 解析):
 *   单镜像模式: boot0=<镜像文件名>
 *   偏移模式:   boot0=<长度hex>@<偏移hex> 且 image=<镜像文件名>
 * 注意: 文件名固定是 bootcfg.txt(不是 cfg.txt), bootloader 硬编码读这个名字。
 *
 * 校验规则(按需求只判断前缀, 不判断版本号):
 *   1. bootcfg.txt 存在且能解析出镜像文件名;
 *   2. 该镜像文件名前缀匹配本板镜像命名规则且真实存在。
 *
 * 镜像名规则(tools/scripts/mk_image.py img_gen_fw_file_name):
 *   <platform>_<product>_v<version>.img
 *   platform = PRJ_CHIP, product = PRJ_BOARD 的 '-' 换 '_'。
 * 预处理做不了字符替换, 前缀在运行时拼出, 全板级通用:
 *   PRJ_CHIP="d21x" + PRJ_BOARD="d211dbv-nor" -> "d21x_d211dbv_nor_"
 * 板子镜像命名特殊时, 在 dev_config.h 定义 MW_UPGRADE_IMG_PREFIX_OVERRIDE 覆盖。
 */
#define UPG_CFG_NAME        "bootcfg.txt"
/* mk_image.py 生成的 bootcfg.txt 头部有 ~1.1KB '# ...' 注释示例行,
 * 真正的 boot0=/image= 行在文件末尾(实测 1194 字节)。缓冲区必须能装下整个文件,
 * 否则 fread 截断后解析不到 boot0/image 键(曾用 1024 导致升级被跳过)。
 * bootloader 侧按 2048 字节读整个文件, 这里取 4096 留余量。 */
#define UPG_CFG_BUF_SIZE    4096

#ifdef MW_UPGRADE_IMG_PREFIX_OVERRIDE
#define UPG_IMG_PREFIX      MW_UPGRADE_IMG_PREFIX_OVERRIDE
#else
static char s_upg_prefix[64];   /* 运行时拼出的镜像名前缀, 如 "d21x_d211dbv_nor_" */

static void upg_build_img_prefix(void)
{
    const char *board = PRJ_BOARD;
    size_t used;

    used = snprintf(s_upg_prefix, sizeof(s_upg_prefix), "%s_", PRJ_CHIP);
    if (used >= sizeof(s_upg_prefix) - 2)
        used = sizeof(s_upg_prefix) - 2;    /* snprintf 返回的是期望长度, 需钳位 */
    while (*board && used < sizeof(s_upg_prefix) - 2) {
        s_upg_prefix[used++] = (*board == '-') ? '_' : *board;
        board++;
    }
    s_upg_prefix[used++] = '_';
    s_upg_prefix[used] = '\0';
}
#endif

static const char *upg_img_prefix(void)
{
#ifdef MW_UPGRADE_IMG_PREFIX_OVERRIDE
    return UPG_IMG_PREFIX;
#else
    if (s_upg_prefix[0] == '\0')
        upg_build_img_prefix();
    return s_upg_prefix;
#endif
}

/* 行首找未注释的键(与 bootloader boot_cfg_get_key_val 语义一致:
 * 跳过空行和 '#' 注释行)。mk_image.py 生成的 bootcfg.txt 头部有大量
 * '# boot0=example.bin' 之类的注释示例, 不能用 strstr 直接搜。
 * 返回键所在行指针, 无则 NULL。 */
static char *upg_cfg_find_key(char *buf, int len, const char *key)
{
    char *p = buf;
    char *end = buf + len;
    size_t klen = strlen(key);

    /* 跳过 UTF-8 BOM(Windows 编辑器保存常见) */
    if (len >= 3 && (unsigned char)p[0] == 0xEF &&
        (unsigned char)p[1] == 0xBB && (unsigned char)p[2] == 0xBF)
        p += 3;

    while (p < end) {
        /* 跳过空行/空白 */
        while (p < end && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n'))
            p++;
        if (p >= end)
            break;
        if (*p == '#') {            /* 注释行, 整行跳过 */
            while (p < end && *p != '\n')
                p++;
            continue;
        }
        if (strncmp(p, key, klen) == 0)
            return p;
        while (p < end && *p != '\n')   /* 非目标行, 跳到行尾 */
            p++;
    }
    return NULL;
}

/* 从 bootcfg.txt 内容里解析出镜像文件名(boot0= 或 image=), 无则返回 NULL.
 * 返回指针指向 buf 内部, 已就地截断行尾. */
static const char *upg_cfg_get_image_name(char *buf, int len)
{
    char *p = upg_cfg_find_key(buf, len, "boot0");
    char *kend, *val;
    int  offset_mode = 0;

    if (p) {
        kend = memchr(p, '\n', len - (p - buf));
        if (kend == NULL)
            kend = buf + len;
        val = memchr(p, '=', kend - p);
        if (val && memchr(val, '@', kend - val))
            offset_mode = 1;        /* 偏移模式: boot0=<len>@<off> */
    }

    if (offset_mode)
        p = upg_cfg_find_key(buf, len, "image");   /* 镜像名在 image= 键里 */

    if (!p)
        return NULL;

    kend = memchr(p, '\n', len - (p - buf));
    if (kend == NULL)
        kend = buf + len;
    val = memchr(p, '=', kend - p);
    if (!val)
        return NULL;
    val++;
    while (val < kend && (*val == ' ' || *val == '\t'))
        val++;
    if (val >= kend)
        return NULL;

    /* 就地截断行尾(\r)与尾部空格 */
    while (kend > val && (kend[-1] == '\r' || kend[-1] == ' ' || kend[-1] == '\t'))
        kend--;
    *kend = '\0';

    return (val[0] == '\0') ? NULL : val;
}

static bool upg_file_exists(const char *path)
{
    struct stat st;
    return (stat(path, &st) == 0);
}

static bool upg_name_prefix_ok(const char *name)
{
    const char *prefix = upg_img_prefix();
    size_t plen = strlen(prefix);
    size_t nlen = strlen(name);
    return (nlen > plen && strncmp(name, prefix, plen) == 0);
}

/*
 * 检测到可升级镜像 -> 打印日志 + 置重启原因 + 复位进 bootloader。
 * 只在 worker 线程挂载成功后被调用; 一旦匹配不会返回。
 */
static void udisk_upgrade_try(void)
{
#if defined(MW_MCU_UPDATE_TEST_ONLY) && MW_MCU_UPDATE_TEST_ONLY
    /* MCU 升级测试模式: 不检测系统整包镜像, 避免误触发重启进 boot 升级 */
    rt_kprintf("udisk: MCU test mode, skip system image upgrade detect\n");
    return;
#endif
    char img_name[64]  = {0};
    char path[128];
    DIR  *dir;
    struct dirent *e;
    FILE *fp;
    char *buf;
    const char *cfg_name;
    size_t n;

    /* 1. 根目录扫描: 是否存在平台前缀的 .img */
    dir = opendir(MNT_NAME);
    if (dir == NULL) {
        rt_kprintf("udisk: opendir %s failed\n", MNT_NAME);
        return;
    }
    while ((e = readdir(dir)) != NULL) {
        n = strlen(e->d_name);
        if (n > 4 && strncmp(e->d_name + n - 4, ".img", 4) == 0 &&
            upg_name_prefix_ok(e->d_name)) {
            strncpy(img_name, e->d_name, sizeof(img_name) - 1);
            break;
        }
    }
    closedir(dir);

    if (img_name[0] == '\0') {
        /* 普通 U 盘(如 DVR 素材盘)没有镜像, 静默返回, 不刷日志 */
        return;
    }
    rt_kprintf("udisk: upgrade image found: %s\n", img_name);

    /* 2. bootcfg.txt 存在且能解析出镜像名 */
    fp = fopen(MNT_NAME "/" UPG_CFG_NAME, "r");
    if (fp == NULL) {
        rt_kprintf("udisk: %s not found, upgrade skip (bootloader needs it)\n", UPG_CFG_NAME);
        return;
    }
    buf = (char *)rt_malloc(UPG_CFG_BUF_SIZE);
    if (buf == NULL) {
        fclose(fp);
        rt_kprintf("udisk: alloc cfg buf failed\n");
        return;
    }
    memset(buf, 0, UPG_CFG_BUF_SIZE);
    n = fread(buf, 1, UPG_CFG_BUF_SIZE - 1, fp);
    fclose(fp);
    if (n <= 0) {
        rt_kprintf("udisk: %s empty, upgrade skip\n", UPG_CFG_NAME);
        rt_free(buf);
        return;
    }

    cfg_name = upg_cfg_get_image_name(buf, (int)n);
    if (cfg_name == NULL || cfg_name[0] == '\0') {
        rt_kprintf("udisk: %s has no boot0/image entry, upgrade skip\n", UPG_CFG_NAME);
        /* 诊断: 把文件原始内容打出来, 便于发现编码/内容问题 */
        rt_kprintf("udisk: %s content(%d bytes):\n---\n%.256s\n---\n",
                   UPG_CFG_NAME, (int)n, buf);
        {
            int i;
            for (i = 0; i + 1 < (int)n && i < 64; i += 2) {
                if (buf[i] == '\0' && buf[i + 1] != '\0') {
                    rt_kprintf("udisk: looks like UTF-16 encoding, "
                               "save as ANSI/UTF-8 and retry\n");
                    break;
                }
            }
        }
        rt_free(buf);
        return;
    }

    /* 3. bootcfg 指向的镜像也必须符合平台前缀, 且真实存在 */
    if (!upg_name_prefix_ok(cfg_name)) {
        rt_kprintf("udisk: cfg image '%s' prefix not match %s, upgrade skip\n",
                   cfg_name, upg_img_prefix());
        rt_free(buf);
        return;
    }
    snprintf(path, sizeof(path), "%s/%s", MNT_NAME, cfg_name);
    if (!upg_file_exists(path)) {
        rt_kprintf("udisk: cfg image '%s' not exist, upgrade skip\n", cfg_name);
        rt_free(buf);
        return;
    }

    /* 4. 全部通过: 重启进 bootloader U 盘升级 */
    rt_free(buf);
    rt_kprintf("udisk: *** UPGRADE IMAGE READY: %s ***\n", img_name);
    rt_kprintf("udisk: reboot to bootloader udisk-upgrade in 1s...\n");
    rt_thread_mdelay(1000);
    aic_set_reboot_reason(REBOOT_REASON_BL_UDISK_UPGRADE);
    rt_hw_cpu_reset();
}

#endif /* MW_USB_UDISK_UPGRADE_ENABLE */

/* -------------------- U 盘触发 MCU 升级检测 -------------------- */

#if defined(MW_USB_MCU_UPDATE_ENABLE) && MW_USB_MCU_UPDATE_ENABLE

#include "mw_uart_mcu_update.h"

#define MCU_UPG_NAME    "mcu_update.bin"

/*
 * U 盘挂载成功后检测根目录 mcu_update.bin, 交给 mcu_update_init() 走原流程:
 *   文件头校验(偏移 2 处的 "mcu_update.bin" 标识) -> 整文件读取 -> 末尾 16B MD5 校验。
 * MW_MCU_UPDATE_TEST_ONLY=1 时校验通过只打印日志, 不启动 MCU 串口升级。
 * 注意: mcu_update_init() 返回前会关闭传入的 FILE。
 */
static void udisk_mcu_update_try(void)
{
    char path[128];
    struct stat st;
    FILE *fp;

    snprintf(path, sizeof(path), "%s/%s", MNT_NAME, MCU_UPG_NAME);
    if (stat(path, &st) != 0) {
        /* 普通 U 盘没有 MCU 固件, 静默返回 */
        return;
    }

    rt_kprintf("udisk: %s found (%ld bytes), mcu update detect...\n",
               MCU_UPG_NAME, (long)st.st_size);

    fp = fopen(path, "rb");
    if (fp == NULL) {
        rt_kprintf("udisk: open %s failed\n", path);
        return;
    }

    mcu_update_init(USB_UPDATE_MCU, fp);
    rt_kprintf("udisk: mcu update detect done\n");
}

#endif /* MW_USB_MCU_UPDATE_ENABLE */

/* -------------------- msh 调试命令 -------------------- */

/*
 * 插盘 "没有任何反应" 时的定位手段: 读 USB0 控制器寄存器快照。
 *
 * 判定方法(插着 U 盘跑一次 usbh_dbg, 拔掉再跑一次对比):
 *   EHCI portsc CCS(bit0)=1  -> HS 设备电气在线; CSC(bit1)=1 -> 有变化未处理
 *   OHCI rhport CCS(bit0)=1  -> FS/LS 设备电气在线; CSC(bit16) 同上
 *   两个 CCS 都为 0 而盘已插 -> 电气问题: VBUS 5V 没到 U 盘口(PO.2)、
 *                              DP/DM 接线、PHY 供电, 与软件无关
 *   CCS=1 但一直没打印       -> 中断问题: 看 usbintr bit4(PCD 使能)/OHCI
 *                              hcinten bit6(RHSC 使能), 以及 IRQ 35/36 路由
 * 速率路由: HS 设备走 EHCI, FS/LS 设备走 OHCI companion(boot 日志里
 * "EHCI uses companion controller for ls/fs device")
 */
#include "aic_soc.h"

static void usbh_dbg(void)
{
    unsigned long ehci = USB_HOST0_BASE + 0x10;  /* EHCI HCOR offset */
    unsigned long ohci = USB_HOST0_BASE + 0x400; /* OHCI HCOR offset */
    unsigned int  cmd, sts, intr, portsc, octrl, ointst, ointen, orhport;

#define UDBG_READ(a) (*(volatile unsigned int *)(unsigned long)(a))

    cmd    = UDBG_READ(ehci + 0x00);
    sts    = UDBG_READ(ehci + 0x04);
    intr   = UDBG_READ(ehci + 0x08);
    portsc = UDBG_READ(ehci + 0x44);            /* portsc[0] = HCOR + 0x44 */

    octrl  = UDBG_READ(ohci + 0x04);            /* HcControl */
    ointst = UDBG_READ(ohci + 0x0c);            /* HcInterruptStatus */
    ointen = UDBG_READ(ohci + 0x10);            /* HcInterruptEnable */
    orhport = UDBG_READ(ohci + 0x54);           /* HcRhPortStatus[0] */

    rt_kprintf("== USB0 host regs (base 0x%08lx) ==\n", (unsigned long)USB_HOST0_BASE);
    rt_kprintf("EHCI: usbcmd=0x%08x usbsts=0x%08x usbintr=0x%08x\n", cmd, sts, intr);
    rt_kprintf("EHCI: portsc0=0x%08x [CCS=%d CSC=%d PE=%d PP=%d LSTAT=%d]\n",
               portsc,
               (portsc >> 0) & 1, (portsc >> 1) & 1, (portsc >> 2) & 1,
               (portsc >> 12) & 1, (portsc >> 10) & 3);
    rt_kprintf("EHCI: PCD irq enable=%d, PCD status=%d\n",
               (intr >> 4) & 1, (sts >> 4) & 1);
    rt_kprintf("OHCI: hccontrol=0x%08x intsts=0x%08x inten=0x%08x\n",
               octrl, ointst, ointen);
    rt_kprintf("OHCI: rhport0=0x%08x [CCS=%d PES=%d PPS=%d CSC=%d PESC=%d LSDA=%d]\n",
               orhport,
               (orhport >> 0) & 1, (orhport >> 1) & 1, (orhport >> 8) & 1,
               (orhport >> 16) & 1, (orhport >> 17) & 1, (orhport >> 9) & 1);
    rt_kprintf("OHCI: RHSC irq enable=%d, RHSC status=%d\n",
               (ointen >> 6) & 1, (ointst >> 6) & 1);
}
MSH_CMD_EXPORT(usbh_dbg, dump USB0 EHCI/OHCI host registers);

/*
 * 卸载：等 DVR 线程收尾后 unmount + 注销块设备。
 * 只在 worker 线程里调用，保证挂载/卸载永远串行、不会互相踩。
 */
static void udisk_do_unmount(void)
{
#if ENABLE_BD_USB_DVR_FUNC
    /* DVR 线程可能仍在读 /udisk/elene。必须等它走完 deinit（关闭文件、
     * 释放缓冲）再 unmount，否则 FatFs 的 FATFS 块会被释放后仍被使用
     * （UAF 写坏 heap_sys 空闲链表）。 */
    extern uint8_t dvr_usb_is_stopped(void);
    int i;

    for (i = 0; i < (USBH_STOP_WAIT_MS / 10) && !dvr_usb_is_stopped(); i++) {
        rt_thread_mdelay(10);
    }
    if (!dvr_usb_is_stopped()) {
        /* 不能强拆：保持挂载，等 DVR 线程真正退出后由下一次事件重试。
         * 期间块设备 IO 已经返回 0，不会再有新的 USB 传输。 */
        rt_kprintf("udisk: dvr still running, defer unmount\n");
        return;
    }
#endif

    if (s_mounted) {
        dfs_unmount(MNT_NAME);
        s_mounted = RT_FALSE;
        rt_kprintf("udisk: unmount %s\n", MNT_NAME);
    }

    rt_mutex_take(s_lock, RT_WAITING_FOREVER);
    if (s_dev_registered) {
        rt_device_unregister(&s_udisk_dev);
        s_dev_registered = RT_FALSE;
    }
    s_active_msc  = RT_NULL;
    s_part_offset = 0;
    s_part_size   = 0;
    rt_mutex_release(s_lock);
}

/*
 * 挂载：scsi_init → 读 MBR → 解析分区 → 注册块设备 → dfs_mount。
 * 每一步之后检查 s_stop_seq：拔出事件在任何阶段到来都立即放弃，
 * 避免在已断开的设备上继续注册/挂载。
 */
static void udisk_do_mount(struct usbh_msc *msc)
{
    struct dfs_partition part = {0};
    rt_uint8_t       *sector = RT_NULL;
    rt_uint32_t       stop_seq;
    int               ret;

    if (msc == RT_NULL) {
        return;
    }
    stop_seq = s_stop_seq;

    /* 1. SCSI init：TEST UNIT READY / REQUEST SENSE / INQUIRY / READ CAPACITY(10)
     *    成功后 msc->blocksize / msc->blocknum 已就绪。 */
    ret = usbh_msc_scsi_init(msc);
    if (ret < 0) {
        rt_kprintf("udisk: scsi_init failed: %d\n", ret);
        return;
    }
    if (s_stop_seq != stop_seq) {
        rt_kprintf("udisk: aborted by unplug (scsi_init)\n");
        return;
    }

    /* 2. 读 MBR 第一扇区 */
    sector = (rt_uint8_t *)rt_malloc(512);
    if (sector == RT_NULL) {
        rt_kprintf("udisk: alloc sector buf failed\n");
        return;
    }
    ret = usbh_msc_scsi_read10(msc, 0, sector, 1);
    if (ret < 0) {
        rt_kprintf("udisk: read MBR failed: %d\n", ret);
        rt_free(sector);
        return;
    }

    /* 3. 解析 MBR / GPT 找第一个有效分区；无分区则用整盘。
     *    本工程未集成 GPT 解析器，遇到 GPT 保护 MBR (type=0xee) 也按整盘处理。 */
    if (dfs_filesystem_get_partition(&part, sector, 0) != RT_EOK
        || part.type == 0xee) {
        part.offset = 0;
        part.size   = msc->blocknum;
    }
    rt_free(sector);
    if (s_stop_seq != stop_seq) {
        rt_kprintf("udisk: aborted by unplug (mbr)\n");
        return;
    }

    /* 4. 短临界区：注册块设备 udisk。dfs_mount / 后续 IO 都在锁外执行。 */
    rt_mutex_take(s_lock, RT_WAITING_FOREVER);
    if (s_stop_seq != stop_seq) {
        rt_mutex_release(s_lock);
        rt_kprintf("udisk: aborted by unplug (register)\n");
        return;
    }
    s_active_msc  = msc;
    s_part_offset = part.offset;
    s_part_size   = part.size;

    s_udisk_dev.type = RT_Device_Class_Block;
#ifdef RT_USING_DEVICE_OPS
    s_udisk_dev.ops = &udisk_ops;
#else
    s_udisk_dev.read    = udisk_read;
    s_udisk_dev.write   = udisk_write;
    s_udisk_dev.control = udisk_control;
#endif
    s_udisk_dev.user_data = RT_NULL;

    ret = rt_device_register(&s_udisk_dev, DEV_NAME,
        RT_DEVICE_FLAG_RDWR | RT_DEVICE_FLAG_REMOVABLE | RT_DEVICE_FLAG_STANDALONE);
    if (ret != RT_EOK) {
        s_active_msc  = RT_NULL;
        s_part_offset = 0;
        s_part_size   = 0;
        rt_mutex_release(s_lock);
        rt_kprintf("udisk: rt_device_register failed: %d\n", ret);
        return;
    }
    s_dev_registered = RT_TRUE;
    rt_mutex_release(s_lock);

    /* 5. 锁外 dfs_mount：可能触发 udisk_read 读 superblock，耗时不可控。 */
    ret = dfs_mount(DEV_NAME, MNT_NAME, "elm", 0, 0);
    if (ret != 0) {
        rt_kprintf("udisk: mount %s failed: %d\n", MNT_NAME, ret);
        udisk_do_unmount();
        return;
    }

    s_mounted = RT_TRUE;
    s_mounted_stop_seq = stop_seq;
    rt_kprintf("udisk: mount %s successfully\n", MNT_NAME);

#if defined(MW_USB_UDISK_UPGRADE_ENABLE) && MW_USB_UDISK_UPGRADE_ENABLE
    /* U 盘升级检测必须先于 DVR 拉起: 若匹配到升级镜像, 下面直接重启进 boot */
    udisk_upgrade_try();
#endif
#if defined(MW_USB_MCU_UPDATE_ENABLE) && MW_USB_MCU_UPDATE_ENABLE
    /* 整包升级优先(会直接重启不返回), 没有整包镜像时再检测 MCU 升级文件 */
    if (s_stop_seq == stop_seq)
        udisk_mcu_update_try();
#endif


#if ENABLE_BD_USB_DVR_FUNC
    /* 挂载期间设备又被拔出：不要拉起 DVR，worker 下一轮会立即卸载 */
    if (s_stop_seq == stop_seq) {
        extern void dvr_usb_eval_and_apply(bool state);
        dvr_usb_eval_and_apply(true);
    }
#endif
}

/*
 * 单实例事件 worker：
 *  - 拔出事件 → 立即卸载（不做延时）；
 *  - 插入事件 → 静默 USBH_MOUNT_DELAY_MS 后再挂载（合并快速插拔的多条事件）。
 */
static void usbh_udisk_worker(void *param)
{
    while (1) {
        rt_sem_take(s_event_sem, RT_WAITING_FOREVER);

        /* 已挂载的会话在挂载之后发生过拔出 → 先卸载 */
        if (s_mounted && s_stop_seq != s_mounted_stop_seq) {
            udisk_do_unmount();
        }

        /* 最近一次事件是拔出：保持卸载状态 */
        if (s_removed) {
            continue;
        }

        /* 插入防抖：事件持续到来就不断推迟挂载 */
        while (rt_sem_take(s_event_sem,
                           rt_tick_from_millisecond(USBH_MOUNT_DELAY_MS)) == RT_EOK) {
            if (s_removed) {
                break;
            }
        }
        if (s_removed || s_mounted) {
            continue;
        }

        udisk_do_mount((struct usbh_msc *)s_pending_msc);
        /* 挂载失败也有一句结果, 便于排查 "插了没反应" 是卡在哪一步;
         * 拔出中断导致的放弃不算失败 */
        if (!s_mounted && !s_removed) {
            rt_kprintf("udisk: mount FAILED (see error above)\n");
        }
    }
}

/* -------------------- 强符号：覆盖 cherryusb __WEAK -------------------- */

void usbh_msc_run(struct usbh_msc *msc_class)
{
    if (msc_class == RT_NULL) {
        return;
    }
    /* 枚举线程回调，持 hport mutex：只登记最新设备并唤醒 worker，不阻塞。 */
    rt_kprintf("udisk: USB device INSERTED (msc enum done)\n");
    s_pending_msc = msc_class;
    s_removed = RT_FALSE;
    if (s_event_sem) {
        rt_sem_release(s_event_sem);
    }
}

void usbh_msc_stop(struct usbh_msc *msc_class)
{
    if (msc_class == RT_NULL) {
        return;
    }
    rt_kprintf("udisk: USB device UNPLUGGED\n");

#if ENABLE_BD_USB_DVR_FUNC
    /* 拔盘第一时间停 DVR 预览并让 dvr 线程退出。非阻塞：此函数运行在
     * cherryusb 断开线程并持有 hport mutex，不能等待线程收尾。 */
    extern void dvr_usb_eval_and_apply(bool state);
    dvr_usb_eval_and_apply(false);
#endif

    /*
     * 本函数运行在 cherryusb disconnect 线程并持有 hport mutex：只做非阻塞
     * 状态清理，unmount/unregister 全部交给 worker 线程（那里可以安全等待
     * DVR 线程收尾，也不会和 USB 断开流程互等）。
     */
    if (rt_mutex_take(s_lock, rt_tick_from_millisecond(200)) == RT_EOK) {
        s_active_msc  = RT_NULL;
        s_part_offset = 0;
        s_part_size   = 0;
        rt_mutex_release(s_lock);
    } else {
        /* 锁被 worker 短时间占用时直接强制摘掉，避免拖住断开流程 */
        rt_kprintf("udisk: stop lock timeout, force detach msc\n");
        s_active_msc  = RT_NULL;
        s_part_offset = 0;
        s_part_size   = 0;
    }

    /* 标记拔出，唤醒 worker：它会立即（不防抖）卸载 /udisk */
    s_removed = RT_TRUE;
    s_stop_seq++;
    if (s_event_sem) {
        rt_sem_release(s_event_sem);
    }
}

/* -------------------- 早初始化（INIT 阶段 4） -------------------- */

/*
 * PD.6 = USB 5V 使能（高有效）。
 * 必须早于 usbh_init()（INIT_ENV_EXPORT，阶段 5）拉高，否则开机即插着的 U 盘
 * 在 host 开始枚举时还没供电，会漏检。
 * PIN 驱动在 INIT_BOARD_EXPORT（阶段 1）注册、pinmux 在 rt_hw_board_init 已完成，
 * 所以放在阶段 4 安全。
 * mutex 也在这里建：U 盘枚举可能在 ENV(5)~APP(6) 之间就完成，不能等到 APP 阶段。
 */
static int mw_usbhost_early_init(void)
{
    rt_thread_t worker;

    s_lock = rt_mutex_create("usbh_lock", RT_IPC_FLAG_PRIO);
    s_event_sem = rt_sem_create("usbh_evt", 0, RT_IPC_FLAG_PRIO);
    if (s_lock == RT_NULL || s_event_sem == RT_NULL) {
        rt_kprintf("udisk: create ipc failed\n");
        return -RT_ENOMEM;
    }

    /* 挂载/卸载 worker 必须早于 U 盘枚举完成就绪（枚举可能在
     * INIT_ENV(5)~INIT_APP(6) 之间结束）。 */
    /* 挂载后还可能跑 MCU 升级文件读取/MD5 校验(FatFs 调用链), 4096 余量不足 */
    worker = rt_thread_create("usbh_udisk", usbh_udisk_worker, RT_NULL,
                              8192, CONFIG_USBHOST_PSC_PRIO + 1, 10);
    if (worker == RT_NULL) {
        rt_kprintf("udisk: create worker failed\n");
        return -RT_ENOMEM;
    }
    rt_thread_startup(worker);

    {
#if defined(AIC_CHIP_D13X)
        rt_base_t pin;

        pin = rt_pin_get(MW_USB_VBUS_PIN);
        if (pin < 0) {
            rt_kprintf("udisk: get vbus pin %s failed\n", MW_USB_VBUS_PIN);
            return -RT_ERROR;
        }
        rt_pin_mode(pin, PIN_MODE_OUTPUT);
        rt_pin_write(pin, PIN_HIGH);        /* ACT_HIGH */
#endif
    }
    return RT_EOK;
}
INIT_COMPONENT_EXPORT(mw_usbhost_early_init);

/* 下电低功耗: 断开 USB 5V.
 * usbh_initialize() 只在 msh 命令里调用, 正常情况下控制器根本没初始化,
 * 但 5V 使能脚从 INIT_COMPONENT 起一直是高, 休眠期间白白给 U 盘口供电. */
void mw_usbhost_sleep(void)
{
#if defined(AIC_CHIP_D13X)
    rt_base_t pin = rt_pin_get(MW_USB_VBUS_PIN);

    if (pin >= 0)
        rt_pin_write(pin, PIN_LOW);
#endif
}

#endif