#!/bin/bash
# memwatch.sh —— D35：每 10 分钟记一次 sensord 的 RSS、线程数、CSV 行数
# 默认 288 轮 * 600 秒 = 48 小时；测试时可用 ROUNDS/SLEEP_SEC 调短
OUT=/var/lib/sensord/mem.log
CSV=/var/lib/sensord/data.csv
ROUNDS=${ROUNDS:-288}
SLEEP_SEC=${SLEEP_SEC:-600}

# 已有内容就接着写，不覆盖旧记录
[ -s "$OUT" ] || echo "time,rss_kb,threads,csv_lines" > "$OUT"
for i in $(seq 1 "$ROUNDS"); do
	rss=$(ps -o rss= -C sensord 2>/dev/null | tr -d ' ')
	thr=$(ps -o nlwp= -C sensord 2>/dev/null | tr -d ' ')
	lines=$(wc -l < "$CSV" 2>/dev/null | tr -d ' ')
	echo "$(date '+%Y-%m-%dT%H:%M:%S'),${rss:-0},${thr:-0},${lines:-0}" >> "$OUT"
	[ "$i" -lt "$ROUNDS" ] && sleep "$SLEEP_SEC"
done
