---
name: usb-hub
description: 控制 AI USB HUB 板卡（CH32V203F6P6 + FE1.1S 三路 USB hub）的三个下游 USB 端口电源开关、外部电源开关，以及 USB CDC 串口与 USART2 的双向转发。当用户要求给某个 USB 口上下电、开关板上的外部电源、或通过这块板子透传串口数据时使用。附带命令行脚本和单文件网页控制台，支持 Windows / Linux / macOS。
---

# AI USB HUB 控制

一块带 MCU 的 3 路 USB hub 板。FE1.1S 做 hub，CH32V203 通过 HID 通道控制每路端口的负载开关，并把一路 USB CDC 虚拟串口桥接到 USART2（PA2/PA3）。

所有操作都通过技能目录下的 `scripts/hub.py`。

## 三个功能

### 1. 三个 USB 端口电源

控制三个下游 USB-A 口的供电（对应 MCU 的 PA0 / PA1 / PA4 → MT9700 负载开关）。

```bash
python scripts/hub.py port 1 on     # 打开端口 1
python scripts/hub.py port 1 off
python scripts/hub.py port 2 on
```

设备返回 `OK`，随后打印最新状态。**端口默认是关闭的**，需要显式打开。

### 2. 外部电源

控制 J7（5–30V 输入）到 J8（输出）的通断（PA6 → PMOS 开关）。

```bash
python scripts/hub.py ext on
python scripts/hub.py ext off
```

⚠️ `ext on` 是**真的给 J8 上的负载加电**。操作前确认外部电源已接在 J7、电压正确、负载没有短路。

### 3. 串口转发

USB CDC 虚拟串口 ↔ USART2（PA2/PA3），固定 115200 8N1，双向透明。

```bash
python scripts/hub.py term                  # 交互转发：stdin 打到串口，串口输出到屏幕
python scripts/hub.py monitor --seconds 10  # 只接收 10 秒
```

`term` 里按 Enter 发送一行，Ctrl-C 退出。

## 网页控制台

`web/hub_control.html` 是一个单文件网页，不用装 Python、不用起服务器，适合手动操作或演示。

用 **Chrome 或 Edge** 打开（WebHID / Web Serial 只有 Chromium 系支持）：

```bash
# Windows
start "" "web/hub_control.html"
# macOS
open web/hub_control.html
# Linux
xdg-open web/hub_control.html
```

打开后：

1. 点「连接设备」→ 选 `AI USB HUB`（VID 1A86 / PID FE0C）→ 控制四路电源
2. 点「连接串口」→ 选同一设备的 COM 口 → 收发串口数据

页面功能与 `hub.py` 一致：四张电源卡片、串口终端、帧计数和通信日志，并且每 3 秒自动回查一次状态。浏览器若拦截 `file://` 的 WebHID，改用本地 HTTP 打开即可：

```bash
python -m http.server 8000 --directory web
# 然后访问 http://127.0.0.1:8000/hub_control.html
```
## 状态查询

```bash
python scripts/hub.py status
```

返回：

```
PORT1=ON PORT2=OFF PORT3=OFF EXT=OFF
```

`port` 和 `ext` 命令执行后也会自动打印一次状态。

## 连接排查

```bash
python scripts/hub.py list        # HID 接口数、串口号、当前 HID 后端
python scripts/hub.py list --all  # 列出系统全部 HID 设备
```

## 跨平台准备

| 平台 | HID | 串口 |
|---|---|---|
| **Windows** | 脚本内置 ctypes 后端，**零依赖** | `pip install pyserial` |
| **Linux** | `pip install hidapi` | `pip install pyserial` |
| **macOS** | `pip install hidapi` | `pip install pyserial` |

Linux 还需要普通用户的设备访问权限：把 `scripts/99-ai-usb-hub.rules` 复制到 `/etc/udev/rules.d/`，然后

```bash
sudo udevadm control --reload && sudo udevadm trigger
```

`hub.py list` 会打印实际使用的 HID 后端（`hidapi` 或 `win32`），可据此确认依赖是否就位。

## 常见问题

| 现象 | 原因与处理 |
|---|---|
| `list` 显示 0 个 HID 接口 | 板子没插好，或端口被别的程序独占（关掉串口助手） |
| 找不到串口 | 没装 pyserial；或串口被别的程序占用 |
| Linux 上 hidapi 报权限错 | 按上面的 udev 规则配置 |
| 命令回复为空 | 设备刚枚举完还没就绪，重试一次；持续为空说明固件没在跑 |
| 端口开了但设备不识别 | 见 `references/hardware.md` 的"供电不足"一节 |
| 一次开多路端口时 USB 不稳 | 三路各挂 10µF，涌流会干扰 USB；错开 1 秒以上依次打开 |

## 参考

| 内容 | 文件 |
|---|---|
| 硬件：引脚映射、电路结构、供电不足的原理 | `references/hardware.md` |
| 协议：HID 文本命令格式与回复 | `references/protocol.md` |
