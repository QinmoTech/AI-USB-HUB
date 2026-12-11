#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
acceptance_test.py —— CH32V203 HUB 控制器验收测试

前提：板子 USB 已插入，固件已烧录（VID_1209&PID_0002 出现在系统里）。

用法:
    python acceptance_test.py
    python acceptance_test.py --with-loopback     # 已把 J6 的 PA2-PA3 短接

它会逐项检查：设备存在 → VER → HELP → STATUS → 端口开/关 → 串口参数 → （可选）串口自环
"""

import sys
import os

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import hid_cmd   # 复用 HID 收发实现

RESULTS = []


def check(name, ok, detail=""):
    RESULTS.append((name, ok, detail))
    mark = "PASS" if ok else "FAIL"
    print("  [%s] %-28s %s" % (mark, name, detail))
    return ok


def cmd(path, text):
    return hid_cmd.send_cmd(path, text + "\n").strip()


def main():
    with_loop = "--with-loopback" in sys.argv

    print("== 1. 查找设备 ==")
    paths = hid_cmd.enum_hid_paths()
    mine = [p for p in paths
            if ("vid_%04x" % hid_cmd.VID) in p.lower()
            and ("pid_%04x" % hid_cmd.PID) in p.lower()]
    if not check("VID_%04X&PID_%04X 存在" % (hid_cmd.VID, hid_cmd.PID),
                 bool(mine), "找到 %d 个" % len(mine)):
        print("\n设备没出现 —— 请确认 USB 已插好、数据线可用、Type-C 焊点正常")
        return 2
    dev = mine[0]

    print("\n== 2. 基本命令 ==")
    r = cmd(dev, "VER")
    check("VER", "AI-USB-HUB" in r, r)

    r = cmd(dev, "HELP")
    check("HELP", "PORT" in r and "UART" in r, r[:60])

    print("\n== 3. 状态查询 ==")
    r = cmd(dev, "STATUS")
    check("STATUS", "PORT1=" in r and "UART=" in r, r.replace("\n", " | "))

    print("\n== 4. 端口开关 ==")
    cmd(dev, "PORT 3 OFF")
    r = cmd(dev, "STATUS")
    check("PORT3 OFF 生效", "PORT3=OFF" in r, r.split("\n")[0])

    cmd(dev, "PORT 3 ON")
    r = cmd(dev, "STATUS")
    check("PORT3 ON  生效", "PORT3=ON" in r, r.split("\n")[0])

    print("\n== 5. 串口参数 ==")
    cmd(dev, "UART 921600 8N1")
    r = cmd(dev, "STATUS")
    check("改成 921600", "UART=921600" in r, r.split("\n")[-1])

    cmd(dev, "UART 115200 8N1")
    r = cmd(dev, "STATUS")
    check("改回 115200", "UART=115200" in r, r.split("\n")[-1])

    if with_loop:
        print("\n== 6. 串口自环（J6 短接 PA2-PA3）==")
        r = cmd(dev, "TEST")
        check("UART LOOPBACK", "OK" in r, r)

    print("\n== 7. 边界检查 ==")
    r = cmd(dev, "PORT 9 ON")
    check("非法端口被拒", "ERR" in r, r)
    r = cmd(dev, "UART abc")
    check("非法波特率被拒", "ERR" in r, r)
    r = cmd(dev, "NOSUCHCMD")
    check("未知命令被拒", "ERR" in r, r)

    total = len(RESULTS)
    passed = sum(1 for _, ok, _ in RESULTS if ok)
    print("\n===== 结果: %d/%d 通过 =====" % (passed, total))
    return 0 if passed == total else 1


if __name__ == "__main__":
    sys.exit(main())
