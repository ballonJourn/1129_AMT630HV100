#!/bin/bash
cd "$(dirname "$0")"
gcc obj/*.o -o sim $(sdl2-config --libs) -lfreetype -lm -lpthread 2> link_err.log
echo "link exit=$?"
grep -oE "undefined reference to \`[A-Za-z0-9_]+'" link_err.log | sed "s/undefined reference to \`//;s/'//" | sort | uniq -c | sort -rn
