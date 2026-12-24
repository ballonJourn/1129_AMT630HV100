/*
 * bt_module 内部接口 (不对外):
 *   - bt_module.c        : 协议栈拉起/休眠 + AT 指令封装
 *   - bt_module_parse.c  : rx_queue 指示解析 + 状态机 + 槽位发布
 *   - bt_module_phonebook.c : PBAP 电话簿存储
 *   - bt_module_callLog.c   : PBAP 通话记录存储
 */

#ifndef __BT_MODULE_INTERNAL_H__
#define __BT_MODULE_INTERNAL_H__

#ifdef __cplusplus
extern "C" {
#endif

#include "bt_module.h"

/**
 * @brief 解析一条 rx_queue 指示
 * @param msg 以 '\0' 结尾的消息, 形如 "\r\nXX<payload>\r\n"
 * @note  会就地修改 msg (0xFF 分隔符替换为 '\0')
 */
void bt_module_parse_urc(char *msg);

/**
 * @brief 周期轮询电话簿自动同步状态机 (在 rx 线程里以 200ms 周期调用)
 */
void bt_module_parse_poll(void);

/**
 * @brief AT 层下发开关命令后同步解析层状态
 */
void bt_module_parse_set_powered(int on);

/**
 * @brief 上层请求重新同步电话簿 (清空旧数据并进入延迟同步状态机)
 * @return 0: 已受理 -1: 协议栈未就绪
 */
int bt_module_parse_phonebook_sync_start(void);

/**
 * @brief 上层请求同步通话记录 (下发 AT#PK)
 * @return 0: 已受理 -1: 协议栈未就绪/未连接
 */
int bt_module_parse_calllog_sync_start(void);

/* ---------------- 电话簿存储 ---------------- */

/** 清空并释放电话簿缓存 */
void bt_module_phonebook_reset(void);

/** 追加一条电话簿条目(名字重复、号码不同会展开成多条) */
void bt_module_phonebook_add(const char *name, const char *number);

/** 当前已存条目数 */
int bt_module_phonebook_count(void);

/* ---------------- 通话记录存储 ---------------- */

/** 清空并释放通话记录缓存 */
void bt_module_calllog_reset(void);

/** 追加一条通话记录(号码为空直接丢弃) */
void bt_module_calllog_add(uint8_t type, const char *name, const char *number,
                           const char *datetime);

/** 当前已存条目数 */
int bt_module_calllog_count(void);

#ifdef __cplusplus
}
#endif //__cplusplus

#endif // __BT_MODULE_INTERNAL_H__
