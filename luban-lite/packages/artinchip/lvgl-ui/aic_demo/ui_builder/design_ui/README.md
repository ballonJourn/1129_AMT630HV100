# design_ui —— MasterGo 新设计稿（1024×600，黑夜）

旧界面（ZION 主页 / 设置弹窗 / 手机互联 / 开机动画 / UIBuilder 工程 / 800×480）已经删除，这里就是界面。
**业务逻辑没有重写**：`logic/`（定时刷新、参数恢复、里程）、`selfcheck`、`button_manager`（按键防抖 / 长短按）、
`window_manager` 的接口、`pop_tip_manager`（CAN 故障弹窗）、`custom_init`、`proxy/`、`mileage_calc` 全部沿用，
只是它们原来调用的「界面接口」换了实现。

## 怎么解耦的
| 原来 | 现在 |
|---|---|
| `home_refresh_*`（逻辑层刷新主界面）| 接口名不变，`design_compat.c` 实现：值落到 `design_live`，页面按需取（`compat/` 里是旧头文件名的转发，逻辑层一行没改）|
| 速度 / 功率平滑累加器 | 原样搬到 `design_compat.c` |
| `window_manager_set_target(WINDOW_x)` | 接口不变，落点是 `design_nav_window()`；换页后 `design_nav` 回报当前窗口 |
| `button_manager` 按窗口分发到 home/menu/phone 的按键处理 | 防抖和长短按保留，分发改成 `design_nav_click()` |
| `pop_tip_manager`（故障位图、5s、优先级）| 逻辑不动，呈现层 `design_pop_tip_page.c` 重写成顶部圆角条 |
| 开机动画 → `custom_init()` | `ui_init()` 直接 `design_nav_start()` → `custom_init()`；`boot_animation` 状态直接置 END（中间层在等它）|
| 语言选项 → 系统语言 | `language_option_to_lang_type()` 搬到 `design_compat.c`（菜单只有中英文）|

## 页面与切换（`design_nav.c`）
页面环：主页 1.1 → 手机互联 1.2/1.3 → 音乐 3.1 → 设置 2.x → 车辆状态 1.4 → 回主页。
叠加页：倒车（挡位 R）1.5、行车记录仪 1.6（`vehicle_get_dvr_playing`，沿用「先开预览再切页」）。
随数据换版本：主页（来电 / 蓝牙未连接 / 驾驶模式 E·N·S）、互联（亿联连接 1.3 / 未连接 1.2）、音乐（来电 3.2 / 通话中 3.3）。

按键：UP/DOWN = 前后一页（设置列表里是上下一项）；SET = 设置→进列表、音乐→播放暂停（来电=接听）、列表里选 OTA→升级页；
BACK = 退一级；长按 SET = 挂断；HOME = 回主页。

**沿用的业务规则**：设置页打开时车速非 0 会被强制退回主页（`logic.c`）。sim 里先 `SPEED=0` 才能进设置。

## 现状：哪些是真控件
| 页面 | 状态 |
|---|---|
| 1.4 车辆状态 | 真控件（`design_page14.c`），数据走 `vehicle_status` |
| 其余 22 页 | 设计稿整屏图（`assets/image/design/ref/`，共 5MB）顶着；页面选择、按键、数据切换版本都是真的 |

整屏图是脚手架，逐页换成真控件；换一页就把对应 `ref_*.png` 从目录里删掉。**设置各项的取值（语言 / 单位 / 亮度…）现在改不了**，等设置页做成真控件。

## 已丢掉 / 还没接的
- 旧品牌开机动画、旧主页的仪表动画 / 自检指针扫动（`selfcheck` 逻辑还在，只是没有画面）。
- 白天主题（设计稿只有黑夜稿；`global_refresh_display` 先空实现）。
- 故障弹窗的图标和底图（旧品牌图已删，只显示文字条）。
- 单位恒为公制；时间显示是图里的静态 15:25。

## 开发辅助
- `design_common.c`：背景渐变、状态栏、dock（真控件页用）。
- `font_design_22.c`：设计稿新增汉字（温次平均能耗前轮右后左℃）的补充字库，fallback 挂在当前语言 22 号字体后：
  `lv_font_conv --size 22 --bpp 4 --font <default.ttf> -r <码点> --format lvgl --no-compress --lv-include lvgl.h -o design_ui/font_design_22.c`
  （`default.ttf` 来自已删除的 UIBuilde_Project/resources/temps，需要时从 git 历史取）。
- 素材由 `mastergo_*.js`（MasterGo 控制台脚本）导出。
