#!/bin/bash
# 屏幕虚拟按键（custom.c 的 TOUCH_SCREEN）的无界面集成测试：脚本里用 TAP / HOLD 点屏幕，看页面切换序列。
#   bash tests/test_vkeys.sh      需要 ./sim（没有就先编译）；每个用例约 8 秒
# 观察序列（开机时的 home_comfort 不算）= 页面切换 + 音乐 PLAYPAUSE + 通话 ANSWER/HANGUP 指令（模拟器蓝牙演示后端打印）。
# 按键位置（custom.c 里的 VK_* 常量算出来的，1024x600）：x=988，UP y=184 DOWN 242 SET 300 BACK 358 HOME 416，收起钮 y=134。
T="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"; S="$T/.."
cd "$S" || exit 1
[ -x ./sim ] || { bash build.sh >/dev/null && bash link.sh >/dev/null || { echo "[vkeys] 编译失败"; exit 1; }; }
X=988; UP=184; DOWN=242; SET=300; BACK=358; HOME_=416; TOG=134
rc=0
pages() {   # pages <名字> "<脚本>" -> 去掉开机时的 home_comfort 后，用空格连起来的页面序列
  local d; d=$(mktemp -d)
  SIM_VKEYS=1 bash script.sh "$2" "$d" >/dev/null 2>&1
  python3 - "$d/sim.log" <<'PY'
import sys,re
t=open(sys.argv[1],'rb').read().decode('utf-8','replace')
ev=re.findall(r"\[design\] page: (\w+)|\[sim\] music cmd (PLAYPAUSE)|\[sim\] call cmd (ANSWER|HANGUP)",t)
seq=[a or ("music:"+b if b else "call:"+c) for a,b,c in ev]
while seq and seq[0]=="home_comfort": seq.pop(0)   # 开机时的 home_comfort（1 条或 2 条，取决于开机参数恢复要不要重建整页）一律跳过
print(" ".join(seq))
PY
  rm -rf "$d"
}
check() {   # check <用例> <期望> <实际>
  if [ "$2" = "$3" ]; then echo "  ok   $1"; else echo "  FAIL $1: 期望 [$2] 实际 [$3]"; rc=1; fi
}
echo "[vkeys] 短按 DOWN DOWN UP HOME"
check "短按" "link_wait music link_wait home_comfort" \
  "$(pages a "4500:TAP=$X:$DOWN,5300:TAP=$X:$DOWN,6100:TAP=$X:$UP,6900:TAP=$X:$HOME_,7700:EXIT")"
echo "[vkeys] 音乐页来电：长按 SET = 只挂断（不能先接听）"
check "长按 SET" "link_wait music music_call call:HANGUP music" \
  "$(pages b "4500:TAP=$X:$DOWN,5300:TAP=$X:$DOWN,6100:CALL_IN,6900:HOLD=$X:$SET:900,8700:EXIT")"
echo "[vkeys] 音乐页来电：短按 SET = 接听"
check "短按 SET" "link_wait music music_call call:ANSWER music_hangup" \
  "$(pages c "4500:TAP=$X:$DOWN,5300:TAP=$X:$DOWN,6100:CALL_IN,6900:TAP=$X:$SET,8100:EXIT")"
echo "[vkeys] 音乐页没有来电：短按 SET = 播放/暂停，只触发一次"
check "播放暂停" "link_wait music music:PLAYPAUSE" \
  "$(pages e "4500:TAP=$X:$DOWN,5300:TAP=$X:$DOWN,6100:TAP=$X:$SET,7300:EXIT")"
echo "[vkeys] 网页点击转发：HTTP /ptr 按下松开 DOWN 键 => 切到互联页（编译时 WEB_POINTER=0 或没有 curl 则跳过）"
if grep -aq '/ptr?' ./sim 2>/dev/null && command -v curl >/dev/null; then
  PORT=18765; D=$(mktemp -d); rm -f /temp/*.json
  SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy SIM_WEB=$PORT ./sim > "$D/web.log" 2>&1 &
  SP=$!; sleep 5
  curl -s "http://127.0.0.1:$PORT/ptr?x=$X&y=$DOWN&d=1" >/dev/null; sleep 0.3
  curl -s "http://127.0.0.1:$PORT/ptr?x=$X&y=$DOWN&d=0" >/dev/null; sleep 1.5
  kill $SP 2>/dev/null; wait $SP 2>/dev/null
  check "网页点击" "link_wait" "$(python3 - "$D/web.log" <<'PY'
import sys,re
t=open(sys.argv[1],'rb').read().decode('utf-8','replace')
seq=re.findall(r"\[design\] page: (\w+)",t)
while seq and seq[0]=="home_comfort": seq.pop(0)
print(" ".join(seq))
PY
)"
  rm -rf "$D"
else
  echo "  skip 网页点击（sim 没编 SIM_WEB_POINTER 或没有 curl）"
fi
echo "[vkeys] 收起后点原位置没反应，展开后恢复"
check "收起/展开" "link_wait" \
  "$(pages d "4500:TAP=$X:$TOG,5300:TAP=$X:$DOWN,6100:TAP=$X:$TOG,6900:TAP=$X:$DOWN,7700:EXIT")"
[ $rc -eq 0 ] && echo "ALL TESTS PASSED (vkeys)"
exit $rc
