# design_gen —— 把 MasterGo 设计稿变成 LVGL 页面

## 下一套 UI：只跑一个 MasterGo 脚本

**`mastergo/export_all.js`**（合并版）在 MasterGo 控制台运行一次，同一个时间戳下载几个文件：

| 文件 | 内容 |
|---|---|
| `mastergo_layers_<页面>_<时间戳>.json` | 所有图层：**真实父 id**、层级、位置、文字（含 `textStyles` 和属性名清单）、填充 / 描边 / 圆角 / 阴影、**圆弧原始属性**（`arcRaw`）、组件名、切图框变体；每个要导成图的节点带 `rasterSig`。meta 里有 `exportIncludesOwnOpacity`（探测：导出的 PNG 是否已带节点自己的透明度）|
| `mastergo_assets_<时间戳>_p<N>.json` | 图形素材 PNG（按外形签名去重；顶层素材的子节点也导，电量格 / 箭头串这类「一排小图」才能随数据变）|
| `mastergo_screens_<页面>_<时间戳>.json` | 每个容器一张整屏参考图 |

然后：

1. `PAGES_JSON=pages.json python3 plan.py mastergo_layers_*.json out`（`pages.json` 可选：`{容器id: 页面名}`；没有就自动命名 `page_<id>`）
2. `python3 genfonts.py out/plan.json <ui_builder>`
3. `python3 gen.py out/plan.json <ui_builder> --assets mastergo_assets_*_p*.json`
4. 页面里的数据绑定写在 `design_ui/design_hooks.c`（按设计稿节点 id / 占位文字找控件），导航写在 `design_nav.c`。

旧的 `export_layers.js`（只导图层）、`export_assets.js` / `export_missing_assets.js`（按 plan 补导素材）仍然保留，用于只补素材的场景。

（以下是这套 D211 UI 当时分步的流程，供参考。）

1. `mastergo/export_layers.js` → `mastergo_slices_*.json`（图层数据）和 `mastergo_screens_*.json`（整屏参考图）。
2. `python3 plan.py <slices.json> out [带 path 的旧导出]` → `out/plan.json` 和 `out/mastergo_export_assets.js`。
3. 在 MasterGo 里运行 `out/mastergo_export_assets.js` 导出图形素材。
4. `python3 genfonts.py out/plan.json <ui_builder>`，然后 `python3 gen.py out/plan.json <ui_builder> --assets ...`。

分类：文字 → 原生标签；纯色矩形 / 椭圆 → 原生；含矢量 / 图片 / 渐变 / 阴影 / 实例的无文字子树 → 整节点导成 PNG。
渲染范围为 0 的节点（设计稿里实际不显示）跳过。依赖：`pip install fonttools pillow`，`npm i lv_font_conv`。

## 白天主题（和黑夜同一套页面，节点 id 对齐）
设计稿里白天、黑夜是各自独立复制的图层，节点 id 不同。流程：
1. `PAGES_JSON=pages_day.json python3 plan.py <slices.json> out_day`（`pages_day.json` = `{白天容器 id: 页名}`，页名同黑夜）；黑夜同样出一份 `out_night`（只用来配对）。
2. `python3 theme_map.py <slices.json> pages_night.json pages_day.json idmap.json out_night/plan.json out_day/plan.json`：按图层路径配对，路径对不上的再按「同类型 + 同名 / 同内容 + 位置接近」兜底。
3. 白天素材：`mastergo_assets_*` 里按签名拿，缺的用 `missing.py out_day/plan.json <已有的素材 json>` 出补导脚本，在 MasterGo 里跑。
4. 把黑夜 + 白天 plan 合并（白天页名加 `day_` 前缀）喂 `genfonts.py`，字库会补上白天多出来的字形。
5. `python3 gen.py out_day/plan.json <ui_builder> --theme day --idmap idmap.json --font-plan merged_plan.json --assets ...`：写 `scenes/scene_day_<页名>.c`，节点 id 换成黑夜稿里对应的 id，
   素材文件按像素内容和已有的去重，`scenes.c` 按目录里现有的页面重写（两个主题都登记）。`--registry-only` 只重写 `scenes.c`。
`--standin-missing screens.json` 可以先用整屏图裁切顶替没导到的素材，仅用来预览，别提交。

## 特殊处理
- 带描边的椭圆多半是圆弧：设计稿的「圆形 76 / 80」（速度弧底轨 / 进度）画成原生圆弧，其余带描边椭圆导成图。
- 组 / 框里只有简单形状（投影、内阴影不算复杂）就逐个画成原生控件，滑条、开关、进度条因此能随数据变。
- 素材超出所在裁剪框（圆角画面、光晕）时记录裁剪区，运行时放进带圆角裁剪的容器。
- 图层名含 " / " 会让导出的 depth 偏大，建树改用 `path` 还原真实父子关系（`plan.py` 第三个参数，用带 path 的 slices 导出）。
- `decor.json`：设计稿数据里没有、但设计图上有的面板，手工补（位置按设计稿截图量出）。
- 预览：`preview/pages_cmp_*.jpg`（左设计稿、右 sim）。sim 里 `PAGE=<名字>`（脚本）或网页下拉框「跳到页面」直接看某页。
- 导出的素材 PNG 已经带上节点自己的透明度，所以场景里图的透明度只叠祖先的，不再重复叠加节点自己的。
- 整页的外层实例 / 框（设计稿 3.2、3.3 把 3.1 整页嵌进来）的白色填充是占位，不画。
- 文字样式来自真实导出的 `textStyles[0].textStyle`（字体 / 字号 / 字重 / 行高）：`plan.py` 读 `style`，`genfonts.py` 按「字号 + 字重 + 斜体」生成字库（字号差 ≤1px 合并），`gen.py` 用同一份映射写进场景。旧导出里没有 textStyles 时用 `STYLES_JSON=<v5 图层数据>` 补，再没有就退回按文字框高度估。
- 圆弧的 `arcRaw`（`arcData: {startingAngle, endingAngle, innerRadius}`，弧度）是真实读到的：速度弧的起止角以后可以直接读，不用再按「270°」的惯例假设。

## 速度指针：窄素材 + 偏心枢轴（手工替换，gen.py 还没生成这种格式）
设计稿「指针」框是 380×380（或 304×304），里面只有一根 6×148 的渐变矢量；整框导出成 PNG 再整张旋转太浪费。
现在 `design_ui/scenes/` 里 home_comfort / home_eco / home_call / home_nolink / link_nav / link_wait / dvr 的指针条目，
换成了 `mastergo_icons_*.json` 里指针矢量本体的 PNG（`needle_*.png`），条目的 `cx, cy` = 旋转中心（相对图左上角，在图外）。
运动模式页（home_sport）的指针素材是斜着导出的（108×109），暂时没换。
**重新跑 gen.py 会把这些条目覆盖回整框指针图**（运行时仍能正常显示：`cx=cy=0` 时按图中心转）。


素材文件名（和 630 的 `design/default`、`design/night` 同一思路）：黑夜的图在 `assets/image/design/a/`，白天独有的图在 `assets/image/design/day/`，同一个元素两边文件名一致，不带 `_day`；和黑夜像素相同的图白天页直接引用 `a/` 里的那份。名字：有 MasterGo 图层名的（`icon_lowbeam`、`dock`、`menu_icon_*`）用图层名（中文转拼音，需要 `pip install pypinyin`）；「圆形 85」这类自动图层名的用 `形状_尺寸_主色`（`ring_414_green`、`dial_226_cyan`、`glow_354_orange`…）；重名加 `_2`。已有同像素文件时直接复用，重新生成不会改已有名字。想要更好的名字，就在 MasterGo 里给图层起 `icon_`、`btn_` 这类名字。
