#!/usr/bin/env python3
"""1.4 车辆状态：轮胎「标签」和「数值」不能配错（白天稿的左右后轮标签位置和黑夜稿对调过）。

读 design_hooks.c 里的 k_tire_rows 表，再读黑夜 / 白天两份场景数据，检查：
  1. 表里每个标签 id、数值 id 在对应主题的场景里都存在；
  2. 每个标签都在它自己的数值节点正上方附近（同一列、垂直距离不大）；
  3. 对每个数值节点，离它最近的标签就是表里配给它的那个。
第 3 条能抓到"白天稿标签位置对调、数值 id 没跟着换"这类错位，不依赖标签里写的是什么字。
"""
import os, re, sys

HERE = os.path.dirname(os.path.abspath(__file__))
UI = os.path.normpath(os.path.join(HERE, "..", "..", "..", "luban-lite", "packages", "artinchip",
                                   "lvgl-ui", "aic_demo", "ui_builder", "design_ui"))
fails = 0


def check(cond, msg):
    global fails
    if not cond:
        print("FAIL:", msg)
        fails += 1


def read(p):
    with open(p, encoding="utf-8") as f:
        return f.read()


rows = re.findall(r'\{\s*"([\d:]+)",\s*"([\d:]+)",\s*"([\d:]+)",\s*VEHICLE_STATUS_TIRE_(\w+),\s*"([^"]+)"',
                  read(os.path.join(UI, "design_hooks.c")))
check(len(rows) == 3, "k_tire_rows 应有 3 行（前轮 / 右后轮 / 左后轮），实际 %d" % len(rows))
check({r[3] for r in rows} == {"FRONT", "REAR_RIGHT", "REAR_LEFT"}, "槽位应是 FRONT / REAR_RIGHT / REAR_LEFT 各一个")
names = {r[3]: r[4] for r in rows}
check(names.get("REAR_RIGHT") == "右后轮" and names.get("REAR_LEFT") == "左后轮" and names.get("FRONT") == "前轮",
      "槽位和标签文字对不上: %r" % names)

# 场景条目：19 个数值字段（x 是第 12 个、y 是第 13 个），然后是 文字、图片、id
ENT = re.compile(r'\{\s*(?:[-\w]+\s*,\s*){11}(-?\d+)\s*,\s*(-?\d+)\s*,\s*(?:[-\w]+\s*,\s*){6}'
                 r'(NULL|"[^"]*")\s*,\s*(NULL|"[^"]*")\s*,\s*"([^"]+)"')


def load(scene):
    pos = {}
    for m in ENT.finditer(read(os.path.join(UI, "scenes", scene))):
        pos[m.group(5)] = (int(m.group(1)), int(m.group(2)))
    return pos


for theme, scene, col in (("黑夜", "scene_status.c", 0), ("白天", "scene_day_status.c", 1)):
    pos = load(scene)
    check(len(pos) > 20, "%s: 场景解析条目太少(%d)，正则可能失效" % (theme, len(pos)))
    labels = {r[col] for r in rows}
    for r in rows:
        lab, val = r[col], r[2]
        check(lab in pos, "%s: 标签 id %s 不在 %s" % (theme, lab, scene))
        check(val in pos, "%s: 数值 id %s 不在 %s" % (theme, val, scene))
        if lab not in pos or val not in pos:
            continue
        (lx, ly), (vx, vy) = pos[lab], pos[val]
        check(0 < vy - ly <= 60 and abs(vx - lx) <= 60,
              "%s: 标签 %s(%d,%d) 不在数值 %s(%d,%d) 的正上方" % (theme, lab, lx, ly, val, vx, vy))
    # 最近邻：每个数值节点离得最近的标签必须是配给它的那个
    for r in rows:
        lab, val = r[col], r[2]
        if val not in pos:
            continue
        vx, vy = pos[val]
        near = min((l for l in labels if l in pos), key=lambda l: abs(pos[l][0] - vx) + abs(pos[l][1] - vy))
        check(near == lab, "%s: 数值 %s 最近的标签是 %s，表里配的是 %s（左右轮错位）" % (theme, val, near, lab))

if fails:
    print("%d FAILED (status_labels)" % fails)
    sys.exit(1)
print("ALL TESTS PASSED (status_labels)")
