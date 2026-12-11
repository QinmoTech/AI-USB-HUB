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
  <sub>每路端口独立上下电 · 外部电源通断 · USB 转串口透传 · 网页与脚本双通道控制</sub>
</p>

<p align="center">
  <sub>A 3-port USB 2.0 hub with per-port power switching, controlled over HID. Built for automated test benches and remote device cycling.</sub>
</p>

---

## 为什么需要它

普通 USB HUB 只能整体供电。当你要**自动化一个需要反复插拔的设备**时（刷机、回归测试、无人值守的老化测试），你需要的是：

- 每一路端口能单独**断电重连**
- 断电是真的断电，不是"软件禁用"
- 主机侧能用脚本或网页**一键控制**
- 同时还能**透传串口**，看设备的调试日志

这块板子就是干这个的。

## 特性

| | 能力 | 说明 |
|---|---|---|
| 🔌 | **3 路独立端口电源** | 三个 USB-A 口各自独立上下电，可单独复位某台设备而不影响其它端口 |
| ⚡ | **外部电源通路** | 支持外部 5–30V 独立供电，与 USB 总线完全隔离，可与三个端口分别控制 |
| 🔁 | **USB 转串口透传** | 一路虚拟串口 ↔ 板载串口，115200 8N1，双向透明，实测逐字节一致 |
| 🎛 | **HID 控制通道** | 厂商自定义 HID，无需驱动；浏览器 WebHID 可直接调用 |
| 🌐 | **单文件网页控制台** | 四张电源卡片 + 串口终端 + 通信日志，双击打开即用，不用装环境 |
| 🧰 | **跨平台命令行** | `hub.py` 支持 Windows / Linux / macOS，电源控制与串口转发一体 |
| 💾 | **USB Bootloader** | 应用固件可通过 USB 更新，不需要调试器 |
| 🧠 | **AI 技能包** | 附带 Agent Skills 格式技能，Claude / Codex 等 agent 可直接调用这块板子 |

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
python tools/hub.py term                  # 交互式：回车发送，Ctrl-C 退出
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
| 新板子 / 救砖 | WCH-Link + SWD 烧写两个镜像 |
| 日常更新应用 | `python tools/flash_boot.py app.bin --verify`（USB，约 15 秒） |

USB 烧写的顺序很重要：**先运行脚本，再给板子上电**，因为 bootloader 只在上电后的 2 秒内接受命令。

## 协议

HID 通道使用厂商自定义 usage page，64 字节报告，文本命令：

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
├── docs/               文档
│   ├── protocol.md     HID 协议
│   └── images/         文档配图
├── firmware/           预编译固件
├── src/                固件源码（bootloader + 应用 + 外设库）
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

## 使用提示

- **端口默认关闭**，需要显式打开。一次打开多个端口时建议间隔 1 秒以上，避免同时上电的浪涌影响 USB 通信。
- 部分设备在接入时可能报告"端口供电不足"，这是主机侧对端口供电预算的提示；设备通常仍可正常使用。
- 修改端口状态后，被控设备会经历一次真实的断电重连，枚举需要几秒钟。

## 许可

[MIT](LICENSE)

---

<p align="center">
  <sub>Built with CH32V203F6P6 · RISC-V GCC · WebHID · Web Serial</sub>
</p>
