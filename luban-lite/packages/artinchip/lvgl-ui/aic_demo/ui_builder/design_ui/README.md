# design_ui —— MasterGo 新设计稿（1024×600，黑夜）的页面

| 设计稿 | 文件 | 状态 |
|---|---|---|
| 1.4 车辆状态 | `design_page14.c` | 布局、数据、刷新、素材都已做（sim 里与设计稿对照基本一致） |

## 页面切换（`design_nav.c`）
dock 四个标签 = 四个页面：手机互联 / 音乐 / 设置 / 车辆状态。目前只有「车辆状态」做完，其余是占位页（英文）。
sim 里按键：UP = 向左一个标签，MODE（键盘 ↓）= 向右一个标签，HOME = 回车辆状态，其余键暂无动作。
共用的背景、状态栏、dock 在 `design_common.c`。接板子时由 `window_manager` / `button_manager` 调 `design_nav_prev/next/home`。

## 预览（PC 模拟器）
    cd tools/d211_pc_sim && bash build.sh && bash link.sh
    bash script.sh "15000:DESIGN14,17000:SHOT=p14,17300:EXIT"     # 开机动画结束后再切
    python3 raw2png.py /tmp/sim_shots/p14.raw p14.png
网页模式里目前没有切换入口（只有脚本动作 `DESIGN14`）。

## 素材（`1024x600/assets/image/design/`）
`scooter_1_4.png`（535×357）、`icon_battery_v.png`、`icon_battery.png`、`icon_temp.png`（各 48×48）由 `mastergo_export_nodes.js` 按图层 id 导出；
`status_bar_dark.png`、`dock_dark.png`、`dock_taiya_p.png` 来自切图。

## 已知简化
- 数字是正体（设计稿斜体，现有字库没有斜体）；数字字号受限于现有字库（41 / 36）。
- 汉字标签写死中文，没接 `aic_lang` 文案表。
- 设计稿新增汉字（温次平均能耗前轮右后左℃）在 `font_design_22.c`，用 `lv_font_conv` 从同一个 `default.ttf` 生成，
  通过 fallback 挂在当前语言的 22 号字体后面：
  `lv_font_conv --size 22 --bpp 4 --font UIBuilde_Project/resources/temps/default.ttf -r <新增码点> --format lvgl --no-compress --lv-include lvgl.h -o design_ui/font_design_22.c`
- 状态栏、dock 是整张静态图（状态栏里的时间 / READY / 图标都在图里），后面要换成动态控件。
- 单位恒为公制；还没接窗口管理（`window_manager`）和按键，只在 sim 里能看。
