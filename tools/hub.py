#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
hub.py —— AI USB HUB (CH32V203) 控制工具，跨平台

只做三件事：
  1. 三个下游 USB 端口的电源开关
  2. 外部电源开关
  3. USB CDC 串口与 USART2 的双向转发

依赖：
  HID  : Windows 无依赖（内置 ctypes 后端）；Linux/macOS 需要 pip install hidapi
  串口 : pip install pyserial

子命令：
  status                   查询四路电源状态
  port <1-3> on|off        控制 USB 端口电源
  ext on|off               控制外部电源
  term                     串口转发（stdin -> 串口，串口 -> stdout，Ctrl-C 退出）
  monitor [--seconds N]    只接收串口数据
  list                     列出设备（排查连接问题）
"""

import sys
import time
import argparse

VID = 0x1A86
PID = 0xFE0C
REPORT = 64

# ---------------------------------------------------------------- HID 后端

class HidApiBackend:
    """hidapi —— Linux / macOS / Windows 通用（pip install hidapi）"""
    name = "hidapi"

    def __init__(self):
        import hid as _hid
        self._hid = _hid

    def find(self, all=False):
        if all:
            return [{"path": d["path"]} for d in self._hid.enumerate()]
        return [d for d in self._hid.enumerate(VID, PID)]

    def open(self, dev):
        return self._hid.device().open_path(dev["path"])

    def write(self, dev, payload):
        dev.write(bytes([0x00]) + payload)       # 前置 report ID 0
        return len(payload)

    def read(self, dev, timeout_ms=200):
        data = dev.read(REPORT, timeout_ms)
        return bytes(data) if data else b""

    def close(self, dev):
        try:
            dev.close()
        except Exception:
            pass


class HidWinBackend:
    """Windows ctypes —— 无第三方依赖"""
    name = "win32"

    def __init__(self):
        import ctypes
        import ctypes.wintypes as wt
        self.ct = ctypes
        self.wt = wt
        self.hid = ctypes.WinDLL("hid.dll")
        self.setupapi = ctypes.WinDLL("setupapi.dll", use_last_error=True)
        self.k32 = ctypes.WinDLL("kernel32.dll", use_last_error=True)

        class GUID(ctypes.Structure):
            _fields_ = [("Data1", wt.DWORD), ("Data2", wt.WORD),
                        ("Data3", wt.WORD), ("Data4", ctypes.c_ubyte * 8)]

        class SP_IF(ctypes.Structure):
            _fields_ = [("cbSize", wt.DWORD), ("InterfaceClassGuid", GUID),
                        ("Flags", wt.DWORD), ("Reserved", ctypes.c_void_p)]

        class SP_DETAIL(ctypes.Structure):
            _fields_ = [("cbSize", wt.DWORD), ("DevicePath", ctypes.c_wchar * 1024)]

        self.GUID = GUID
        self.SP_IF = SP_IF
        self.SP_DETAIL = SP_DETAIL
        self.DETAIL_CB = 8 if ctypes.sizeof(ctypes.c_void_p) == 8 else 6

        hid, sa, k32 = self.hid, self.setupapi, self.k32
        hid.HidD_GetHidGuid.argtypes = [ctypes.POINTER(GUID)]
        sa.SetupDiGetClassDevsW.argtypes = [ctypes.POINTER(GUID), ctypes.c_wchar_p,
                                            ctypes.c_void_p, wt.DWORD]
        sa.SetupDiGetClassDevsW.restype = ctypes.c_void_p
        sa.SetupDiEnumDeviceInterfaces.argtypes = [ctypes.c_void_p, ctypes.c_void_p,
                                                   ctypes.POINTER(GUID), wt.DWORD,
                                                   ctypes.POINTER(SP_IF)]
        sa.SetupDiGetDeviceInterfaceDetailW.argtypes = [ctypes.c_void_p, ctypes.c_void_p,
                                                        ctypes.c_void_p, wt.DWORD,
                                                        ctypes.POINTER(wt.DWORD),
                                                        ctypes.c_void_p]
        sa.SetupDiDestroyDeviceInfoList.argtypes = [ctypes.c_void_p]
        k32.CreateFileW.argtypes = [ctypes.c_wchar_p, wt.DWORD, wt.DWORD, ctypes.c_void_p,
                                    wt.DWORD, wt.DWORD, ctypes.c_void_p]
        k32.CreateFileW.restype = ctypes.c_void_p
        k32.ReadFile.argtypes = [ctypes.c_void_p, ctypes.c_void_p, wt.DWORD,
                                 ctypes.POINTER(wt.DWORD), ctypes.c_void_p]
        k32.WriteFile.argtypes = [ctypes.c_void_p, ctypes.c_void_p, wt.DWORD,
                                  ctypes.POINTER(wt.DWORD), ctypes.c_void_p]
        k32.CloseHandle.argtypes = [ctypes.c_void_p]

    def find(self, all=False):
        ctypes = self.ct
        guid = self.GUID()
        self.hid.HidD_GetHidGuid(ctypes.byref(guid))
        hdev = self.setupapi.SetupDiGetClassDevsW(
            ctypes.byref(guid), None, None, 0x02 | 0x10)
        if not hdev:
            return []
        out = []
        did = self.SP_IF()
        did.cbSize = ctypes.sizeof(did)
        i = 0
        while self.setupapi.SetupDiEnumDeviceInterfaces(
                hdev, None, ctypes.byref(guid), i, ctypes.byref(did)):
            need = self.wt.DWORD(0)
            self.setupapi.SetupDiGetDeviceInterfaceDetailW(
                hdev, ctypes.byref(did), None, 0, ctypes.byref(need), None)
            det = self.SP_DETAIL()
            det.cbSize = self.DETAIL_CB
            if self.setupapi.SetupDiGetDeviceInterfaceDetailW(
                    hdev, ctypes.byref(did), ctypes.byref(det), need.value,
                    ctypes.byref(need), None):
                p = det.DevicePath.lower()
                if all or (("vid_%04x" % VID) in p and ("pid_%04x" % PID) in p):
                    out.append({"path": det.DevicePath})
            i += 1
        self.setupapi.SetupDiDestroyDeviceInfoList(hdev)
        return out

    def open(self, dev):
        h = self.k32.CreateFileW(dev["path"], 0x80000000 | 0x40000000, 0x1 | 0x2,
                                 None, 3, 0, None)
        if not h or h == self.ct.c_void_p(-1).value:
            raise RuntimeError("打开 HID 设备失败")
        return h

    def write(self, dev, payload):
        ctypes = self.ct
        buf = (ctypes.c_ubyte * (REPORT + 1))()
        buf[0] = 0
        for i, b in enumerate(payload[:REPORT]):
            buf[1 + i] = b
        w = self.wt.DWORD(0)
        if not self.k32.WriteFile(ctypes.c_void_p(dev), buf, REPORT + 1,
                                  ctypes.byref(w), None):
            raise RuntimeError("写 HID 报告失败")
        return w.value

    def read(self, dev, timeout_ms=200):
        ctypes = self.ct
        rb = (ctypes.c_ubyte * (REPORT + 1))()
        rd = self.wt.DWORD(0)
        if not self.k32.ReadFile(ctypes.c_void_p(dev), rb, REPORT + 1,
                                 ctypes.byref(rd), None):
            return b""
        return bytes(rb[1:rd.value])

    def close(self, dev):
        try:
            self.k32.CloseHandle(self.ct.c_void_p(dev))
        except Exception:
            pass


def make_backend():
    """优先 hidapi（跨平台），失败回退 Windows 原生"""
    try:
        import hid  # noqa: F401
        return HidApiBackend()
    except ImportError:
        pass
    if sys.platform == "win32":
        return HidWinBackend()
    return None


# ---------------------------------------------------------------- 设备操作

class Hub:
    def __init__(self, backend):
        self.be = backend
        self.dev = None

    def connect(self, timeout=5.0):
        t0 = time.time()
        while time.time() - t0 < timeout:
            devs = self.be.find()
            if devs:
                self.dev = self.be.open(devs[0])
                return True
            time.sleep(0.1)
        return False

    def close(self):
        if self.dev is not None:
            self.be.close(self.dev)
            self.dev = None

    def cmd(self, text, timeout=1.5):
        """发一条文本命令，返回回复（忽略全 0 的保活报告）"""
        payload = (text + "\r\n").encode("ascii", "replace")[:REPORT]
        payload += b"\x00" * (REPORT - len(payload))
        self.be.write(self.dev, payload)

        t0 = time.time()
        while time.time() - t0 < timeout:
            data = self.be.read(self.dev, 100)
            if not data:
                continue
            data = data.split(b"\x00")[0]
            if data.strip():
                return data.decode("ascii", "replace").strip()
        return ""


# ---------------------------------------------------------------- 串口

def serial_port():
    import serial  # noqa: F401
    from serial.tools import list_ports
    cands = [p for p in list_ports.comports() if p.vid == VID and p.pid == PID]
    return cands[0].device if cands else None


def open_serial(baud):
    import serial
    port = serial_port()
    return serial.Serial(port, baud, timeout=0.05) if port else None


# ---------------------------------------------------------------- 命令实现

def ensure_hub():
    be = make_backend()
    if be is None:
        print("缺少 HID 后端。Windows 自带；Linux/macOS 请执行: pip install hidapi",
              file=sys.stderr)
        return None
    hub = Hub(be)
    if not hub.connect():
        print("找不到设备 (VID 0x%04X / PID 0x%04X)。检查：USB 是否插好、"
              "是否被别的程序占用。" % (VID, PID), file=sys.stderr)
        return None
    return hub


def do_list(args):
    be = make_backend()
    print("HID 后端: %s" % (be.name if be else "无"))
    devs = be.find(all=args.all) if be else []
    print("HID 接口: %d 个" % len(devs))
    for d in devs[:10]:
        print("  " + str(d["path"])[-70:])
    try:
        print("串口: %s" % (serial_port() or "未找到"))
    except ImportError:
        print("串口: 未安装 pyserial（pip install pyserial）")


def do_serial(args):
    try:
        ser = open_serial(args.baud)
    except ImportError:
        print("需要 pyserial: pip install pyserial", file=sys.stderr)
        return 2
    if not ser:
        print("找不到设备的串口", file=sys.stderr)
        return 2

    print("[串口已打开 @ %d]" % args.baud, file=sys.stderr)
    t0 = time.time()
    try:
        while True:
            if args.action == "monitor" and time.time() - t0 > args.seconds:
                break
            data = ser.read(256)
            if data:
                sys.stdout.buffer.write(data)
                sys.stdout.buffer.flush()
            if args.action == "term":
                import select
                if select.select([sys.stdin], [], [], 0)[0]:
                    line = sys.stdin.buffer.readline()
                    if not line:
                        break
                    ser.write(line)
    except KeyboardInterrupt:
        pass
    finally:
        ser.close()
    return 0


def main():
    ap = argparse.ArgumentParser(description="AI USB HUB 控制工具")
    sub = ap.add_subparsers(dest="action")

    pl = sub.add_parser("list", help="列出设备")
    pl.add_argument("--all", action="store_true", help="列出所有 HID 设备（排查用）")

    sub.add_parser("status", help="查询四路电源状态")

    p = sub.add_parser("port", help="控制 USB 端口电源")
    p.add_argument("index", type=int, choices=[1, 2, 3])
    p.add_argument("state", choices=["on", "off"])

    p = sub.add_parser("ext", help="控制外部电源")
    p.add_argument("state", choices=["on", "off"])

    p = sub.add_parser("term", help="串口转发（交互）")
    p.add_argument("--baud", type=int, default=115200)

    p = sub.add_parser("monitor", help="只接收串口数据")
    p.add_argument("--seconds", type=float, default=10.0)
    p.add_argument("--baud", type=int, default=115200)

    args = ap.parse_args()
    if not args.action:
        ap.print_help()
        return 1

    if args.action == "list":
        do_list(args)
        return 0

    if args.action in ("term", "monitor"):
        return do_serial(args)

    hub = ensure_hub()
    if not hub:
        return 2
    try:
        if args.action == "status":
            print(hub.cmd("STATUS"))
        elif args.action == "port":
            print(hub.cmd("PORT %d %s" % (args.index, args.state.upper())))
            print(hub.cmd("STATUS"))
        elif args.action == "ext":
            print(hub.cmd("EXT %s" % args.state.upper()))
            print(hub.cmd("STATUS"))
        return 0
    finally:
        hub.close()


if __name__ == "__main__":
    sys.exit(main())
