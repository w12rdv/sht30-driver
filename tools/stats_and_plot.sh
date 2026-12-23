#!/bin/bash
# D37 · 收结果：统计 RSS + 画曲线 + 看 CSV 小时分布
cd /var/lib/sensord || exit 1

echo "=== 点数（含表头行） ==="
wc -l < mem.log

echo "=== RSS min / max / avg ==="
awk -F, 'NR>1 {print $2}' mem.log | sort -n | head -1
awk -F, 'NR>1 {print $2}' mem.log | sort -n | tail -1
awk -F, 'NR>1 {sum+=$2; n++} END {if (n) printf "%.1f (%d 个点)\n", sum/n, n}' mem.log

echo "=== 最后 5 个点 ==="
tail -5 mem.log

echo "=== 每小时条数 ==="
tail -n +2 data.csv | cut -c1-13 | sort | uniq -c

echo "=== 画图 ==="
gnuplot -e "
set terminal png size 900,400;
set output '/tmp/mem.png';
set datafile separator ',';
set xlabel 'sample (10 min each)';
set ylabel 'RSS (KB)';
set grid;
plot '/var/lib/sensord/mem.log' every ::1 using 0:2 with linespoints title 'sensord RSS'
" 2>&1
ls -la /tmp/mem.png
