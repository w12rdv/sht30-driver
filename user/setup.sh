#!/bin/bash
# setup.sh —— D35 一键部署并启动 48 小时压测（有 CP2112 用真机，没有自动用 stub）
export LC_ALL=C
cd "$(dirname "$0")" || exit 1
set -u

echo "=== 0. 停旧服务、卸旧模块 ==="
sudo systemctl stop memwatch sensord 2>/dev/null || true
sudo systemctl disable sht30-boot 2>/dev/null || true
sudo rmmod sht30_drv 2>/dev/null || true
sudo modprobe -r i2c-stub 2>/dev/null || true

echo "=== 1. 编译并安装程序 ==="
make || exit 1
sudo install -m 755 sensord /usr/local/bin/sensord
sudo install -m 755 memwatch.sh /usr/local/bin/memwatch.sh
sudo install -m 755 sht30-boot.sh /usr/local/bin/sht30-boot.sh

echo "=== 2. 加载驱动、建设备 ==="
sudo /usr/local/bin/sht30-boot.sh || exit 1
sleep 0.3
echo -n "试读一次："
cat /dev/sht30 || exit 1

echo "=== 3. 建目录和 CSV 表头 ==="
sudo mkdir -p /var/lib/sensord
sudo chown lihua:lihua /var/lib/sensord
[ -f /var/lib/sensord/data.csv ] || echo "time,temp,humi" > /var/lib/sensord/data.csv

echo "=== 4. 写 systemd 服务 ==="
sudo tee /etc/systemd/system/sht30-boot.service >/dev/null <<'EOF'
[Unit]
Description=Load SHT30 driver and create i2c device (D35)
After=systemd-modules-load.service
Before=sensord.service

[Service]
Type=oneshot
RemainAfterExit=yes
ExecStart=/usr/local/bin/sht30-boot.sh

[Install]
WantedBy=multi-user.target
EOF

sudo tee /etc/systemd/system/sensord.service >/dev/null <<'EOF'
[Unit]
Description=SHT30 sampler (D35)
After=local-fs.target sht30-boot.service
Wants=sht30-boot.service

[Service]
Type=simple
ExecStart=/usr/local/bin/sensord
Restart=on-failure
RestartSec=2

[Install]
WantedBy=multi-user.target
EOF

sudo tee /etc/systemd/system/memwatch.service >/dev/null <<'EOF'
[Unit]
Description=sensord memory watch (D35, 48h)
After=sensord.service

[Service]
Type=simple
ExecStart=/usr/local/bin/memwatch.sh

[Install]
WantedBy=multi-user.target
EOF

# 防止 guest 自己空闲挂起（桌面默认 20 分钟自动挂起）
sudo systemctl mask sleep.target suspend.target hibernate.target hybrid-sleep.target 2>/dev/null || true

sudo systemctl daemon-reload
sudo systemctl enable --now sht30-boot.service
sudo systemctl enable --now sensord.service
sudo systemctl enable --now memwatch.service
sleep 1

echo "sensord: $(systemctl is-active sensord) | memwatch: $(systemctl is-active memwatch) | sht30-boot: $(systemctl is-active sht30-boot)"
echo "开机自启: $(systemctl is-enabled sensord memwatch sht30-boot | tr '\n' ' ')"
echo "=== 基线 $(date '+%F %T') ==="
ps -o rss=,nlwp= -C sensord | awk '{printf "RSS=%s KB  线程=%s\n", $1, $2}'
echo "CSV 行数=$(wc -l < /var/lib/sensord/data.csv)"
echo "mem.log:"
cat /var/lib/sensord/mem.log
