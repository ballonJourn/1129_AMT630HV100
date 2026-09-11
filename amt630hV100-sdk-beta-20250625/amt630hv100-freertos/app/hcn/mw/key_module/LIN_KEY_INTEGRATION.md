# LIN 方向盘按键识别框架 — 接入说明

## 新增文件（明文，已落盘）

| 路径 | 说明 |
|------|------|
| `key_module/hcn_lin_key.h` | 枚举 `lin_key_id_t`(2..18)、`lin_key_event_t`、5 槽位回调注册 API、`hcn_lin_key_init()` / `hcn_lin_key_on_signal()` |
| `key_module/hcn_lin_key.c` | 信号 → 按键映射表、边缘/自锁/滚轮检测、5 槽位分发、调用 `hcn_key_common_emit_key_event()` 转发到 key_module 既有通路 |

> 喇叭（逻辑 ID=1）为硬线，不在 LIN 框架范围内，已跳过。
> 媒体（16）、静音（18）、电话接听（8）、电话挂断（10）按"自锁 toggle"处理；
> 右侧滚轮（11）按 8-bit 自由计数差分判断 CW/CCW；滚轮按下（12）按普通瞬态键处理。

## 需要用户在 IAR 内对 TSD 加密文件做的修改

### 1) `hcn_key_common.h` — 暴露转发入口原型

在头文件末尾（`#endif` 之前）补一行：

```c
extern void hcn_key_common_emit_key_event(uint8_t key_id,
                                          uint8_t event,
                                          uint8_t value);
```

> 若现有符号名不是 `hcn_key_common_emit_key_event`，请保持与 .c 中已有
> 发射函数名一致，并同步修改 `hcn_lin_key.c` 第 34 行的 `extern` 声明。

### 2) `hcn_mw_init.c` — 注册 LIN 按键模块

```c
#include "hcn_lin_key.h"   // 新增

void hcn_mw_init(void)
{
    ...
    hcn_lin_key_init();     // 新增：放在其它 key 模块 init 之后
    ...
}
```

### 3) 在 LIN 接收链路哪里引入 `hcn_lin_key_on_signal()`

#### 3.1 LIN 接收链路的三层结构

`lin_module` 内部接收路径分三层：

```
[hcn_lin_core.c]    原始帧收发 / UART-DMA / 字节场校验
       ↓  解出 (PID, data[8])
[hcn_lin_sig.c]     信号解码层：按 LDF 把 data[] 拆成逻辑信号 (sig_id, value)
       ↓  解出 (sig_id, value)
[hcn_lin_master.c]  调度表 / 周期任务 / 睡眠唤醒
```

`hcn_lin_key_on_signal()` 的入参是**逻辑信号** `(sig_id, value)`，因此最自然的
挂点就是 `hcn_lin_sig.c` 里"刚解出一个信号"的位置——既不用关心字节序、PID
映射（那是 core 层的事），也不用关心调度周期（那是 master 层的事）。

#### 3.2 三个候选挂点（按优先级排序）

| 优先级 | 挂点位置 | 触发时机 | 推荐度 |
|--------|---------|---------|--------|
| ★★★ | `hcn_lin_sig.c` 中方向盘 ECU 对应解码函数的末尾（例如 `decode_steer_wheel_signals()` 或类似函数） | 每收到一帧方向盘 ECU 的无条件帧，解出 N 个信号 | **首选**：信号语义最清晰，一次帧可批量调用多次 `hcn_lin_key_on_signal()` |
| ★★☆ | `hcn_lin_sig.c` 的统一信号分发函数（类似 `hcn_lin_sig_on_rx(pid, data)` 的 switch-case 末尾） | 所有信号统一入口 | 适合信号数量少、集中维护的场景 |
| ★☆☆ | `hcn_lin_master.c` 的调度 tick 末尾（例如 `hcn_lin_master_schedule_tick()` 末尾） | 每个调度表周期结束时 | 仅当信号层不暴露单信号回调时作为兜底 |

#### 3.3 首选挂点示例（hcn_lin_sig.c 内）

在 IAR 里打开 `hcn_lin_sig.c`，找到方向盘 ECU 对应的解码函数（函数名通常
含 `steer` / `sws` / `button` 等关键字），在函数末尾按如下方式追加：

```c
#include "hcn_lin_key.h"   /* 新增 include，放在文件头 */

/* 在解码函数末尾，每解出一个信号就回调一次 */
static void decode_steer_wheel_signals(const uint8_t data[8])
{
    ... /* 原有的位域/字节解析 */

    /* 新增：把解出的信号喂给 LIN 按键识别框架 */
    hcn_lin_key_on_signal(LIN_SIG_DIR_UP,        (data[0] >> 0) & 0x01);
    hcn_lin_key_on_signal(LIN_SIG_DIR_DOWN,      (data[0] >> 1) & 0x01);
    hcn_lin_key_on_signal(LIN_SIG_DIR_LEFT,      (data[0] >> 2) & 0x01);
    hcn_lin_key_on_signal(LIN_SIG_DIR_RIGHT,     (data[0] >> 3) & 0x01);
    hcn_lin_key_on_signal(LIN_SIG_CONFIRM,       (data[0] >> 4) & 0x01);
    hcn_lin_key_on_signal(LIN_SIG_PREV_TRACK,    (data[0] >> 5) & 0x01);
    hcn_lin_key_on_signal(LIN_SIG_NEXT_TRACK,    (data[0] >> 6) & 0x01);
    hcn_lin_key_on_signal(LIN_SIG_PHONE_ANSWER,  (data[0] >> 7) & 0x01);
    hcn_lin_key_on_signal(LIN_SIG_PHONE_HANGUP,  (data[1] >> 0) & 0x01);
    hcn_lin_key_on_signal(LIN_SIG_SCROLL_R,       data[2]);        /* 自由计数 */
    hcn_lin_key_on_signal(LIN_SIG_SCROLL_R_PRESS,(data[3] >> 0) & 0x01);
    hcn_lin_key_on_signal(LIN_SIG_HIGH_LOW_BEAM, (data[3] >> 1) & 0x01);
    hcn_lin_key_on_signal(LIN_SIG_AC,            (data[3] >> 2) & 0x01);
    hcn_lin_key_on_signal(LIN_SIG_BACK,          (data[3] >> 3) & 0x01);
    hcn_lin_key_on_signal(LIN_SIG_MEDIA,         (data[3] >> 4) & 0x01);
    hcn_lin_key_on_signal(LIN_SIG_HOME,          (data[3] >> 5) & 0x01);
    hcn_lin_key_on_signal(LIN_SIG_MUTE,          (data[3] >> 6) & 0x01);
}
```

> ⚠️ 上面 `data[0..3]` 的位域是**占位示意**，真实位域必须按项目 LIN 网络
> 描述文件（.XLS / .LDF）中的定义替换。`LIN_SIG_*` 宏也需要与
> `hcn_lin_key.c` 顶部的占位值对齐到真实信号 ID。

#### 3.4 兜底挂点（仅当 3.3 不可行时）

如果 `hcn_lin_sig.c` 没有暴露单信号解码函数（例如信号直接在 master 调度
里被消费），则在 `hcn_lin_master.c` 的调度 tick 末尾追加：

```c
#include "hcn_lin_key.h"

void hcn_lin_master_schedule_tick(void)
{
    ... /* 原有调度逻辑 */

    /* 兜底：把本周期收到的方向盘相关信号批量喂给按键框架 */
    hcn_lin_key_on_signal(LIN_SIG_DIR_UP,    g_steer_signals.dir_up);
    hcn_lin_key_on_signal(LIN_SIG_DIR_DOWN,  g_steer_signals.dir_down);
    /* ... 其余 15 个信号同理 ... */
}
```

**注意**：兜底挂点要求 master 层已经持有每帧信号的最新值（`g_steer_signals`
之类的全局/静态结构）。如果 master 层没有缓存，则必须回到 3.3 的首选挂点。

### 4) `LIN_SIG_*` 信号 ID 占位

`hcn_lin_key.c` 顶部的 `LIN_SIG_*` 宏（0x10..0x20）均为占位值。
请根据项目 LIN 网络描述文件（.XLS / .LDF）中的真实信号 ID 替换，
或在 `board.h` / `hcn_config.h` / lin_module 头文件中统一定义后再 include。

### 5) IAR 工程文件 (.ewp)

把 `hcn_lin_key.c` 加入 `key_module` group，使 IAR 参与编译链接。

## 回调槽位（5 个）用法建议

| slot | 推荐订阅者 |
|------|-----------|
| 0    | UI / AWTK 主页面（默认） |
| 1    | 快捷设置弹窗（high/low beam、AC 触发） |
| 2    | 媒体/蓝牙音频服务 |
| 3    | 电话服务（HFP） |
| 4    | 日志/诊断记录 |

注册示例：

```c
hcn_lin_key_register(0, ui_on_lin_key);
hcn_lin_key_register(2, bt_audio_on_lin_key);
```
