#ifndef __KEY_INJECT_H__
#define __KEY_INJECT_H__

/* 串口按键注入（调试用）：在没有接按键硬件 / CAN 按键帧的板子上，用 msh 命令
 * 触发和真按键同一条路径的事件：send_key_event() -> button_manager_event()。
 * 本文件只做"名字 -> 事件码"的解析，不依赖 RT-Thread，主机上可单测。 */

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 按键名转事件码（不区分大小写）。成功返回 0 并写 *event，名字不认识返回 -1。
 *   up                 UP_KEY_SHORT_PR
 *   down | mode        MODE_KEY_SHORT_PR   （界面里的"下一项/下一页"）
 *   set  | enter | ok  SET_KEY_SHORT_PR
 *   back               BACK_KEY_SHORT_PR
 *   home               HOME_KEY_SHORT_PR
 *   setl               SET_KEY_LONG_PR     （长按 SET：挂断）
 *   backl              BACK_KEY_LONG_PR    （长按 BACK）*/
int key_inject_parse(const char *name, uint8_t *event);

/* 一行用法说明，供命令打印 */
const char *key_inject_usage(void);

#ifdef __cplusplus
}
#endif

#endif
