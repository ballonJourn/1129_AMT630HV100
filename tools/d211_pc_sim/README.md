# D211 LVGL v9.1 UI — PC 模拟器

在电脑上直接运行 `luban-lite/packages/artinchip/lvgl-ui/aic_demo/ui_builder`（1024x600）这套**现有**界面，
用鼠标当触摸屏。不修改仓库里的任何文件，只读取它。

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

## 说明
- 编译的是仓库里的真实源码：LVGL v9.1.0、ui_builder 的 view/logic/proxy/font/1024x600，
  以及中间层的 vehicle_param / set_param / mile_param / cJSON（真实代码，里程参数为 RAM 模式）。
- 板级部分用 shim/ 和 pc_stubs.c 代替：RT-Thread 接口、CAN 发送、看门狗、关机等（只打印日志）。
- 演示数据在 pc_stubs.c 的 sim_demo_data_init()（车速 60、电量 60%、电压 73.6V 等），可自行修改。
- 图片用 LVGL 软件解码 PNG/JPG（板上是 AIC 硬件解码），颜色深度 16 位，与板子一致。
- 非内置语言的字体靠 TTF + FreeType 加载，快照里没有 TTF，这类语言在模拟器里没有字体。
- BAT 电压、胎压等依赖板上硬件的数据，默认显示占位或演示值。
