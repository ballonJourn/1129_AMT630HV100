# D211 LVGL v9.1 UI — PC 模拟器

在电脑上直接运行 `luban-lite/packages/artinchip/lvgl-ui/aic_demo/ui_builder`（1024x600）这套**现有**界面，
用鼠标当触摸屏。不修改仓库里的任何文件，只读取它。

## 用 VS Code Remote / SSH 连远程机器时（看不到窗口？用这个）
SDL 窗口会开在**远端机器的桌面**上，你本地看不到。改用网页模式：

    bash run_web.sh            # 默认端口 8765
    # 然后在你本地浏览器打开 http://localhost:8765

VS Code 会在『端口 / PORTS』面板里自动转发该端口；没有出现就手动添加 8765。
网页里有按键按钮和车速滑块，键盘也可以用（↑ ↓ Enter Backspace H）。按住 SET/BACK ≥0.6 秒 = 长按。
只监听 127.0.0.1，不对外开放。

**网页里点屏幕（触摸屏虚拟按键）**：网页模式没有 SDL 窗口，鼠标点击到不了 LVGL，所以浏览器把画布上的点击坐标转发给模拟器当触摸屏用，
可以直接用鼠标点画面右边缘的虚拟按键（`custom.h` 的宏 `TOUCH_SCREEN`，见下面「屏幕虚拟按键」）。由宏 `SIM_WEB_POINTER` 控制，默认编进来：
- 关掉：`WEB_POINTER=0 FORCE=1 bash build.sh && bash link.sh`（切换宏之后要 `FORCE=1` 全量重编，build.sh 不跟踪这个宏）。
- 原理：浏览器 `pointerdown / pointermove / pointerup` → 请求 `/ptr?x=<0..1023>&y=<0..599>&d=<1 按下 | 0 松开>`（请求在浏览器里排队按序发，免得松开先到）
  → `pc_web.c` 放进事件队列（`speed` 字段借来放坐标 `(y<<16)|x`）→ `pc_main.c` 的 `web_events()` 更新注入式指针（`g_ptr_*`）→ 一个 LVGL 指针输入设备读它。
  脚本里的 `TAP` / `HOLD` 用的是同一个注入式指针。
- 不用浏览器也能验证：`curl "http://127.0.0.1:8765/ptr?x=988&y=242&d=1"`，再 `d=0`，就是按下松开 DOWN 键（`bash tests/test_vkeys.sh` 里有这个用例）。
- 这条路径只给 VS Code Remote 的网页模式用；板子上走的是真触摸屏，和这里无关。每秒约 10 帧，画面不变时不传输；`SIM_WEB_FPS=5 bash run_web.sh` 可降帧率。

## 依赖（Ubuntu）
    sudo apt install build-essential libsdl2-dev libfreetype-dev python3-pil

## 用法（在本仓库 D211 分支里）
    git pull
    cd tools/d211_pc_sim
    bash setup.sh                      # 一次性：建 /rodata /data /temp（需要 sudo）
    bash build.sh && bash link.sh      # 生成 ./sim
    bash run.sh                        # 开窗口运行，鼠标=触摸屏
    bash shot.sh 16000 /tmp/home.png   # 无界面：等 16 秒后截图

默认使用仓库根目录下的 `luban-lite`；换位置时用 `LUBAN_ROOT=... bash build.sh`。

开机动画和自检约需 10 秒，之后进入主页。

## 按键（对应仪表按键，见 view/button_manager.c）
| 键盘 | 仪表按键 | 说明 |
|---|---|---|
| ↑ | UP | |
| ↓ | MODE | 在 UI 里充当“下” |
| Enter / 空格 | SET | 确认；按住 ≥600ms = 长按 SET |
| Backspace / Esc | BACK | 按住 ≥600ms = 长按 BACK |
| H | HOME | |

注意：**车速不为 0 时主页的 SET 不会进菜单**（应用逻辑，行驶中禁止进设置）。演示车速默认 60，
用脚本里的 `SPEED=0` 先把车速置 0，或改 `pc_stubs.c` 的 `sim_demo_data_init()`。

## 无界面按键脚本 + 逐页截图
    bash script.sh "15000:SPEED=0,16000:SET,17500:SHOT=menu,18500:EXIT"
    python3 raw2png.py /tmp/sim_shots/menu.raw menu.png
动作：`UP DOWN SET SETL BACK BACKL HOME SPEED=<n> LAMP=<灯>=<值> SHOT=<名字> EXIT`，前面的数字是启动后的毫秒数。
自检约 2.5 秒后才接受按键。
指示灯：`TIME=<HH:MM|off|real>` 固定 / 无效 / 恢复读系统时间，`TFMT=<12|24>` 切 12/24 小时制，`MODE=<normal|eco|sport>` 切驾驶模式；
`LAMP=<left|right|high|low|loc|abs|brake|ready|wifi|gps|cc|charge>=<值>` 设置灯的数据源，例如
`bash script.sh "9000:LAMP=left=1,9500:SHOT=lamp,10000:EXIT"`；自检期间（约前 3 秒）灯会全亮一下，之后只亮有数据的灯。
主题：`THEME=<day|night|auto>` 设用户的主题选项（同板子上的串口 `hmi_theme`），`LIGHT=<day|night>` 模拟光感算出的实际模式（主题为 auto 时才生效）；
sim 默认黑夜（板子出厂默认是 set_param.c 里的白天）。例：`bash script.sh "9000:THEME=day,10000:SHOT=day,11000:EXIT"`。

## 界面
界面是 MasterGo 设计稿（`design_ui/`，旧界面已删除），启动流程和板子一致：自检约 3 秒后进主页。
按键走和板子相同的路径（key 回调 → button_manager 防抖 / 长短按 → design_nav）：UP/DOWN 前后切页，SET 确认，BACK 退一级，H 回主页，详见
`luban-lite/packages/artinchip/lvgl-ui/aic_demo/ui_builder/design_ui/README.md`。
sim 默认车速是 0（设置页沿用的规则：行驶中不能停在设置页）；要看行驶效果用网页滑块或脚本 `SPEED=<n>`。网页里有「跳到页面」下拉框直接看设计稿任意一页。

## 胎压演示值
默认三个轮位都是 240 kPa，左右轮对不对看不出来。用环境变量改成不同的值：
`SIM_TPMS=前,右前,左后,右后`，例如 `SIM_TPMS=240,0,230,250 bash script.sh "4000:PAGE=status,5000:SHOT=s,5500:EXIT"`
（设计稿 1.4 只有前轮 / 右后轮 / 左后轮三个，右前填什么都不显示）。

## 屏幕虚拟按键（触摸屏）
`custom/custom.h` 里的宏 `TOUCH_SCREEN`（现在默认打开）控制：画在 `lv_layer_top` 右边缘的 UP / DOWN / SET / BACK / HOME 五个键，
最上面的键盘钮可以把整排收起 / 展开。按键走和实体按键同一条路径（`button_manager_set_click` → `design_nav_click`）；
按住 SET / BACK 约半秒是长按（SET 长按 = 挂断）。出货版本不要这些键，把 `custom.h` 里的 `#define TOUCH_SCREEN` 注释掉，整段代码随宏一起编译掉。
板子上要有触摸输入（`CONFIG_AIC_USING_TOUCH=y`，`lv_port_indev_init()` 注册触摸板指针设备）；没有触摸屏的板子点不了，用串口 `hmi_key`。

模拟器里：有 SDL 窗口时鼠标点就行；`SIM_NO_VKEYS=1` 不画这些键（`script.sh` / `shot.sh` 默认不画，截图不带按键；要测它们用 `SIM_VKEYS=1 bash script.sh ...`）。
无界面脚本里用 `TAP=<x>:<y>` 点一下、`HOLD=<x>:<y>:<毫秒>` 按住（坐标分隔符是冒号，因为逗号是动作分隔符）：
按键中心 x=988，UP y=184，DOWN 242，SET 300，BACK 358，HOME 416，收起钮 134（1024x600，位置由 `custom.c` 的 `VK_*` 常量算出）。

## 声音(假声卡)
`mw/audio_manage`(提示音播放器 + 音量,移植自 qiji-hmi)在模拟器里接的是 `pc_audio.c` 的假声卡:不出声,但按真机的节奏「消费」PCM,
日志里有 `[sim] audio pcm open rate=.. ch=..`、`pcm close bytes=N`、`volume pct=N`,所以循环次数、时长上限、stop、音量下发都和板上一致。
- 脚本动作:`TONE=<1..10>[:<来源>]` 播提示音(10 = 按键音,8 = 600Hz 3 遍,3 = 长鸣;来源 0 默认 / 1 导航 / 2 电话 / 3 媒体,决定用哪一路的音量),`TONESTOP`,
  `VOL=<0..10>` 三路一起设,`VOL=<路>:<档位>` 只设一路(0 导航 / 1 电话 / 2 媒体),`AUDIOLOG=<0..2>` 日志级别。
- 每次按键(实体按键或屏幕虚拟按键)都会响一声按键音(`MW_AUDIO_KEYTONE_ENABLE`),音量页 UP / DOWN 调的就是硬件音量。
- `SIM_AUDIO_DUMP=/tmp/x.raw` 把送进声卡的 PCM 存下来,可以 `aplay -f S16_LE -r 44100 -c 1 /tmp/x.raw` 听一下。
- 测试:`bash tests/test_audio_sim.sh`(按键 / 音量页 / 提示音,约 20 秒),核心逻辑的单测是 `tests/test_audio_tone.c`。
- 板子上没有这些脚本动作,用串口命令 `hmi_tone <1..10|stop> [nav|phone|media]`、`hmi_vol [nav|phone|media] [0..10]`、`hmi_audio_log [0|1|2]`。

## 单元测试
    bash tests/run_tests.sh      # proxy/vehicle_tpms（产品路径）和 proxy/vehicle_status（设计稿 1.4 接口）

## 设计稿 1.4「车辆状态」数据接口的调试显示
网页底部的状态行末尾（以及按键/截图日志里的 `[sim] status(...)`）会显示 `vehicle_status_get()` 当前取到的 9 个值：
`[1.4] bat=73.6V soc=60% temp=32C tire F/RR/RL=240/240/240 kPa trip=32.8km avg=36.0km/h cons=4.2`，
`--` 表示该项当前无有效数据。同一行后面还有 `[bt] ...`：蓝牙接口（连接 / 音乐 / 通话）的当前取值。
这只是调试输出，不是界面。演示数据在 `pc_stubs.c` 的 `sim_demo_data_init()`，蓝牙演示后端在 `pc_bt_demo.c`。

## 蓝牙演示（验证 proxy/vehicle_bt 接口）
网页上有「来电 / 接听 / 挂断 / 播放暂停 / 下一曲 / 蓝牙连断」按钮；脚本里对应动作：
`CALL_IN CALL_ANSWER CALL_HANGUP MUSIC_PLAYPAUSE MUSIC_NEXT BT_TOGGLE`，例如
`bash script.sh "16000:CALL_IN,18000:CALL_ANSWER,21000:CALL_HANGUP,22000:SHOT=after,23000:EXIT"`。
D211 板上目前没有蓝牙后端（中间层还没解析通话/音乐指示），这些数据只在模拟器里有。

## 说明
- 编译的是仓库里的真实源码：LVGL v9.1.0、ui_builder 的 view/logic/proxy/font/1024x600，
  以及中间层的 vehicle_param / set_param / mile_param / cJSON（真实代码，里程参数为 RAM 模式）。
- 板级部分用 shim/ 和 pc_stubs.c 代替：RT-Thread 接口、CAN 发送、看门狗、关机等（只打印日志）。
- 演示数据在 pc_stubs.c 的 sim_demo_data_init()（车速 60、电量 60%、电压 73.6V 等），可自行修改。
- 图片用 LVGL 软件解码 PNG/JPG（板上是 AIC 硬件解码），颜色深度 16 位，与板子一致。
- 非内置语言的字体靠 TTF + FreeType 加载，快照里没有 TTF，这类语言在模拟器里没有字体。
- BAT 电压、胎压等依赖板上硬件的数据，默认显示占位或演示值。
