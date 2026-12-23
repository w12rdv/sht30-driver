# sht30 驱动

在 VirtualBox 的 Ubuntu 22.04（内核 6.8.0-149）里写了一个 SHT30 温湿度传感器的内核驱动。插上 CP2112 这块 USB 转 I2C 小板，驱动会在设备出现时自动加载读数逻辑，用户态 `cat /dev/sht30` 就能看到温湿度。没有硬件也能练，脚本会自动换用 `i2c-stub` 假总线。

D29 到 D33 全部实测通过。

## 一、它怎么工作

```
cat /dev/sht30 → read() → 锁 → 发 0x24 0x00，等 20ms，读 6 字节
                              → CRC8 校验 → 换算温湿度
                              → 返回一行 "temp=17.656C rh=59.420%"

i2c-1（CP2112 或 stub） ── 设备 sht30@0x44 ── 驱动 sht30_drv.ko
                                                └─ 名字对上，内核调 probe
```

三句话：

1. 总线、设备、驱动各管各的，内核负责配对。`insmod` 只注册驱动，不建设备，所以 dmesg 里看不到 probe。
2. 写 `new_device` 建出设备，内核按名字去驱动表里比对，名字对上才调 `probe`。它只看名字，不看地址对不对。
3. `read()` 每次现场测一次。写完命令等 20ms 读 6 字节，CRC 不对就返回 `-EIO`，不拿坏数据算温度。

设备树匹配表也写好了，但 x86 虚拟机没有设备树，等移植到 ARM 板才用得上。

## 二、怎么跑起来

前置条件：VirtualBox 7.2.22，开 USB 2.0 控制器并装 Extension Pack，筛选器 `0x10c4/0xea90`；系统装 `build-essential`、`linux-headers-$(uname -r)`、`gcc-12`、`i2c-tools`。

```bash
cd ~/d33 && make      # 编出 sht30_drv.ko
bash ~/d33/run.sh     # 自动判断真机还是 stub，跑完自动收尾
```

有 CP2112 会看到：

```
sht30: probe addr=0x44 adapter=CP2112 SMBus Bridge on hidraw0
sht30: functionality 0x0ffe8001
cat: temp=17.656C rh=59.420%
```

没有 CP2112 时换 stub，会看到：

```
sht30: functionality 0x0c7f0000
sht30: crc mismatch, expect 81 got 00
sht30: read failed -5, driver still bound
```

stub 返回全 0，CRC 拦住了，`cat` 显示 `Input/output error`，这是对的。

收尾顺序固定：**先删设备，再卸模块。** 反了会留下一个没驱动管的设备，虽然重装模块能自动接回来，但别的驱动绑不上这个地址。总线号会漂，别写死 `i2c-1`，用名字找：

```bash
for d in /sys/bus/i2c/devices/i2c-*; do echo "$(basename $d) = $(cat $d/name)"; done
```

## 三、遇到的问题

| 现象 | 原因 | 怎么解决 |
|---|---|---|
| 编不过，`gcc-12: not found` | 内核是 gcc-12 编的，系统只有 gcc-11 | `sudo apt install gcc-12` |
| 编不过，`missing MODULE_LICENSE()` | 6.8 内核强制要求 | 加 `MODULE_LICENSE("GPL")`，老教程说它只警告，那是旧内核 |
| `insmod` 成功但没 probe | 驱动只注册，总线上没设备 | 写 `new_device` 建设备 |
| 第二次 insmod 没有 taint 警告 | 标志位已置，不重复打印 | 看 `lsmod` 有没有模块，不是失败 |
| 设备没删就 `rmmod`，没报 in use | 引用计数看的是打开的 fd，不是设备 | 卸载前先删设备；开着 `cat` 时才会报 in use |
| `cat` 卡住不退出 | `read()` 没判 `*ppos`，一直当有数据 | 开头 `if (*ppos != 0) return 0;` |
| dmesg 中文变 `\xe6\x80\xbb` | 内核日志会把中文转义 | 日志字符串统一写英文 |
| 装 Guest Additions 后卡 fsck | 怀疑和 vmwgfx 冲突，没做对照实验 | 回滚快照，别硬修 |
| 扩展包装不上，报名字不匹配 | 文件名要和包内 XML 的名字一致 | 用带构建号的官方文件名 |

这张表按“先看现象，再找原因”的顺序排，现场碰到按第一列搜就行。

## 四、已知限制

| 限制 | 影响 |
|---|---|
| 按需读一次，不自动采样、不存历史 | 想看连续数据得用循环反复 `cat` |
| 同时间只测一次，用锁串行 | 多个进程同时 `cat` 会排队，单次约 30ms |
| probe 里读失败也返回 0 | 设备绑着但可能读不到；真驱动应在失败时返回错误 |
| 设备树匹配没验证过 | x86 虚拟机没有设备树，上 ARM 板才测得到 |
| CP2112 速度固定 100kHz | 传感器支持更快，这里用不上 |
| 只在 VirtualBox + CP2112 上测过 | 换板子要重测总线号和设备树 |

## 五、关键数字

| 项目 | 结果 | 条件 |
|---|---|---|
| D33 驱动大小 | 415688 字节 | `make` 产物 |
| CP2112 功能位 | `0x0ffe8001` | 最低位为 1，走主路径 |
| stub 功能位 | `0x0c7f0000` | 最低位为 0，走降级分支 |
| 十次装卸 | 10/10 全过，报错 0 | D33 真机 |
| 十次读数 | 17.629~17.699℃，59.398~59.554% | D33 真机，每次略有波动说明是现场测 |
| 开 fd 时 rmmod | 报 `Module sht30_drv is in use` | 关掉 fd 后能卸 |

上面是挑出来的关键几个数，完整的实测记录在 `docs/sensord-README.md` 的「实测数据」表里。

## 文件

```
~/d33/sht30_drv.c   源码
~/d33/Makefile      编译规则，命令行前必须是 Tab
~/d33/run.sh        一键跑完全部实验
~/d33/sht30_drv.ko  编译产物
```

改了代码记得 `make clean && make`，别拿旧 `.ko` 排查半天。
