# 预编译固件

| 文件 | 大小 | 烧写地址 | 说明 |
|---|---|---|---|
| `bootloader.bin` | 11580 字节 | `0x08000000` | 上电先运行，开 2 秒 USB 烧写窗口后跳转应用。**只烧一次** |
| `app.bin` | 11628 字节 | `0x08003800` | 应用固件，包含 HID 电源控制、CDC 串口桥、HID 文本命令 |

## 烧写方式

**全新板子（WCH-Link + SWD）**

```
bootloader.bin  ->  0x08000000     （先整片擦除）
app.bin         ->  0x08003800
```

接线：`SWDIO → PA13(pin19)`、`SWCLK → PA14(pin20)`、`GND`。
板子已由 USB 供电时**不要接 Link 的 3.3V**，两路电源会打架导致连不上。

**只更新应用（USB，无需调试器）**

```bash
python ../tools/flash_boot.py app.bin --verify
```

⚠️ 先运行命令，再给板子上电 —— bootloader 的窗口只有上电后的 2 秒。

## 重新编译

```powershell
cd ..
.\build_boot.ps1
```

产物在 `build/boot/boot.bin` 和 `build/app/app.bin`，复制到本目录覆盖即可。
