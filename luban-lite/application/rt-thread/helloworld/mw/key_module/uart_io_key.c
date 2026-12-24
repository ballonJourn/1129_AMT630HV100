#include <stddef.h>
#include <stdbool.h>
#include <string.h>
#include <rtthread.h>
#include "uart_io_key.h"

#if defined(MW_UART_COMM_ENABLE) && MW_UART_IO_KEY_ENABLE

#include "key_common.h"
#include "app_log.h"

#define UART_IO_KEY_LONG_PRESS_MS (2500)  ///< 长按时间(ms), 与现有按键模块一致
#define UART_IO_KEY_NUM           (4)

typedef struct {
    uint8_t     short_event;  ///< 短按事件
    uint8_t     long_event;   ///< 长按事件
    const char *name;         ///< 日志名
} uart_io_key_map_t;

///< 下标与 0x000D 数据字节顺序一一对应(up, mode, set, back)
static const uart_io_key_map_t key_map[UART_IO_KEY_NUM] = {
    [UART_IO_KEY_IDX_MODE] = { MODE_KEY_SHORT_PR, MODE_KEY_LONG_PR, "mode" },
    [UART_IO_KEY_IDX_SET]  = { SET_KEY_SHORT_PR,  SET_KEY_LONG_PR,  "set"  },
    [UART_IO_KEY_IDX_UP]   = { UP_KEY_SHORT_PR,   UP_KEY_LONG_PR,   "up"   },
    [UART_IO_KEY_IDX_BACK] = { BACK_KEY_SHORT_PR, BACK_KEY_LONG_PR, "back" },
};

typedef struct {
    uint8_t   pressed;     ///< 上一帧的按下状态
    rt_tick_t press_tick;  ///< 按下沿时刻(取帧接收时刻), 用于长按计时
    bool      long_sent;   ///< 长按事件是否已发出
} uart_io_key_state_t;

///< 投递到按键线程的消息: 4 字节状态 + 帧接收时刻
typedef struct {
    uint8_t   state[UART_IO_KEY_DATA_LEN];
    rt_tick_t tick;
} uart_io_key_msg_t;

static uart_io_key_state_t key_state[UART_IO_KEY_NUM];
static rt_mq_t g_uart_key_mq = RT_NULL;
static rt_thread_t g_uart_key_tid = RT_NULL;

static void uart_io_key_process_one(uint8_t idx, uint8_t pressed, rt_tick_t tick) {
    uart_io_key_state_t *st = &key_state[idx];
    const uart_io_key_map_t *map = &key_map[idx];

    if (pressed) {
        if (!st->pressed) {
            ///< 按下沿: 只记时刻, 短按留到松开时判定
            st->press_tick = tick;
            st->long_sent = false;
        } else if (!st->long_sent &&
                   (tick - st->press_tick) >=
                       rt_tick_from_millisecond(UART_IO_KEY_LONG_PRESS_MS)) {
            ///< 持续按下达到长按时间: 发一次长按, 松开时不再发短按
            st->long_sent = true;
            rt_log_info("uart io key %s long press\n", map->name);
            send_key_event(map->long_event);
        }
    } else if (st->pressed) {
        ///< 松开: 未触发长按则补发短按
        if (!st->long_sent) {
            rt_log_info("uart io key %s short press\n", map->name);
            send_key_event(map->short_event);
        }
    }

    st->pressed = pressed;
}

static void uart_io_key_process(const uint8_t *key_data, rt_tick_t tick) {
    for (uint8_t i = 0; i < UART_IO_KEY_NUM; i++) {
        uart_io_key_process_one(i, key_data[i] ? 1 : 0, tick);
    }
}

static void uart_io_key_thread(void *param) {
    uart_io_key_msg_t msg;

    for (;;) {
        if (rt_mq_recv(g_uart_key_mq, &msg, sizeof(msg),
                       RT_WAITING_FOREVER) != RT_EOK) {
            continue;
        }
        uart_io_key_process(msg.state, msg.tick);
    }
}

int uart_io_key_init(void) {
    if (g_uart_key_mq != RT_NULL) {
        return 0;
    }

    memset(key_state, 0, sizeof(key_state));

    g_uart_key_mq = rt_mq_create("uart_key", sizeof(uart_io_key_msg_t),
                                 UART_IO_KEY_QUEUE_LEN, RT_IPC_FLAG_PRIO);
    if (g_uart_key_mq == RT_NULL) {
        rt_log_error("create uart io key mq failed.\n");
        return -1;
    }

    g_uart_key_tid = rt_thread_create("uart_key",
                                      uart_io_key_thread,
                                      RT_NULL,
                                      UART_IO_KEY_TASK_STACK,
                                      UART_IO_KEY_TASK_PRIORITY,
                                      10);
    if (g_uart_key_tid == RT_NULL) {
        rt_log_error("create uart io key thread failed.\n");
        rt_mq_delete(g_uart_key_mq);
        g_uart_key_mq = RT_NULL;
        return -1;
    }
    rt_thread_startup(g_uart_key_tid);

    rt_log_info("uart io key init ok!\n");

    return 0;
}

void uart_io_key_add_task(const uint8_t *key_data, uint16_t len) {
    uart_io_key_msg_t msg;

    if ((g_uart_key_mq == RT_NULL) || (key_data == NULL) ||
        (len < UART_IO_KEY_DATA_LEN)) {
        return;
    }

    memcpy(msg.state, key_data, UART_IO_KEY_DATA_LEN);
    msg.tick = rt_tick_get();

    ///< 队列满时丢弃本帧, 周期上报下周期会重新带上最新状态
    if (rt_mq_send(g_uart_key_mq, &msg, sizeof(msg)) != RT_EOK) {
        rt_log_error("uart io key mq full, dropped.\n");
    }
}

#endif