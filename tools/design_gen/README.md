# design_gen —— 把 MasterGo 设计稿变成 LVGL 页面

流程（一次一页都不用手写坐标）：

1. 在 MasterGo 里运行 `mastergo_js.js`（v4.2），得到 `mastergo_slices_*.json`（每个图层的位置 / 文字 / 填充 / 圆角 / 实例…）和 `mastergo_screens_*.json`（整屏参考图）。
2. `python3 plan.py <slices.json> out` → `out/plan.json`（每页按 z 序的条目）和 `out/mastergo_export_assets.js`。
3. 在 MasterGo 里运行 `out/mastergo_export_assets.js`，下载 `mastergo_assets_*_p*.json`（图形素材 PNG，约 145 个，按外形去重）。
4. `python3 genfonts.py out/plan.json <ui_builder>` → 设计稿用的字库（Roboto + Noto SC 子集）。
5. `python3 gen.py out/plan.json <ui_builder> --assets mastergo_assets_*_p*.json` → 各页 C 数据 + PNG 素材。

分类：文字 → 原生标签；纯色矩形 / 椭圆 → 原生；含矢量 / 图片 / 渐变 / 阴影 / 实例的无文字子树 → 整节点导成 PNG。
渲染范围为 0 的节点（设计稿里实际不显示）跳过。依赖：`pip install fonttools pillow`，`npm i lv_font_conv`。

## 特殊处理
- 带描边的椭圆多半是圆弧：设计稿的「圆形 76 / 80」（速度弧底轨 / 进度）画成原生圆弧，其余带描边椭圆导成图。
- 组 / 框里只有简单形状（投影、内阴影不算复杂）就逐个画成原生控件，滑条、开关、进度条因此能随数据变。
- 素材超出所在裁剪框（圆角画面、光晕）时记录裁剪区，运行时放进带圆角裁剪的容器。
- 图层名含 " / " 会让导出的 depth 偏大，建树改用 `path` 还原真实父子关系（`plan.py` 第三个参数，用带 path 的 slices 导出）。
- `decor.json`：设计稿数据里没有、但设计图上有的面板，手工补（位置按设计稿截图量出）。
- 预览：`preview/pages_cmp_*.jpg`（左设计稿、右 sim）。sim 里 `PAGE=<名字>`（脚本）或网页下拉框「跳到页面」直接看某页。
- 导出的素材 PNG 已经带上节点自己的透明度，所以场景里图的透明度只叠祖先的，不再重复叠加节点自己的。
- 整页的外层实例 / 框（设计稿 3.2、3.3 把 3.1 整页嵌进来）的白色填充是占位，不画。
