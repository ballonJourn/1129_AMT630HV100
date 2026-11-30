#!/bin/bash
# 链接 objs.txt 里列出的目标文件（由 build.sh 生成）；失败时打印真正的错误
cd "$(dirname "$0")"
[ -f objs.txt ] || { echo "请先运行 bash build.sh"; exit 1; }
gcc $(cat objs.txt) -o sim $(sdl2-config --libs) -lfreetype -lm -lpthread 2> link_err.log
rc=$?; echo "link exit=$rc"
if [ $rc -ne 0 ]; then
  echo "--- 链接错误（前 15 行，完整见 link_err.log） ---"; head -15 link_err.log
  echo "--- 缺失符号汇总 ---"
  grep -oE "undefined reference to \`[A-Za-z0-9_]+'" link_err.log | sed "s/undefined reference to \`//;s/'//" | sort | uniq -c | sort -rn | head -20
fi
exit $rc
