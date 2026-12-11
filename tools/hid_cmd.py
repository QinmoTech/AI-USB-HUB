#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
hid_cmd.py —— 通过 HID 控制通道给 CH32V203 HUB 控制器发命令

用法:
    python hid_cmd.py STATUS
    python hid_cmd.py "PORT 2 ON"
    python hid_cmd.py --list                 # 只列出所有 HID 设备
    python hid_cmd.py --raw "UART 921600"    # 打印原始 64 字节响应

依赖: 只用 Python 标准库（ctypes 调 Windows hid.dll / setupapi.dll），无需安装 hidapi。
"""

import ctypes
import ctypes.wintypes as wt
import sys

VID = 0x1209
PID = 0x0002

hid = ctypes.WinDLL("hid.dll")
setupapi = ctypes.WinDLL("setupapi.dll", use_last_error=True)
k32 = ctypes.WinDLL("kernel32.dll", use_last_error=True)

DIGCF_PRESENT = 0x02
DIGCF_DEVICEINTERFACE = 0x10
GENERIC_READ = 0x80000000
GENERIC_WRITE = 0x40000000
FILE_SHARE_READ = 0x01
FILE_SHARE_WRITE = 0x02
OPEN_EXISTING = 3
INVALID_HANDLE_VALUE = ctypes.c_void_p(-1).value


class GUID(ctypes.Structure):
    _fields_ = [("Data1", wt.DWORD), ("Data2", wt.WORD), ("Data3", wt.WORD),
                ("Data4", ctypes.c_ubyte * 8)]


class SP_DEVICE_INTERFACE_DATA(ctypes.Structure):
    _fields_ = [("cbSize", wt.DWORD), ("InterfaceClassGuid", GUID),
                ("Flags", wt.DWORD), ("Reserved", ctypes.c_void_p)]


class SP_DEVICE_INTERFACE_DETAIL_DATA_W(ctypes.Structure):
    _fields_ = [("cbSize", wt.DWORD), ("DevicePath", ctypes.c_wchar * 1024)]


# ---- 必须显式声明原型，否则 64 位下指针会被截断成 32 位 ----
hid.HidD_GetHidGuid.argtypes = [ctypes.POINTER(GUID)]
hid.HidD_GetHidGuid.restype = None
hid.HidD_SetOutputReport.argtypes = [ctypes.c_void_p, ctypes.c_void_p, wt.DWORD]
hid.HidD_SetOutputReport.restype = wt.BOOL

setupapi.SetupDiGetClassDevsW.argtypes = [ctypes.POINTER(GUID), ctypes.c_wchar_p,
                                          ctypes.c_void_p, wt.DWORD]
setupapi.SetupDiGetClassDevsW.restype = ctypes.c_void_p
setupapi.SetupDiEnumDeviceInterfaces.argtypes = [ctypes.c_void_p, ctypes.c_void_p,
                                                 ctypes.POINTER(GUID), wt.DWORD,
                                                 ctypes.POINTER(SP_DEVICE_INTERFACE_DATA)]
setupapi.SetupDiEnumDeviceInterfaces.restype = wt.BOOL
setupapi.SetupDiGetDeviceInterfaceDetailW.argtypes = [ctypes.c_void_p, ctypes.c_void_p,
                                                      ctypes.c_void_p, wt.DWORD,
                                                      ctypes.POINTER(wt.DWORD),
                                                      ctypes.c_void_p]
setupapi.SetupDiGetDeviceInterfaceDetailW.restype = wt.BOOL
setupapi.SetupDiDestroyDeviceInfoList.argtypes = [ctypes.c_void_p]

k32.CreateFileW.argtypes = [ctypes.c_wchar_p, wt.DWORD, wt.DWORD, ctypes.c_void_p,
                            wt.DWORD, wt.DWORD, ctypes.c_void_p]
k32.CreateFileW.restype = ctypes.c_void_p
k32.ReadFile.argtypes = [ctypes.c_void_p, ctypes.c_void_p, wt.DWORD,
                         ctypes.POINTER(wt.DWORD), ctypes.c_void_p]
k32.ReadFile.restype = wt.BOOL
k32.CloseHandle.argtypes = [ctypes.c_void_p]
k32.CloseHandle.restype = wt.BOOL

_DETAIL_CBSIZE = 8 if ctypes.sizeof(ctypes.c_void_p) == 8 else 6


def enum_hid_paths():
    """返回所有 HID 设备路径"""
    guid = GUID()
    hid.HidD_GetHidGuid(ctypes.byref(guid))
    hdev = setupapi.SetupDiGetClassDevsW(
        ctypes.byref(guid), None, None, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE)
    if hdev == INVALID_HANDLE_VALUE:
        return []

    paths = []
    did = SP_DEVICE_INTERFACE_DATA()
    did.cbSize = ctypes.sizeof(did)
    i = 0
    while setupapi.SetupDiEnumDeviceInterfaces(hdev, None, ctypes.byref(guid), i,
                                               ctypes.byref(did)):
        need = wt.DWORD(0)
        setupapi.SetupDiGetDeviceInterfaceDetailW(
            hdev, ctypes.byref(did), None, 0, ctypes.byref(need), None)
        detail = SP_DEVICE_INTERFACE_DETAIL_DATA_W()
        detail.cbSize = _DETAIL_CBSIZE
        if setupapi.SetupDiGetDeviceInterfaceDetailW(
                hdev, ctypes.byref(did), ctypes.byref(detail), need.value,
                ctypes.byref(need), None):
            paths.append(detail.DevicePath)
        i += 1
    setupapi.SetupDiDestroyDeviceInfoList(hdev)
    return paths


def open_path(path):
    return k32.CreateFileW(path, GENERIC_READ | GENERIC_WRITE,
                           FILE_SHARE_READ | FILE_SHARE_WRITE, None,
                           OPEN_EXISTING, 0, None)


def send_cmd(path, text, raw=False):
    h = open_path(path)
    if h == INVALID_HANDLE_VALUE:
        raise RuntimeError("打开设备失败, err=%d" % ctypes.get_last_error())

    try:
        # 输出报告: 第 0 字节是 report ID(0)，后面 64 字节数据
        buf = (ctypes.c_ubyte * 65)()
        data = text.encode("ascii", "replace")[:64]
        for i, b in enumerate(data):
            buf[1 + i] = b
        if not hid.HidD_SetOutputReport(ctypes.c_void_p(h), buf, 65):
            raise RuntimeError("HidD_SetOutputReport 失败, err=%d" % ctypes.get_last_error())

        # 输入报告: 用 ReadFile 读 64 字节
        rbuf = (ctypes.c_ubyte * 64)()
        read = wt.DWORD(0)
        ok = k32.ReadFile(ctypes.c_void_p(h), rbuf, 64, ctypes.byref(read), None)
        if not ok:
            raise RuntimeError("读取响应失败, err=%d" % ctypes.get_last_error())
        n = read.value
        payload = bytes(rbuf[:n])
        if raw:
            return payload
        return payload.split(b"\x00", 1)[0].decode("ascii", "replace")
    finally:
        k32.CloseHandle(ctypes.c_void_p(h))


def main():
    args = sys.argv[1:]
    if not args:
        print(__doc__)
        return 1

    paths = enum_hid_paths()
    mine = [p for p in paths if ("vid_%04x" % VID) in p.lower() and
            ("pid_%04x" % PID) in p.lower()]

    if args[0] == "--list":
        for p in paths:
            print(p)
        print("\n匹配 VID_%04X&PID_%04X: %d 个" % (VID, PID, len(mine)))
        return 0

    if not mine:
        print("没找到 VID_%04X&PID_%04X 的 HID 设备。" % (VID, PID))
        print("请确认：① 板子 USB 已插 ② 固件已烧录 ③ 设备管理器里有 HID 设备")
        return 2

    raw = False
    if args[0] == "--raw":
        raw = True
        args = args[1:]

    text = " ".join(args)
    print("-> %s" % text)
    try:
        resp = send_cmd(mine[0], text + "\n", raw=raw)
    except Exception as e:
        print("错误: %s" % e)
        return 3

    if raw:
        print("<-", resp.hex(" "))
    else:
        print("<- %s" % resp)
    return 0


if __name__ == "__main__":
    sys.exit(main())
