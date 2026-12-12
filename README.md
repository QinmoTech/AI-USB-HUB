<p align="center">
  <img src="docs/images/ai-usb-hub.webp" width="100%" alt="AI USB HUB · 让 AI 自己重启开发板。浅绿色外壳与电路板分层展开，再合拢旋转。">
</p>

<p align="center">
  <a href="#快速上手"><b>快速上手</b></a> &nbsp;·&nbsp; <a href="#接入-ai">接入 AI</a> &nbsp;·&nbsp; <a href="firmware/README.md">固件下载</a> &nbsp;·&nbsp; <a href="docs/protocol.md">通信协议</a>
</p>

## 板子又卡了，AI 还得等你来拔线？

凌晨 02:17，开发板卡死了。AI 能读日志、改代码、重新编译，可手边的普通 USB Hub 没有供电控制接口。只要重启还得靠人拔线，整晚的测试就只能等到天亮。

**用 AI USB HUB，两条命令就能让开发板断电重启。** 接好串口后，AI 或测试脚本可以读取启动日志，确认板子恢复，再跑一次失败的用例。

![固件烧录后的冷启动验证，以及凌晨设备无响应时的无人值守复测](docs/images/debug-scenarios.jpg)

- **新固件真的跑起来了吗？** 烧录完成后，让开发板断电重启。把启动日志上报的版本号与目标版本比对，确认新固件能冷启动。
- **夜间测试卡住了怎么办？** 测试脚本先保存超时前的日志，再让 HUB 重启开发板。等串口重新输出就绪信号，重跑失败的用例并记录结果。

## 快速上手

将 HUB 接到电脑，把由 USB 供电的开发板接到 1 号口。**端口默认关闭**，第一次使用时先打开供电。若开发板还有其他供电路径，仅切断 USB 供电可能无法让它重启。

### 用网页试一次

1. [下载仓库](https://github.com/QinmoTech/AI-USB-HUB/archive/refs/heads/main.zip)并解压，用 Chrome 或 Edge 打开本地的 [hub_control.html](tools/hub_control.html)。
2. 点击「连接设备」，选择 `AI USB HUB`，打开 1 号口。关闭再打开这个端口，观察开发板的电源指示灯。
3. 要看启动日志，先将开发板的调试串口接到 HUB 的 UART，再点击「连接串口」，选择 HUB 对应的串口。保持终端连接，重复一次断电和上电。

<details>
<summary>查看网页控制台和本地启动方式</summary>

![网页控制台示意图，包含电源开关、串口终端和通信日志](docs/images/ui-preview.svg)

如果浏览器限制本地文件使用 WebHID，在仓库根目录运行以下命令，再访问 `http://127.0.0.1:8000/hub_control.html`。

```bash
python -m http.server 8000 --bind 127.0.0.1 --directory tools
```

</details>

### 用命令行重启开发板

在仓库根目录执行。Windows 可直接控制电源，Linux 和 macOS 先运行 `python -m pip install hidapi`。使用串口功能还需安装 `pyserial`。

<details>
<summary>Linux 用户配置设备访问权限</summary>

```bash
sudo cp skills/usb-hub/scripts/99-ai-usb-hub.rules /etc/udev/rules.d/
sudo udevadm control --reload && sudo udevadm trigger
```

</details>

```bash
python tools/hub.py status       # 查看当前供电状态
python tools/hub.py port 1 on    # 首次使用时打开 1 号口
```

需要重启时，依次执行下面两条命令。等开发板电源指示灯熄灭后，再执行第二条。

```bash
python tools/hub.py port 1 off
python tools/hub.py port 1 on
```

要捕获最早的启动日志，先在另一个终端启动监听，再执行上面的重启操作。

```bash
python -m pip install pyserial
python tools/hub.py monitor --seconds 30
```

## 接入 AI

把 [usb-hub 技能目录](skills/usb-hub/) 整体复制到智能体的技能目录，保留 `SKILL.md`、`scripts/` 和 `references/` 等文件。按上面的步骤准备好依赖，让智能体在连接 HUB 的电脑上运行脚本。

| 使用环境 | 技能安装位置 |
| --- | --- |
| Codex 或兼容 Agent Skills 的工具 | `~/.agents/skills/usb-hub/` |
| Claude Code | `~/.claude/skills/usb-hub/` |
| DSH | `~/.dsh/skills/usb-hub/` |

也可以将 `usb-hub` 目录打包成 ZIP，上传到支持导入技能的 Claude 环境。

接好 UART 后，试着让 AI 做一次冷启动验证。

> 开发板接在 1 号口。先监听串口，再断电 1 秒并重新上电。检查启动日志里有没有 `v1.4.2`。如果 10 秒内没看到版本号，保存日志并告诉我最后一条输出。

`v1.4.2` 是演示用的目标版本，请换成你的固件实际输出的版本号。日志判断和重试由智能体或上位机脚本执行。更多示例见 [技能说明](skills/usb-hub/SKILL.md)。

## 硬件与工具

| 功能 | 接口与用法 |
| --- | --- |
| USB 供电 | 3 个 USB-A 口，可分别控制供电。USB 2.0 Full-Speed |
| 外部电源 | 5–30 V 外部供电通路，用 `python tools/hub.py ext on` 或 `ext off` 控制 |
| 串口透传 | USB CDC ↔ UART，固定 115200 8N1。`python tools/hub.py term` 可交互收发 |
| 主机控制 | [Python 命令行](tools/hub.py) 支持 Windows、Linux 和 macOS。网页通过 WebHID 和 Web Serial 访问设备 |
| 控制器 | CH32V203F6P6 · RISC-V RV32IMAC · USB Bootloader |

<details>
<summary>设备识别与供电排查</summary>

- 运行 `python tools/hub.py list` 查看 HID 接口、串口和当前后端。设备标识为 `1A86:FE0C`。
- 重新上电后，给下游 USB 设备留几秒钟完成枚举。一次开启多个端口时，建议间隔至少 1 秒，减少上电浪涌对通信的影响。
- 如果系统报告端口供电不足，请核对主机的供电预算和外设负载。

</details>

## 固件与开发

[下载预编译固件](firmware/) · [查看烧写步骤](firmware/README.md) · [阅读 HID 协议](docs/protocol.md)

<details>
<summary>编译、分区与 USB 更新</summary>

### 分区布局

```
0x00000000 ┌──────────────────────┐
           │  Bootloader (14 KB)  │  上电开 2 秒 USB 烧写窗口
0x00003800 ├──────────────────────┤
           │  应用固件 (18 KB)     │  窗口内无命令则跳转至此
0x00008000 └──────────────────────┘  32 KB flash 末尾
```

### 编译

在 PowerShell 中运行 [构建脚本](build_boot.ps1)。若工具链位置与脚本默认值不同，用 `-ToolchainBin` 指定包含 `riscv32-esp-elf-gcc.exe` 的目录。

```powershell
.\build_boot.ps1              # Bootloader 和应用
.\build_boot.ps1 -Only app    # 仅编译应用
```

产物为 `build/boot/boot.bin` 和 `build/app/app.bin`。

### 烧写

新板首次烧写或恢复时，使用 WCH-Link 通过 SWD 写入两个镜像。已经装好 Bootloader 的 HUB 支持通过 USB 更新应用。

```bash
python tools/flash_boot.py build/app/app.bin --verify
```

**先运行脚本，再给 HUB 上电。** Bootloader 在上电后的前 2 秒接收烧写命令。

</details>

<details>
<summary>HID 命令速查</summary>

HID 通道使用厂商自定义 Usage Page，每份报告长 64 字节。

| 命令 | 回复 |
|---|---|
| `STATUS` | `PORT1=ON PORT2=OFF PORT3=OFF EXT=OFF` |
| `PORT <1-3> ON\|OFF` | `OK` |
| `EXT ON\|OFF` | `OK` |
| `VER` | 版本号 |

细节见 [docs/protocol.md](docs/protocol.md)。

</details>

<details>
<summary>仓库结构</summary>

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

</details>

---

<p align="center">
  <sub>QinmoTech · A programmable USB hub for automated power cycling and serial debugging · <a href="LICENSE">MIT License</a></sub>
</p>
