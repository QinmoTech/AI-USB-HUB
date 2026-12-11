#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
flash_boot.py —— 通过 bootloader 的 HID 接口烧写应用固件

用法:
    python flash_boot.py build/app/app.bin
    python flash_boot.py build/app/app.bin --verify
    python flash_boot.py --info            # 只看 bootloader 状态
    python flash_boot.py --run             # 只发 RUN（跳到已烧好的应用）

流程: INFO 确认 → ERASE 应用区 → 分块 W 写入 → CRC 校验 → RUN
"""

import os
import sys
import time
import ctypes

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import hid_cmd

VID = 0x1A86               # 实际设备的 VID/PID（与应用、bootloader 一致）
PID = 0xFE0C
APP_BASE = 0x3800          # 应用起始地址（与 boot.ld / app.ld 一致）
APP_END  = 0x8000          # 32KB flash 末尾
CHUNK    = 24              # 每条命令携带的字节数（受 64 字节报告限制）


def find_boot(wait=0.0):
    """轮询等待设备出现（bootloader 的窗口只有 2 秒，需要尽快抓到）"""
    t0 = time.time()
    while True:
        paths = [p for p in hid_cmd.enum_hid_paths()
                 if "vid_%04x" % VID in p.lower() and "pid_%04x" % PID in p.lower()]
        if paths:
            return paths[0]
        if time.time() - t0 >= wait:
            return None
        time.sleep(0.05)


class Boot:
    def __init__(self, path):
        self.h = hid_cmd.open_path(path)
        if self.h in (None, -1):
            raise RuntimeError("打开设备失败")

    def cmd(self, text, timeout=1.5):
        buf = (ctypes.c_ubyte * 65)()
        data = text.encode() + b"\r\n"
        for i, b in enumerate(data[:64]):
            buf[1 + i] = b
        w = ctypes.wintypes.DWORD(0)
        if not hid_cmd.k32.WriteFile(ctypes.c_void_p(self.h), buf, 65, ctypes.byref(w), None):
            raise RuntimeError("写入失败")
        t0 = time.time()
        while time.time() - t0 < timeout:
            rb = (ctypes.c_ubyte * 65)()
            rd = ctypes.wintypes.DWORD(0)
            if hid_cmd.k32.ReadFile(ctypes.c_void_p(self.h), rb, 65, ctypes.byref(rd), None):
                d = bytes(rb[1:rd.value]).split(b"\x00")[0]
                if d:
                    return d.decode(errors="replace").strip()
            time.sleep(0.002)
        raise RuntimeError("等待回复超时: " + text[:20])

    def close(self):
        try:
            hid_cmd.k32.CloseHandle(ctypes.c_void_p(self.h))
        except Exception:
            pass


def wait_boot(timeout):
    """轮询直到某台设备对 INFO 回复 BOOT（即真正的 bootloader）。
    应用态设备也会在线，所以不能只判断"设备是否存在"。"""
    t0 = time.time()
    while time.time() - t0 < timeout:
        path = find_boot(0)
        if path:
            try:
                d = Boot(path)
                try:
                    info = d.cmd("INFO", 0.5)
                except Exception:
                    info = ""
                if info.startswith("BOOT"):
                    return d, info
                d.close()
            except Exception:
                pass
        time.sleep(0.1)
    return None, ""

def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    flags = [a for a in sys.argv[1:] if a.startswith("--")]

    wait = 0.0
    for i, a in enumerate(sys.argv[1:]):
        if a == "--wait":
            wait = float(sys.argv[i + 2])
    if wait <= 0:
        wait = 6.0

    # 1) 先看看当前是什么状态
    path = find_boot(0)
    if path:
        try:
            d = Boot(path)
            try:
                info = d.cmd("INFO", 0.6)
            except Exception:
                info = ""
            print("设备: %s" % (info or "(无响应)"))
            if not info.startswith("BOOT"):
                # 应用态：发 BOOT 让它复位回 bootloader
                print("当前是应用态，发送 BOOT 让设备复位...")
                try:
                    print("  " + d.cmd("BOOT", 0.8))
                except Exception:
                    print("  (设备已复位)")
            d.close()
        except Exception:
            pass
    else:
        print("等待设备出现...")

    # 2) 轮询直到 bootloader 就绪
    print("等待 bootloader（最长 %.0f 秒）..." % wait)
    dev, info = wait_boot(wait)
    if not dev:
        print("没能进入 bootloader。请断电重启板子后重试。")
        return 3
    print("设备: %s" % info)

    try:
        if "--info" in flags:
            return 0

        if flags and "--run" in flags:
            print(dev.cmd("RUN"))
            return 0

        if not args:
            print(__doc__)
            return 1

        bin_path = args[0]
        size = os.path.getsize(bin_path)
        if size > APP_END - APP_BASE:
            print("固件太大: %d 字节，上限 %d" % (size, APP_END - APP_BASE))
            return 4
        print("固件: %s (%d 字节)" % (bin_path, size))

        # 1) 擦除
        n_pages = (size + 1023) // 1024
        erase_len = n_pages * 1024
        print("擦除 0x%04X (%d KB)..." % (APP_BASE, n_pages), end=" ", flush=True)
        r = dev.cmd("ERASE %04X %04X" % (APP_BASE, erase_len), timeout=5.0)
        print(r)
        if not r.startswith("OK"):
            return 5

        # 2) 写入
        data = open(bin_path, "rb").read()
        total = (size + CHUNK - 1) // CHUNK
        print("写入 %d 块 (每块 %d 字节)..." % (total, CHUNK))
        t0 = time.time()
        for i in range(total):
            off = i * CHUNK
            chunk = data[off:off + CHUNK]
            addr = APP_BASE + off
            r = dev.cmd("W %04X %s" % (addr, chunk.hex().upper()))
            if not r.startswith("OK"):
                print("\n写入失败 @0x%04X: %s" % (addr, r))
                return 6
            if (i + 1) % 50 == 0 or i + 1 == total:
                pct = (i + 1) * 100 // total
                print("  %3d%%  (%d/%d)" % (pct, i + 1, total))

        dt = time.time() - t0
        print("写入完成，用时 %.1f 秒 (%.0f 字节/秒)" % (dt, size / dt if dt else 0))

        # 3) 校验
        if "--verify" in flags:
            print("校验...", end=" ", flush=True)
            r = dev.cmd("CRC %04X %04X" % (APP_BASE, size), timeout=5.0)
            if r.startswith("CRC"):
                got = int(r.split()[1], 16)
                want = sum(data) & 0xFFFFFFFF
                if got == want:
                    print("✅ 一致 (0x%08X)" % got)
                else:
                    print("❌ 不一致：设备 0x%08X，本地 0x%08X" % (got, want))
                    return 7
            else:
                print(r)

        # 4) 跳转
        print("发送 RUN...", end=" ", flush=True)
        try:
            print(dev.cmd("RUN", timeout=0.6))
        except Exception:
            print("(设备已跳转，未收到回复 —— 正常)")
        print("\n完成 —— 应用应已启动，重新枚举为运行态设备。")
        return 0
    finally:
        dev.close()


if __name__ == "__main__":
    sys.exit(main())
