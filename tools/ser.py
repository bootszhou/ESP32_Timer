#!/usr/bin/env python3
"""
ser.py — 通过串口向板子发命令并打印回来的内容。

用法:
    python tools/ser.py "b"             # 发一个字符, 默认等 2 秒
    python tools/ser.py "b" -w 3        # 发完后等 3 秒的输出
    python tools/ser.py "1" "s" -w 2    # 依次发多个

为什么写这个: `pio device monitor` 是交互式的, 在自动化环境里拿不到输出,
也没法按需发命令。直接用 pyserial 打开同一个口, 发命令 + 收 N 秒日志就够了。
"""
import argparse
import sys
import time

import serial

PORT = "COM9"
BAUD = 115200


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("commands", nargs="+", help="要发送的命令(逐个发)")
    ap.add_argument("-w", "--wait", type=float, default=2.0, help="每个命令后等待秒数")
    ap.add_argument("-e", "--enter", action="store_true",
                    help="发完再补一个回车(整行命令用)")
    ap.add_argument("-p", "--port", default=PORT)
    ap.add_argument("--step", type=float, default=0.0,
                    help="每条命令之间的停顿(秒), 给需要时间的动作留余地")
    ap.add_argument("-d", "--delay", type=float, default=0.0,
                    help="所有命令发完后统一再等多久才关串口(收长周期日志用)")
    ap.add_argument("-s", "--settle", type=float, default=0.4,
                    help="开串口后先等多久再发命令(默认 0.4s)")
    args = ap.parse_args()

    # 终端是 GBK 时中文会乱码, 强制 UTF-8 输出
    try:
        sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    except Exception:
        pass

    # ⚠️ 打开串口时 DTR/RTS 会被拉低, 这两个脚经板上的自动下载电路接到
    #    EN/GPIO0, 等于**每次开串口都把板子复位一次**。之前每条命令都
    #    只能看到一串启动日志、看不到返回值, 就是这个原因。
    #    先建对象但不开口, 手动把 DTR/RTS 设好再 open()。
    sp = serial.Serial()
    sp.port = args.port
    sp.baudrate = BAUD
    sp.timeout = 0.2
    sp.dtr = False
    sp.rts = False
    sp.open()
    try:
        time.sleep(args.settle)
        sp.reset_input_buffer()
        for cmd in args.commands:
            sp.write(cmd.encode())
            if args.enter:
                sp.write(b"\n")
            sp.flush()
            if args.step > 0 and cmd is not args.commands[-1]:
                time.sleep(args.step)
            t0 = time.time()
            out = []
            while time.time() - t0 < args.wait:
                chunk = sp.read(4096)
                if chunk:
                    out.append(chunk.decode("utf-8", "replace"))
            print(f"----- {cmd!r} -----")
            print("".join(out).rstrip())
        if args.delay > 0:
            t0 = time.time()
            tail = []
            while time.time() - t0 < args.delay:
                chunk = sp.read(4096)
                if chunk:
                    tail.append(chunk.decode("utf-8", "replace"))
            if tail:
                print("----- (后续) -----")
                print("".join(tail).rstrip())
    finally:
        sp.close()


if __name__ == "__main__":
    main()
