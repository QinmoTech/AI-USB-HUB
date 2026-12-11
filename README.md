<p align="center">
  <img src="docs/images/banner.svg" alt="AI USB HUB" width="100%">
</p>

<p align="center">
  <img src="https://img.shields.io/badge/firmware-CH32V203-4d8dff?style=flat-square" alt="firmware">
  <img src="https://img.shields.io/badge/ISA-RV32IMAC-2ec98a?style=flat-square" alt="isa">
  <img src="https://img.shields.io/badge/USB-2.0%20Full--Speed-4d8dff?style=flat-square" alt="usb">
  <img src="https://img.shields.io/badge/ports-3%20%C3%97%20USB--A%20switched-2ec98a?style=flat-square" alt="ports">
  <img src="https://img.shields.io/badge/license-MIT-8b6cff?style=flat-square" alt="license">
</p>

<p align="center">
  <b>一块可以被程序控制的 3 口 USB HUB</b><br>
  <sub>每路端口独立上下电 · 外部 5–30V 通断 · USB 转串口透传 · 可换固件的开源硬件</sub>
</p>

<p align="center">
  <sub>A 3-port USB 2.0 hub with per-port power switching, driven by a RISC-V MCU over HID. Built for automated test benches and remote device cycling.</sub>
</p>

---

## 为什么需要它

普通 USB HUB 只能整体供电。当你要**自动化一个需要反复插拔的设备**时（刷机、回归测试、无人值守的老化测试），你需要的是：

- 每一路端口能单独**断电重连**
- 断电是真的断电，不是"软件禁用"
- 主机侧能用脚本/网页**一键控制**
- 同时还能**透传串口**，看设备的调试日志

这块板子就是干这个的。

## 特性

| | 能力 | 说明 |
|---|---|---|
| 🔌 | **3 路独立端口电源** | FE1.1S 四个下游口中，三个对外 USB-A 各挂一颗 MT9700 负载开关，由 MCU 的 PA0 / PA1 / PA4 单独控制 |
| ⚡ | **外部电源通路** | J7 输入 5–30V，经 PMOS 高边开关到 J8 输出，PA6 控制。与 USB VBUS **完全隔离**，不会反灌主机 |
| 🔁 | **USB 转串口透传** | CDC 虚拟串口 ↔ USART2（PA2/PA3），115200 8N1，双向透明 |
| 🎛 | **HID 控制通道** | 厂商自定义 HID，64 字节报告，文本命令；浏览器 WebHID 可直接调用，无需驱动 |
| 🌐 | **单文件网页控制台** | 四张电源卡片 + 串口终端 + 通信日志，双击打开即用 |
| 🧰 | **命令行工具** | `hub.py` 支持 Windows / Linux / macOS，电源控制与串口转发一体 |
| 💾 | **USB Bootloader** | 应用固件可通过 USB 更新，不需要调试器；bootloader 只烧一次 |
| 🧠 | **AI 技能包** | 附带 Agent Skills 格式的技能包，Claude / Codex / DSH 都能直接调用这块板子 |

## 系统框图

<p align="center">
  <img src="docs/images/block.svg" alt="block diagram" width="100%">
</p>

主机从 USB-C 接入 FE1.1S，四个下游口中 **port 1 接板载 MCU**（用于 HID 与 CDC），另外三个对外。MCU 通过 HID 接收主机命令，直接驱动三颗负载开关的使能与外部电源的 PMOS。

## 引脚分配

| MCU 引脚 | TSSOP-20 | 功能 |
|---|---|---|
| PA0 / PA1 / PA4 | 6 / 7 / 10 | 三个下游端口的负载开关使能（高有效） |
| PA6 | 12 | 外部电源 PMOS 栅极驱动（高 = 导通） |
| PA2 / PA3 | 8 / 9 | USART2 TX / RX（CDC 桥接） |
| PA11 / PA12 | 17 / 18 | **USBD**（接 FE1.1S port 1） |
| PA13 / PA14 | 19 / 20 | SWDIO / SWCLK（烧写与调试） |

> ⚠️ CH32V20x 有 **USBFS** 和 **USBD** 两个独立 USB 控制器。本板走的是 USBD（`0x40005C00`，PA11/PA12），不是 USBFS。

## 快速开始

### 1. 装依赖

```bash
pip install pyserial        # 串口转发必需
pip install hidapi          # Linux / macOS 需要；Windows 无需（内置实现）
```

Linux 还要让普通用户能访问设备：

```bash
sudo cp skills/usb-hub/scripts/99-ai-usb-hub.rules /etc/udev/rules.d/
sudo udevadm control --reload && sudo udevadm trigger
```

### 2. 控制电源

```bash
python tools/hub.py port 1 on       # 打开端口 1
python tools/hub.py port 1 off      # 关闭（设备会断开重连）
python tools/hub.py ext on          # 打开外部电源
python tools/hub.py status          # 查看四路状态
```

```
PORT1=ON PORT2=OFF PORT3=OFF EXT=OFF
```

### 3. 或者用网页

<p align="center">
  <img src="docs/images/ui-preview.svg" alt="web control panel" width="92%">
  <br>
  <sub>网页控制台界面示意（<code>tools/hub_control.html</code>）</sub>
</p>

用 Chrome 或 Edge 直接打开 `tools/hub_control.html`，点「连接设备」选择 `AI USB HUB` 即可。WebHID / Web Serial 都走浏览器原生接口，不用装驱动、不用起服务。

### 4. 透传串口

```bash
python tools/hub.py term                # 交互式：回车发送，Ctrl-C 退出
python tools/hub.py monitor --seconds 10  # 只监听
```

## 固件

### 分区布局

```
0x00000000 ┌──────────────────────┐
           │  Bootloader (14 KB)  │  上电开 2 秒 USB 烧写窗口
0x00003800 ├──────────────────────┤
           │  应用固件 (18 KB)     │  窗口内无命令则跳转至此
0x00008000 └──────────────────────┘  32 KB flash 末尾
```

### 编译

需要 RISC-V GCC（`riscv32-esp-elf-gcc` 或 `riscv-none-elf-gcc` 均可）：

```powershell
.\build_boot.ps1              # bootloader + 应用
.\build_boot.ps1 -Only app    # 只编译应用
```

产物：`build/boot/boot.bin`、`build/app/app.bin`。

### 烧写

| 场景 | 方法 |
|---|---|
| 全新板子 | WCH-Link + SWD：`bootloader.bin` → `0x08000000`，`app.bin` → `0x08003800` |
| 更新应用 | `python tools/flash_boot.py app.bin --verify`（USB，约 15 秒） |

USB 烧写的顺序很重要：**先运行脚本，再给板子上电**，因为 bootloader 只在上电后的 2 秒内接受命令。

## 协议

HID 通道使用厂商自定义 usage page（`0xFF00`），64 字节报告，文本命令：

| 命令 | 回复 |
|---|---|
| `STATUS` | `PORT1=ON PORT2=OFF PORT3=OFF EXT=OFF` |
| `PORT <1-3> ON\|OFF` | `OK` |
| `EXT ON\|OFF` | `OK` |
| `VER` | 版本号 |

细节见 [docs/protocol.md](docs/protocol.md)。

## 仓库结构

```
AI-USB-HUB/
├── docs/               原理图与文档
│   ├── schematic.pdf   完整原理图
│   ├── hardware.md     硬件说明（电路、供电模式、常见问题）
│   ├── protocol.md     HID 协议
│   └── images/         文档配图
├── firmware/           预编译固件
├── src/                固件源码（bootloader + 应用 + WCH 外设库）
├── link/               链接脚本（14 KB / 18 KB 分区）
├── tools/              主机侧工具
│   ├── hub.py          命令行控制
│   ├── hub_control.html 网页控制台
│   ├── flash_boot.py   USB 固件下载
│   └── hid_cmd.py      HID 通信库
├── skills/usb-hub/     Agent Skills 技能包
└── build_boot.ps1      构建脚本
```

## AI 技能包

`skills/usb-hub/` 是一个符合 **Agent Skills** 规范的技能包（`SKILL.md` + 脚本 + 文档），可以：

- 打包成 zip 上传到 Claude（设置 → Capabilities → Skills）
- 解压到 Claude Code 的 `~/.claude/skills/`
- 解压到 Codex 或通用的 `~/.agents/skills/`
- 直接放进 DSH 的 `~/.dsh/skills/`

装上后，agent 就能理解"给端口 2 断电"这种指令并自己调用脚本。

## 已知问题

| 问题 | 说明 |
|---|---|
| **端口默认关闭** | 三路各挂 10 µF，同时上电的涌流会干扰 USB，所以固件默认全关、按需逐路打开。一次开多路请错开 1 秒以上 |
| **"供电不足"警告** | `BUSJ` 接 GND 声明为总线供电，每口只保证 100 mA。把 `BUSJ`（pin19）改接 3.3V 声明自供电即可消除，详见 [docs/hardware.md](docs/hardware.md) |
| **外部电源关断后有约 1 V 残留** | 电路没有主动放电，PMOS 漏电流流过万用表 10 MΩ 内阻所致。输出端加 10 kΩ 放电电阻即可 |
| **长时间运行偶发 USB 复位** | 已知问题，`D+/D-` 无串阻可能是原因之一。Bootloader 里已用"定期清 `CNTR` 暂挂位"缓解 |

## 许可

[MIT](LICENSE)

---

<p align="center">
  <sub>Built with CH32V203F6P6 · FE1.1S · MT9700 · RISC-V GCC</sub>
</p>
