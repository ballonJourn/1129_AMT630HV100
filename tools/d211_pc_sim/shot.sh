#!/bin/bash
# 无界面截图：./shot.sh [等待毫秒=16000] [输出png=/tmp/sim_shot.png]
cd "$(dirname "$0")"; MS=${1:-16000}; OUT=${2:-/tmp/sim_shot.png}; rm -f /temp/*.json /tmp/sim_shot.raw
SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy SIM_SHOT=/tmp/sim_shot.raw SIM_SHOT_MS=$MS SIM_EXIT_AFTER_SHOT=1 timeout -s KILL $((MS/1000+20)) ./sim > /tmp/sim_shot.log 2>&1
python3 - "$OUT" <<'PY'
import struct,sys
from PIL import Image
d=open('/tmp/sim_shot.raw','rb').read(); w,h,s=struct.unpack('<III',d[:12])
Image.frombuffer('RGBA',(w,h),d[12:12+s*h],'raw','BGRA',s,1).convert('RGB').save(sys.argv[1]); print('saved',sys.argv[1])
PY
