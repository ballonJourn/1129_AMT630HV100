# MasterGo 控制台脚本（都在设计稿页面里运行，只读，不改设计稿）

| 脚本 | 用途 | 产出 |
|---|---|---|
| `export_layers.js` | 导出所有容器的图层数据（位置 / 文字 / 填充 / 圆角 / 组件…）+ 整屏参考图 | `mastergo_slices_*.json`、`mastergo_screens_*.json` |
| `export_assets.js` | 按 `plan.py` 的规划导出全部图形素材（PNG，按外形去重）。**id 清单随设计稿 / 规划变化，用 `python3 plan.py` 重新生成最准** | `mastergo_assets_*_p*.json` |
| `export_missing_assets.js` | 只导「已有素材里缺的」（`python3 missing.py out/plan.json <已有素材 json…>` 重新生成）| 同上 |

用法与流程见上一级 `README.md`。
