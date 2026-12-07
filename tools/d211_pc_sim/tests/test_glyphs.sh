#!/bin/bash
# 全页缺字检查：24 个页面 × 白天/黑夜各渲染一遍(故障页再加「无故障」状态；注入 MCU / BMS1 故障码，故障页才有故障文字)，
# 日志里不能出现 LVGL 的 "glyph dsc. not found"(= 字库里没有这个字，屏幕上是方框)。
#   bash tests/test_glyphs.sh      需要 ./sim(没有就先编译)，约 45 秒
# 历史教训：故障信息页的「无故障」用了纯拉丁的 22 号字库，板子上缺字，串口每 200ms 刷一次警告。
T="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"; S="$T/.."
cd "$S" || exit 1
[ -x ./sim ] || { bash build.sh >/dev/null && bash link.sh >/dev/null || { echo "[glyphs] 编译失败"; exit 1; }; }
SC="$S/../../luban-lite/packages/artinchip/lvgl-ui/aic_demo/ui_builder/design_ui/scenes"
D=$(mktemp -d)
python3 - "$SC" > "$D/script.txt" <<'PY'
import os,sys
pages=sorted(f[6:-2] for f in os.listdir(sys.argv[1]) if f.startswith("scene_") and not f.startswith("scene_day_") and f!="scenes.c")
st=["4000:SPEED=0"]; t=4300
# 先渲染「无故障」状态的故障页(此时还没注入故障码)，再注入故障码渲染所有页
for th in ("night","day"):
    st+=[f"{t}:THEME={th}",f"{t+100}:PAGE=set_fault",f"{t+700}:SHOT=nofault_{th}"]; t+=900
st+=[f"{t}:FAULT_MCU=5",f"{t+50}:FAULT_BMS1=4660"]; t+=400
for p in pages:
    for th in ("night","day"):
        st+=[f"{t}:THEME={th}",f"{t+100}:PAGE={p}",f"{t+700}:SHOT={th}_{p}"]; t+=900
st.append(f"{t}:EXIT"); print(",".join(st))
PY
SIM_NO_VKEYS=1 bash script.sh "$(cat "$D/script.txt")" "$D" >/dev/null 2>&1
N=$(grep -ac '\[sim\] state(' "$D/sim.log")
python3 - "$D/sim.log" "$N" <<'PY'
import sys,re
t=open(sys.argv[1],'rb').read().decode('utf-8','replace')
bad=sorted({chr(int(m,16)) for m in re.findall(r"glyph dsc\. not found for U\+([0-9A-F]+)",t)})
n=int(sys.argv[2])
if n < 50: print(f"FAIL: 只渲染了 {n}/50 张(脚本中途退出?)"); sys.exit(1)
if bad: print("FAIL: 缺字:", "".join(bad)); sys.exit(1)
print(f"ALL TESTS PASSED (glyphs: {n} 张图,无缺字)")
PY
rc=$?; rm -rf "$D"; exit $rc
