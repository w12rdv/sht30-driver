#!/bin/bash
# sht30-boot.sh —— 加载 SHT30 驱动并建设备（有 CP2112 用真机，没有自动用 i2c-stub）
# 供 setup.sh 调用，也由 sht30-boot.service 在每次开机时自动执行
export LC_ALL=C
set -u

modprobe i2c-dev || exit 1
if lsusb | grep -q "10c4:ea90"; then
	SRC=CP2112
	modprobe hid-cp2112 2>/dev/null || true
else
	SRC=stub
	modprobe i2c-stub chip_addr=0x44 || exit 1
fi

# 找总线：按名字找，不写死编号（CP2112 是 USB 设备，可能要等一两秒）
BUS=""
for i in $(seq 1 10); do
	for d in /sys/bus/i2c/devices/i2c-*; do
		[ -e "$d/name" ] || continue
		nm=$(cat "$d/name" 2>/dev/null)
		if [ "$SRC" = "CP2112" ]; then
			echo "$nm" | grep -q CP2112 && BUS=${d##*-}
		else
			echo "$nm" | grep -q stub && BUS=${d##*-}
		fi
	done
	[ -n "$BUS" ] && break
	sleep 0.5
done
[ -z "$BUS" ] && { echo "sht30-boot: 没找到总线" >&2; exit 1; }
echo "sht30-boot: 数据源=$SRC 总线=i2c-$BUS"

insmod /home/lihua/d33/sht30_drv.ko 2>/dev/null || true
# 设备已存在时这行报 File exists，忽略
echo "sht30 0x44" > "/sys/bus/i2c/devices/i2c-$BUS/new_device" 2>/dev/null || true

if [ "$SRC" = "stub" ]; then
	# stub 缓冲区默认全 0，CRC 会拦；写 6 个合法字节
	i2cset -f -y "$BUS" 0x44 0x00 0x59 0xee 0x7b 0x9e 0xe1 0x51 i || exit 1
fi
exit 0
