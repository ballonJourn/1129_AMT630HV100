/**
 * @file hcn_i2c_cli.c
 * @brief I2C 调试命令 - 注册到 FreeRTOS+CLI 框架
 *
 * 移植自 lib/i2c-tools (rt-i2c-tools, Wu Han)，将 RT-Thread 的
 * rt_i2c_bus_device_find/rt_i2c_transfer 替换为本平台 i2c_open/i2c_transfer
 * (struct i2c_adapter, 见 libcpu-amt630hv100/source/i2c.c)。
 *
 * 用途: 确认 I2C 从机地址 (如 gt9xx.c 的 GT9XX_SLAVE_ADDR=0x5D, 挂在 i2c1)。
 *
 * 使用方式 (串口终端输入后回车):
 *   i2c help                     显示帮助
 *   i2c scan [bus] [start] [stop] 扫描总线, 默认 i2c1 / 0x03~0x77
 *   i2c probe <addr> [bus]       探测单个从机地址
 *   i2c rd <bus> <addr> <reg16> [len]   16-bit 寄存器读取 (适配 gt9xx)
 *
 * 示例:
 *   i2c scan i2c1                 → 0x5d 处应出现 "5d"
 *   i2c probe 0x5d i2c1           → ACK / NACK
 *   i2c rd i2c1 0x5d 0x8140 6     → 读 gt9xx 产品ID (Goodix)
 *
 * 注: 本平台 DW I2C 驱动对 len==0 的消息返回 -EINVAL
 *      (i2c-dw.c: i2c_dw_xfer_msg), 故 probe 采用 1 字节读 (I2C_M_RD),
 *      非破坏性, 不会向从机写入数据。
 *
 * @date 2026/09/07
 */

#include <FreeRTOS.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <stdint.h>
#include "board.h"
#include "chip.h"                 /* → include/i2c.h: i2c_open/i2c_transfer/struct i2c_msg */
#include "config/hcn_config.h"
#include "debug_cli/hcn_debug_cli.h"
#include "FreeRTOS_CLI.h"

#ifdef HCN_I2C_DEBUG_ENABLE

/* 参数匹配辅助宏 (同 hcn_debug_cli.c): CLIGetParameter 返回串非 '\0' 结尾 */
#define PARAM_MATCH(param, paramLen, keyword) \
    ((paramLen) == (BaseType_t)strlen(keyword) && \
     strncmp((param), (keyword), (paramLen)) == 0)

#define I2C_CLI_DEFAULT_BUS    "i2c1"
#define I2C_CLI_SCAN_START     0x03
#define I2C_CLI_SCAN_STOP      0x78   /* 不含, 扫到 0x77 */

/**
 * @brief 探测从机地址 (1 字节读, 非破坏性)
 * @return >0: 在线(ACK); <=0: 离线(NACK/错误
 */
static int hcn_i2c_probe(struct i2c_adapter *adap, uint8_t addr)
{
    uint8_t buf = 0;
    struct i2c_msg msg;

    msg.addr  = addr;
    msg.flags = I2C_M_RD;        /* 读: START + addr(R) + 读1字节 */
    msg.len   = 1;
    msg.buf   = &buf;

    return i2c_transfer(adap, &msg, 1);
}

/**
 * @brief 16-bit 寄存器读取 (适配 gt9xx: reg 为 16-bit, 高字节先发)
 *        写阶段: reg_hi, reg_lo; 读阶段: len 字节
 */
static int hcn_i2c_read16(struct i2c_adapter *adap, uint8_t addr,
                          uint16_t reg, uint8_t *buf, uint8_t len)
{
    uint8_t regbuf[2] = { (uint8_t)(reg >> 8), (uint8_t)(reg & 0xFF) };
    struct i2c_msg msgs[2];

    msgs[0].addr  = addr;
    msgs[0].flags = 0;            /* 写寄存器地址 */
    msgs[0].len   = 2;
    msgs[0].buf   = regbuf;

    msgs[1].addr  = addr;
    msgs[1].flags = I2C_M_RD;     /* 读数据 */
    msgs[1].len   = len;
    msgs[1].buf   = buf;

    return i2c_transfer(adap, msgs, 2);
}

/**
 * @brief i2c scan 子命令: 打印 0x00~0x7F 地址表, 在线地址显示为十六进制
 */
static BaseType_t prvI2cScan(char *pcWriteBuffer, size_t xWriteBufferLen,
                             const char *p1, BaseType_t xP1Len,
                             const char *p2, BaseType_t xP2Len,
                             const char *p3, BaseType_t xP3Len)
{
    const char *busname = I2C_CLI_DEFAULT_BUS;
    uint8_t start = I2C_CLI_SCAN_START, stop = I2C_CLI_SCAN_STOP;
    struct i2c_adapter *adap;
    int n = 0, row, col;

    /* 参数: [bus] [start] [stop] */
    if (p1) {
        if (p1[0] >= '0' && p1[0] <= '9') {
            /* 省略 bus, 直接给数字范围 */
            busname = I2C_CLI_DEFAULT_BUS;
            start = (uint8_t)strtol(p1, NULL, 0);
            if (p2) stop = (uint8_t)strtol(p2, NULL, 0);
        } else {
            busname = p1;   /* 注意: 非 '\0' 结尾, 但 i2c_open 用 strcmp 需 '\0' */
            start = I2C_CLI_SCAN_START;
            stop  = I2C_CLI_SCAN_STOP;
            if (p2) start = (uint8_t)strtol(p2, NULL, 0);
            if (p3) stop  = (uint8_t)strtol(p3, NULL, 0);
        }
    }

    /* busname 来自 CLIGetParameter, 不一定 '\0' 结尾, 复制到本地缓冲 */
    char busbuf[16] = {0};
    if (p1 && !(p1[0] >= '0' && p1[0] <= '9')) {
        size_t cpy = (size_t)xP1Len < sizeof(busbuf) - 1 ? (size_t)xP1Len : sizeof(busbuf) - 1;
        memcpy(busbuf, p1, cpy);
        busbuf[cpy] = '\0';
        busname = busbuf;
    }

    if (start >= 0x80 || stop > 0x80 || start >= stop) {
        snprintf(pcWriteBuffer, xWriteBufferLen,
            "\r\n[i2c] invalid range 0x%02X-0x%02X (use 0x03-0x78)\r\n",
            start, stop);
        return pdFALSE;
    }

    adap = i2c_open(busname);
    if (adap == NULL) {
        snprintf(pcWriteBuffer, xWriteBufferLen,
            "\r\n[i2c] bus '%s' not found (i2c_open failed)\r\n", busname);
        return pdFALSE;
    }

    n += snprintf(pcWriteBuffer + n, xWriteBufferLen - n,
        "\r\n   bus=%s  range=0x%02X-0x%02X\r\n"
        "     0  1  2  3  4  5  6  7  8  9  a  b  c  d  e  f\r\n",
        busname, start, stop);

    for (row = 0; row < 8; row++) {
        n += snprintf(pcWriteBuffer + n, xWriteBufferLen - n, "%02x: ", row << 4);
        for (col = 0; col < 16; col++) {
            uint8_t addr = (uint8_t)((row << 4) | col);

            /* 保留地址 0x00-0x02 / 0x78-0x7F 不探测, 显示空白 */
            if (addr < 0x03 || addr >= 0x78) {
                n += snprintf(pcWriteBuffer + n, xWriteBufferLen - n, "   ");
                continue;
            }
            if (addr < start || addr >= stop) {
                n += snprintf(pcWriteBuffer + n, xWriteBufferLen - n, "   ");
                continue;
            }

            if (hcn_i2c_probe(adap, addr) > 0)
                n += snprintf(pcWriteBuffer + n, xWriteBufferLen - n, "%02x ", addr);
            else
                n += snprintf(pcWriteBuffer + n, xWriteBufferLen - n, "-- ");

            /* 留余量, 避免溢出 (配置 configCOMMAND_INT_MAX_OUTPUT_SIZE=3000) */
            if ((size_t)n + 16 > xWriteBufferLen) {
                n += snprintf(pcWriteBuffer + n, xWriteBufferLen - n, "\r\n[truncated]\r\n");
                i2c_close(adap);
                return pdFALSE;
            }
        }
        n += snprintf(pcWriteBuffer + n, xWriteBufferLen - n, "\r\n");
    }

    n += snprintf(pcWriteBuffer + n, xWriteBufferLen - n,
        "[i2c] scan done (gt9xx expect: 0x5d on i2c1)\r\n");

    i2c_close(adap);
    return pdFALSE;
}

/**
 * @brief i2c probe 子命令
 */
static BaseType_t prvI2cProbe(char *pcWriteBuffer, size_t xWriteBufferLen,
                              const char *p1, BaseType_t xP1Len,
                              const char *p2, BaseType_t xP2Len)
{
    const char *busname = I2C_CLI_DEFAULT_BUS;
    char busbuf[16] = {0};
    uint8_t addr;
    struct i2c_adapter *adap;
    int ret;

    if (p1 == NULL) {
        snprintf(pcWriteBuffer, xWriteBufferLen,
            "\r\nUsage: i2c probe <addr> [bus]\r\n"
            "  e.g. i2c probe 0x5d i2c1\r\n");
        return pdFALSE;
    }
    addr = (uint8_t)strtol(p1, NULL, 0);

    if (p2) {
        size_t cpy = (size_t)xP2Len < sizeof(busbuf) - 1 ? (size_t)xP2Len : sizeof(busbuf) - 1;
        memcpy(busbuf, p2, cpy);
        busbuf[cpy] = '\0';
        busname = busbuf;
    }

    adap = i2c_open(busname);
    if (adap == NULL) {
        snprintf(pcWriteBuffer, xWriteBufferLen,
            "\r\n[i2c] bus '%s' not found\r\n", busname);
        return pdFALSE;
    }

    ret = hcn_i2c_probe(adap, addr);
    snprintf(pcWriteBuffer, xWriteBufferLen,
        "\r\n[i2c] probe 0x%02X @ %s → %s (ret=%d)\r\n",
        addr, busname, ret > 0 ? "ACK (present)" : "NACK (absent)", ret);

    i2c_close(adap);
    return pdFALSE;
}

/**
 * @brief i2c rd 子命令: 16-bit 寄存器读取
 */
static BaseType_t prvI2cRead(char *pcWriteBuffer, size_t xWriteBufferLen,
                             const char *p1, BaseType_t xP1Len,   /* bus */
                             const char *p2, BaseType_t xP2Len,   /* addr */
                             const char *p3, BaseType_t xP3Len,   /* reg16 */
                             const char *p4, BaseType_t xP4Len)   /* len */
{
    char busbuf[16] = {0};
    uint8_t addr, len = 1, buffer[16] = {0};
    uint16_t reg;
    struct i2c_adapter *adap;
    int ret, i, n = 0;

    if (p1 == NULL || p2 == NULL || p3 == NULL) {
        snprintf(pcWriteBuffer, xWriteBufferLen,
            "\r\nUsage: i2c rd <bus> <addr> <reg16> [len]\r\n"
            "  e.g. i2c rd i2c1 0x5d 0x8140 6   (gt9xx product id)\r\n");
        return pdFALSE;
    }

    size_t cpy = (size_t)xP1Len < sizeof(busbuf) - 1 ? (size_t)xP1Len : sizeof(busbuf) - 1;
    memcpy(busbuf, p1, cpy); busbuf[cpy] = '\0';
    addr = (uint8_t)strtol(p2, NULL, 0);
    reg  = (uint16_t)strtol(p3, NULL, 0);
    if (p4) {
        len = (uint8_t)strtol(p4, NULL, 0);
        if (len > sizeof(buffer)) len = sizeof(buffer);
    }

    adap = i2c_open(busbuf);
    if (adap == NULL) {
        snprintf(pcWriteBuffer, xWriteBufferLen,
            "\r\n[i2c] bus '%s' not found\r\n", busbuf);
        return pdFALSE;
    }

    ret = hcn_i2c_read16(adap, addr, reg, buffer, len);
    if (ret == 2) {
        n += snprintf(pcWriteBuffer + n, xWriteBufferLen - n,
            "\r\n[i2c] rd 0x%02X @ %s reg=0x%04X len=%d\r\n  ",
            addr, busbuf, reg, len);
        for (i = 0; i < len; i++)
            n += snprintf(pcWriteBuffer + n, xWriteBufferLen - n, "%02X ", buffer[i]);
        n += snprintf(pcWriteBuffer + n, xWriteBufferLen - n, "\r\n");
    } else {
        snprintf(pcWriteBuffer, xWriteBufferLen,
            "\r\n[i2c] rd 0x%02X @ %s reg=0x%04X FAILED (ret=%d)\r\n",
            addr, busbuf, reg, ret);
    }

    i2c_close(adap);
    return pdFALSE;
}

/**
 * @brief i2c 命令回调
 */
static BaseType_t prvI2cCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                const char *pcCommandString)
{
    BaseType_t xP1Len = 0, xP2Len = 0, xP3Len = 0, xP4Len = 0, xP5Len = 0;
    const char *p1 = FreeRTOS_CLIGetParameter(pcCommandString, 1, &xP1Len);
    const char *p2 = FreeRTOS_CLIGetParameter(pcCommandString, 2, &xP2Len);
    const char *p3 = FreeRTOS_CLIGetParameter(pcCommandString, 3, &xP3Len);
    const char *p4 = FreeRTOS_CLIGetParameter(pcCommandString, 4, &xP4Len);
    const char *p5 = FreeRTOS_CLIGetParameter(pcCommandString, 5, &xP5Len);

    pcWriteBuffer[0] = '\0';

    if (p1 == NULL) {
        snprintf(pcWriteBuffer, xWriteBufferLen,
            "\r\nUsage:\r\n"
            "  i2c help\r\n"
            "  i2c scan [bus] [start] [stop]   scan (default i2c1, 0x03-0x77)\r\n"
            "  i2c probe <addr> [bus]          probe one address\r\n"
            "  i2c rd <bus> <addr> <reg16> [len]   read 16-bit reg\r\n");
        return pdFALSE;
    }

    if (PARAM_MATCH(p1, xP1Len, "help")) {
        snprintf(pcWriteBuffer, xWriteBufferLen,
            "\r\nI2C debug commands (bus: i2c0/i2c1, gt9xx on i2c1 @0x5d):\r\n"
            "  i2c scan [bus] [start] [stop]   e.g. i2c scan i2c1\r\n"
            "  i2c probe <addr> [bus]          e.g. i2c probe 0x5d i2c1\r\n"
            "  i2c rd <bus> <addr> <reg16> [len] e.g. i2c rd i2c1 0x5d 0x8140 6\r\n"
            "probe = 1-byte read (non-destructive, DW rejects len=0)\r\n");
        return pdFALSE;
    }

    if (PARAM_MATCH(p1, xP1Len, "scan")) {
        return prvI2cScan(pcWriteBuffer, xWriteBufferLen,
                          p2, xP2Len, p3, xP3Len, p4, xP4Len);
    }

    if (PARAM_MATCH(p1, xP1Len, "probe")) {
        return prvI2cProbe(pcWriteBuffer, xWriteBufferLen,
                           p2, xP2Len, p3, xP3Len);
    }

    if (PARAM_MATCH(p1, xP1Len, "rd")) {
        return prvI2cRead(pcWriteBuffer, xWriteBufferLen,
                          p2, xP2Len, p3, xP3Len, p4, xP4Len, p5, xP5Len);
    }

    snprintf(pcWriteBuffer, xWriteBufferLen,
        "\r\nUnknown '%.*s'. Try: help/scan/probe/rd\r\n",
        (int)xP1Len, p1);
    return pdFALSE;
}

static const CLI_Command_Definition_t xI2cCommand =
{
    "i2c",
    "\r\ni2c <sub-cmd> [args]:\r\n"
    "  i2c scan [bus] [start] [stop]   scan bus (default i2c1)\r\n"
    "  i2c probe <addr> [bus]          probe address\r\n"
    "  i2c rd <bus> <addr> <reg16> [len]   read 16-bit register\r\n",
    prvI2cCommand,
    -1
};

int hcn_i2c_cli_init(void)
{
    FreeRTOS_CLIRegisterCommand(&xI2cCommand);
    printf("\r\n[CLI] I2C debug commands registered (try: i2c scan i2c1)\r\n");
    return 0;
}

#endif /* HCN_I2C_DEBUG_ENABLE */
