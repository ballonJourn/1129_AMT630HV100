/**
 * @file hcn_lin_cli.c
 * @brief LIN 软件注入调试命令 - 注册到 FreeRTOS+CLI 框架
 *
 * 无需 LIN 总线硬件:构造 SWB_01(0x31) 数据场直接喂 lin_sig_rx_process(),
 * 跑通"信号解码→key识别→事件分发"全链路。需 HCN_LIN_DEBUG_ENABLE。
 *
 * 使用方式(串口终端输入后回车):
 *   lin raw on              注册 slot4 日志回调,打印 [linkey] 事件
 *   lin raw off             卸载 slot4 日志回调
 *   lin inject <key>        构造 SWB_01 帧,指定按键 2bit 置 1 注入(模拟单键按压)
 *   lin release             注入全 0 帧,触发所有按下键的 RELEASE
 *   lin sig <id> <val>      跳过解码,直接喂 hcn_lin_key_on_signal(id,val)
 *   lin frame <up to 8 hex> 喂任意 8 字节 0x31 帧(测多键同按/自定义位组合)
 *   lin state               打印 key 框架各键 pressed/toggle 状态
 *
 *   <key>: up down left right confirm prev next ans hangup
 *          scrollup scrolldown scrollok beam ac back media home mute
 *
 * @date 2026/09/16
 */

#include <FreeRTOS.h>
#include <stdbool.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <stdint.h>
#include "config/hcn_config.h"
#include "debug_cli/hcn_lin_cli.h"

#ifdef HCN_LIN_DEBUG_ENABLE

#include "lin_module/hcn_lin_sig.h"
#include "key_module/hcn_lin_key.h"
#include "FreeRTOS_CLI.h"

#define LIN_SWB_FRAME_ID   (0x31u)
#define LIN_SWB_FRAME_LEN  (8u)

/**
 * @brief 参数匹配宏:FreeRTOS_CLIGetParameter 返回的指针不以 '\0' 结尾,
 *        须同时比较长度与内容
 */
#define PARAM_MATCH(param, paramLen, keyword) \
    ((paramLen) == (BaseType_t)strlen(keyword) && \
     strncmp((param), (keyword), (paramLen)) == 0)

/* key 名 → 信号ID + 起始位(2bit瞬态字段,值1=Press);位定义见 hcn_lin_key.h */
typedef struct {
    const char *name;
    uint8_t  sig_id;
    uint16_t start_bit;
} lin_key_map_t;

static const lin_key_map_t g_key_map[] = {
    {"up",         LIN_SIG_DIR_UP,         6},
    {"down",       LIN_SIG_DIR_DOWN,       0},
    {"left",       LIN_SIG_DIR_LEFT,       4},
    {"right",      LIN_SIG_DIR_RIGHT,      2},
    {"confirm",    LIN_SIG_CONFIRM,        12},
    {"prev",       LIN_SIG_PREV_TRACK,     20},
    {"next",       LIN_SIG_NEXT_TRACK,     22},
    {"ans",        LIN_SIG_PHONE_ANSWER,   16},
    {"hangup",     LIN_SIG_PHONE_HANGUP,   18},
    {"scrollup",   LIN_SIG_SCROLL_UP,      24},
    {"scrolldown", LIN_SIG_SCROLL_DOWN,    26},
    {"scrollok",   LIN_SIG_SCROLL_OK,      28},
    {"beam",       LIN_SIG_HIGH_LOW_BEAM,  32},
    {"ac",         LIN_SIG_AC,             34},
    {"back",       LIN_SIG_BACK,           36},
    {"media",      LIN_SIG_MEDIA,          40},
    {"home",       LIN_SIG_HOME,           42},
    {"mute",       LIN_SIG_MUTE,           44},
};
#define KEY_MAP_CNT  (sizeof(g_key_map) / sizeof(g_key_map[0]))

static bool g_log_registered = false;

/* ------------------------------------------------------------------ */
static const lin_key_map_t *key_lookup(const char *s, BaseType_t len)
{
    uint32_t i;
    for (i = 0; i < KEY_MAP_CNT; i++) {
        if ((BaseType_t)strlen(g_key_map[i].name) == len &&
            strncmp(s, g_key_map[i].name, len) == 0) {
            return &g_key_map[i];
        }
    }
    return NULL;
}

/* ------------------------------------------------------------------ */
static const char *evt_name(lin_key_event_t ev)
{
    switch (ev) {
    case LIN_KEY_EVT_PRESS:      return "PRESS";
    case LIN_KEY_EVT_RELEASE:    return "RELEASE";
    case LIN_KEY_EVT_SHORT_PR:   return "SHORT_PR";
    case LIN_KEY_EVT_LONG_PR:    return "LONG_PR";
    case LIN_KEY_EVT_TOGGLE_ON:  return "TOGGLE_ON";
    case LIN_KEY_EVT_TOGGLE_OFF: return "TOGGLE_OFF";
    case LIN_KEY_EVT_SCROLL_CW:  return "SCROLL_CW";
    case LIN_KEY_EVT_SCROLL_CCW: return "SCROLL_CCW";
    case LIN_KEY_EVT_VALUE:      return "VALUE";
    default:                     return "?";
    }
}

/* slot4 日志回调:同步在 inject 调用链中执行,直接 printf 到调试串口 */
static void lin_key_log_cb(lin_key_id_t id, lin_key_event_t ev, uint8_t value)
{
    printf("\r\n[linkey] id=%-2d ev=%d(%-10s) val=%d",
           (int)id, (int)ev, evt_name(ev), value);
}

/* ------------------------------------------------------------------ */
/* 构造单键帧:指定键 2bit 置 val,其余清 0 */
static void lin_build_single(const lin_key_map_t *k, uint8_t val,
                             uint8_t *data)
{
    memset(data, 0, LIN_SWB_FRAME_LEN);
    lin_sig_set(data, k->start_bit, 2, val);
}

/* 注入一帧到信号层(走完整位序解码→key识别链路) */
static void lin_inject_frame(const uint8_t *data)
{
    lin_sig_rx_process(LIN_SWB_FRAME_ID, data, LIN_SWB_FRAME_LEN);
}

/* ------------------------------------------------------------------ */
static BaseType_t prvLinCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                const char *pcCommandString)
{
    BaseType_t xP1Len = 0, xP2Len = 0;
    const char *p1 = FreeRTOS_CLIGetParameter(pcCommandString, 1, &xP1Len);
    const char *p2 = FreeRTOS_CLIGetParameter(pcCommandString, 2, &xP2Len);
    int n = 0;

    pcWriteBuffer[0] = '\0';

    if (p1 == NULL) {
        snprintf(pcWriteBuffer, xWriteBufferLen,
            "\r\nUsage:\r\n"
            "  lin raw on|off        Toggle slot4 [linkey] event log\r\n"
            "  lin inject <key>      Inject single key press (SWB_01)\r\n"
            "  lin release           Inject all-zero frame (release all)\r\n"
            "  lin sig <id> <val>    Feed hcn_lin_key_on_signal directly\r\n"
            "  lin frame <8 hex>     Inject raw 8-byte 0x31 frame\r\n"
            "  lin state             Show key pressed/toggle state\r\n"
            "  keys: up down left right confirm prev next ans hangup\r\n"
            "        scrollup scrolldown scrollok beam ac back media home mute\r\n");
        return pdFALSE;
    }

    /* lin raw on|off */
    if (PARAM_MATCH(p1, xP1Len, "raw")) {
        if (p2 == NULL) {
            snprintf(pcWriteBuffer, xWriteBufferLen,
                "\r\nUsage: lin raw on|off  (cur: %s)\r\n",
                g_log_registered ? "ON" : "OFF");
            return pdFALSE;
        }
        if (PARAM_MATCH(p2, xP2Len, "on")) {
            hcn_lin_key_register(4, lin_key_log_cb);
            g_log_registered = true;
            snprintf(pcWriteBuffer, xWriteBufferLen,
                "\r\nLIN: slot4 log cb registered (events ON)\r\n");
        } else if (PARAM_MATCH(p2, xP2Len, "off")) {
            hcn_lin_key_unregister(4);
            g_log_registered = false;
            snprintf(pcWriteBuffer, xWriteBufferLen,
                "\r\nLIN: slot4 log cb unregistered (events OFF)\r\n");
        } else {
            snprintf(pcWriteBuffer, xWriteBufferLen,
                "\r\nUnknown '%.*s'. Try: on / off\r\n", (int)xP2Len, p2);
        }
        return pdFALSE;
    }

    /* lin inject <key> */
    if (PARAM_MATCH(p1, xP1Len, "inject")) {
        if (p2 == NULL) {
            snprintf(pcWriteBuffer, xWriteBufferLen,
                "\r\nUsage: lin inject <key>  (see key list in `lin`)\r\n");
            return pdFALSE;
        }
        const lin_key_map_t *k = key_lookup(p2, xP2Len);
        if (k == NULL) {
            snprintf(pcWriteBuffer, xWriteBufferLen,
                "\r\nUnknown key '%.*s'. See `lin` help.\r\n", (int)xP2Len, p2);
            return pdFALSE;
        }
        uint8_t data[LIN_SWB_FRAME_LEN];
        lin_build_single(k, 1u, data);   /* value 1 = Press */
        lin_inject_frame(data);
        snprintf(pcWriteBuffer, xWriteBufferLen,
            "\r\nLIN: injected SWB_01 frame, key='%s' (sig=%u bit=%u) press\r\n",
            k->name, k->sig_id, k->start_bit);
        return pdFALSE;
    }

    /* lin release */
    if (PARAM_MATCH(p1, xP1Len, "release")) {
        uint8_t data[LIN_SWB_FRAME_LEN];
        memset(data, 0, LIN_SWB_FRAME_LEN);
        lin_inject_frame(data);
        snprintf(pcWriteBuffer, xWriteBufferLen,
            "\r\nLIN: injected all-zero frame (release all)\r\n");
        return pdFALSE;
    }

    /* lin sig <id> <val> */
    if (PARAM_MATCH(p1, xP1Len, "sig")) {
        if (p2 == NULL) {
            snprintf(pcWriteBuffer, xWriteBufferLen,
                "\r\nUsage: lin sig <id> <val>  (id=LIN_SIG_*, val 0/1)\r\n");
            return pdFALSE;
        }
        BaseType_t xP3Len = 0;
        const char *p3 = FreeRTOS_CLIGetParameter(pcCommandString, 3, &xP3Len);
        if (p3 == NULL) {
            snprintf(pcWriteBuffer, xWriteBufferLen,
                "\r\nUsage: lin sig <id> <val>\r\n");
            return pdFALSE;
        }
        int sig_id = atoi(p2);
        int val = atoi(p3);
        hcn_lin_key_on_signal((uint8_t)sig_id, (uint8_t)val);
        snprintf(pcWriteBuffer, xWriteBufferLen,
            "\r\nLIN: hcn_lin_key_on_signal(id=%d, val=%d)\r\n", sig_id, val);
        return pdFALSE;
    }

    /* lin frame <up to 8 hex> */
    if (PARAM_MATCH(p1, xP1Len, "frame")) {
        uint8_t data[LIN_SWB_FRAME_LEN] = {0};
        int cnt = 0;
        BaseType_t plen = 0;
        /* 参数 2..9 视为 hex 字节 */
        for (int i = 2; i <= 9; i++) {
            const char *pp = FreeRTOS_CLIGetParameter(pcCommandString, i, &plen);
            if ((pp == NULL) || (plen == 0)) {
                break;
            }
            /* strtoul 读到非 hex 字符(空格)即停;参数不以 \0 结尾但中间有空格分隔 */
            char tmp[8] = {0};
            size_t cpy = (size_t)plen < sizeof(tmp) - 1 ? (size_t)plen : sizeof(tmp) - 1;
            memcpy(tmp, pp, cpy);
            data[cnt++] = (uint8_t)strtoul(tmp, NULL, 16);
        }
        if (cnt == 0) {
            snprintf(pcWriteBuffer, xWriteBufferLen,
                "\r\nUsage: lin frame <b0> <b1> ... <b7>  (hex)\r\n"
                "  e.g. lin frame 01 00 00 00 00 00 00 00  (down=press)\r\n");
            return pdFALSE;
        }
        lin_inject_frame(data);
        n = snprintf(pcWriteBuffer, xWriteBufferLen,
            "\r\nLIN: injected 0x31 frame (%d bytes):", cnt);
        for (int i = 0; i < cnt; i++) {
            n += snprintf(pcWriteBuffer + n, xWriteBufferLen - n, " %02X", data[i]);
        }
        n += snprintf(pcWriteBuffer + n, xWriteBufferLen - n, "\r\n");
        (void)n;
        return pdFALSE;
    }

    /* lin state */
    if (PARAM_MATCH(p1, xP1Len, "state")) {
        n = snprintf(pcWriteBuffer, xWriteBufferLen,
            "\r\n--- LIN key state (slot4 log: %s) ---\r\n",
            g_log_registered ? "ON" : "OFF");
        for (int id = (int)LIN_KEY_ID_DIR_UP; id < (int)LIN_KEY_ID_MAX; id++) {
            uint8_t pressed = 0, toggle = 0;
            hcn_lin_key_get_state((lin_key_id_t)id, &pressed, &toggle);
            if (pressed || toggle) {
                n += snprintf(pcWriteBuffer + n, xWriteBufferLen - n,
                    "  id=%-2d pressed=%d toggle=%d\r\n", id, pressed, toggle);
            }
        }
        n += snprintf(pcWriteBuffer + n, xWriteBufferLen - n,
            "  (only pressed/toggle keys shown; scroll wheel is transient)\r\n");
        (void)n;
        return pdFALSE;
    }

    snprintf(pcWriteBuffer, xWriteBufferLen,
        "\r\nUnknown '%.*s'. Try: raw/inject/release/sig/frame/state\r\n",
        (int)xP1Len, p1);
    return pdFALSE;
}

static const CLI_Command_Definition_t xLinCommand =
{
    "lin",
    "\r\nlin <sub-cmd> [args]:\r\n"
    "  lin raw on|off        Toggle [linkey] event log\r\n"
    "  lin inject <key>      Inject single key press\r\n"
    "  lin release           Release all keys\r\n"
    "  lin sig <id> <val>    Feed key signal directly\r\n"
    "  lin frame <8 hex>     Inject raw 0x31 frame\r\n"
    "  lin state             Show key state\r\n",
    prvLinCommand,
    -1
};

int hcn_lin_cli_init(void)
{
    FreeRTOS_CLIRegisterCommand(&xLinCommand);
    printf("\r\n[CLI] LIN software-inject commands registered\r\n");
    return 0;
}

#endif /* HCN_LIN_DEBUG_ENABLE */
