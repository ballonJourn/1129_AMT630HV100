# design_gen —— 把 MasterGo 设计稿变成 LVGL 页面

流程（一次一页都不用手写坐标）：

1. 在 MasterGo 里运行 `mastergo_js.js`（v4.2），得到 `mastergo_slices_*.json`（每个图层的位置 / 文字 / 填充 / 圆角 / 实例…）和 `mastergo_screens_*.json`（整屏参考图）。
2. `python3 plan.py <slices.json> out` → `out/plan.json`（每页按 z 序的条目）和 `out/mastergo_export_assets.js`。
3. 在 MasterGo 里运行 `out/mastergo_export_assets.js`，下载 `mastergo_assets_*_p*.json`（图形素材 PNG，约 145 个，按外形去重）。
4. `python3 genfonts.py out/plan.json <ui_builder>` → 设计稿用的字库（Roboto + Noto SC 子集）。
5. `python3 gen.py out/plan.json <ui_builder> --assets mastergo_assets_*_p*.json` → 各页 C 数据 + PNG 素材。

分类：文字 → 原生标签；纯色矩形 / 椭圆 → 原生；含矢量 / 图片 / 渐变 / 阴影 / 实例的无文字子树 → 整节点导成 PNG。
渲染范围为 0 的节点（设计稿里实际不显示）跳过。依赖：`pip install fonttools pillow`，`npm i lv_font_conv`。
