#!/bin/bash
# 声音的模拟器集成测试(mw/audio_manage + 音量页 + 按键音 + 假声卡 pc_audio.c),无界面。
#   bash tests/test_audio_sim.sh      需要 ./sim(没有就先编译),约 20 秒
# 观察的是假声卡打印的日志:`[sim] audio pcm open/close bytes=N`、`[sim] audio volume pct=N`。
T="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"; S="$T/.."
cd "$S" || exit 1
[ -x ./sim ] || { bash build.sh >/dev/null && bash link.sh >/dev/null || { echo "[audio] 编译失败"; exit 1; }; }
rc=0
check() { if [ "$2" = "$3" ]; then echo "  ok   $1"; else echo "  FAIL $1: 期望 [$2] 实际 [$3]"; rc=1; fi; }
run() {   # run <名字> "<脚本>"  -> 日志放 /tmp/au_test_<名字>/sim.log
  rm -rf "/tmp/au_test_$1"; bash script.sh "$2" "/tmp/au_test_$1" >/dev/null 2>&1; }
LOGF() { grep -a "^audio:" "/tmp/au_test_$1/sim.log"; }      # 串口日志里的 audio: 行
# 抽取一类事件的序列
seq_of() {  # seq_of <名字> <模式>
  python3 - "/tmp/au_test_$1/sim.log" "$2" <<'PY'
import sys,re
t=open(sys.argv[1],'rb').read().decode('utf-8','replace').splitlines()
kind=sys.argv[2]
out=[]; prev=""
for l in t:
    m=re.search(r"\[sim\] audio pcm close bytes=(\d+)",l)
    if kind=="closes" and m: out.append(m.group(1))
    if kind=="opens" and "[sim] audio pcm open" in l: out.append("o")
    if kind=="keys" and "[sim] key event" in l: out.append("k")
    m=re.search(r"\[sim\] audio volume pct=(\d+)",l)
    # 声卡每次打开后会重新下发音量(紧跟在 open 后面),不算「设置」
    if kind=="pcts" and m: out.append(m.group(1))
    if kind=="sets" and m and "pcm open" not in prev: out.append(m.group(1))
    if kind=="applies" and m and "pcm open" in prev: out.append(m.group(1))
    if l.startswith("[sim] audio"): prev=l
print(" ".join(out))
PY
}

echo "[audio] 提示音:按键音 / 循环 3 遍 / 长鸣 + 停止 / 按键音不打断报警音"
run tones "4000:TONE=10,4600:TONE=8,8200:TONE=3,9300:TONE=10,9800:TONESTOP,10400:EXIT"
CL=$(seq_of tones closes)
check "按键音 80ms = 7056 字节" "7056" "$(echo $CL | cut -d' ' -f1)"
check "600Hz 3 遍 = 264600 字节" "264600" "$(echo $CL | cut -d' ' -f2)"
LONG=$(echo $CL | cut -d' ' -f3); [ "${LONG:-0}" -gt 100000 ] && [ "${LONG:-0}" -lt 264600 ] && R=ok || R="$LONG"
check "长鸣被 stop 打断(字节数在中间)" "ok" "$R"
check "报警音期间的按键音被丢弃(共 3 次开声卡,不是 4 次)" "o o o" "$(seq_of tones opens)"
check "一共 3 次关声卡" "3" "$(echo $CL | wc -w)"

echo "[audio] 音量页:UP UP DOWN 调音量,每次按键响一声"
run vol "4000:DOWN,4500:DOWN,5000:DOWN,5500:SET,6000:DOWN,7000:SET,7600:UP,8300:UP,9000:DOWN,9800:EXIT"
check "默认音量 8 档 = 50%,声卡第一次打开就下发" "50" "$(seq_of vol applies | cut -d' ' -f1)"
check "只调了导航:导航 9 10 9 档,电话 / 媒体没有变化" "9 10 9 0" "$(LOGF vol | sed -n 's/^audio: volume nav \([0-9]*\)\/10.*/\1/p' | tr '\n' ' ')$(LOGF vol | grep -c 'volume phone\|volume media')"
check "调导航的示例音用导航自己的音量:71% 100% 71%(去掉按键音的 50% 后)" "71 100 71" "$(seq_of vol pcts | tr ' ' '\n' | grep -v '^50$' | tr '\n' ' ' | sed 's/ $//')"
K=$(seq_of vol keys | wc -w); C=$(seq_of vol closes | wc -w)
check "每次按键响一次(按键 $K 次,声卡会话 $C 次;按键音和示例音同一次打开,不会各开一次)" "$K" "$C"

echo "[audio] 串口日志:默认级别只有音量变化和报警音;级别 2 才有按键音和声卡细节"
check "音量变化有日志(UP UP DOWN)" "nav:9 nav:10 nav:9" "$(LOGF vol | sed -n 's/^audio: volume \([a-z]*\) \([0-9]*\)\/10.*/\1:\2/p' | tr '\n' ' ' | sed 's/ $//')"
check "报警音开始有日志" "1" "$(LOGF tones | grep -c 'tone 600hz_500ms_on_500ms_off.wav loops=3')"
check "默认级别没有按键音 / 声卡细节" "0" "$(LOGF vol | grep -c 'pcm open\|tone end\|car_button_chime')"
run loglvl "4000:AUDIOLOG=2,4300:TONE=10,5000:EXIT"
check "级别 2:有按键音、声卡打开、结束字节数" "1 1 1" "$(LOGF loglvl | grep -c 'tone car_button_chime.wav') $(LOGF loglvl | grep -c 'pcm open 44100 Hz 1 ch') $(LOGF loglvl | grep -c 'tone end (7056 bytes)')"
run loglvl0 "4000:AUDIOLOG=0,4300:VOL=4,4600:TONE=8,5200:TONESTOP,5800:EXIT"
check "级别 0:什么都不打" "0" "$(LOGF loglvl0 | wc -l)"

echo "[audio] 三路各自独立:每路的提示音用自己的音量,没指定来源的本地提示音跟媒体"
run chan "4000:VOL=0:2,4100:VOL=1:5,4200:VOL=2:8,4400:TONE=10:1,5000:TONE=10:2,5600:TONE=10:3,6200:TONE=10,6800:EXIT"
check "导航 2 档(6%)、电话 5 档(18%)、媒体 8 档(50%)、默认跟媒体(50%)" "6 18 50 50" "$(seq_of chan applies)"
check "只改了三路各自的值,没有互相影响(日志三行)" "nav:2 phone:5 media:8" "$(LOGF chan | sed -n 's/^audio: volume \([a-z]*\) \([0-9]*\)\/10.*/\1:\2/p' | tr '\n' ' ' | sed 's/ $//')"

echo "[audio] 越界的音量档位被拒绝,不下发"
run range "4000:VOL=3,4300:VOL=11,4600:VOL=-1,4900:VOL=0,5200:EXIT"
check "三路一起设 3 档:空闲时只有「本地提示音跟随的那路」会下发(9%),0 档是 0%;越界的被拒绝" "9 0" "$(seq_of range sets)"

[ $rc -eq 0 ] && echo "ALL TESTS PASSED (audio_sim)"
exit $rc
