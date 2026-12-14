#!/usr/bin/env python3
"""
calwatch.py — 后台盯着串口, 把触摸校准相关的行写进文件。

为什么单独写: 校准需要用户用手在屏上点四个十字, 这一刻无法预测,
而 ser.py 是"发命令+收N秒"的同步模式, 窗口对不上就全是 0 命中
(之前连着几次抓不到就是这么回事)。这里常驻读取, 谁先来谁记录。
"""
import sys
import time

import serial

PORT = "COM9"
BAUD = 115200
OUT = "tools/calwatch.txt"

# 关心的行: 校准进度 / 触摸原始值 / 校准结果 / WiFi
KEYS = ("[TCA]", "[TP]", "[WCFG]", "[CLK]", "[APP]")

DURATION = float(sys.argv[1]) if len(sys.argv) > 1 else 300.0


def main():
    try:
        sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    except Exception:
        pass

    t_end = time.time() + DURATION
    n = 0
    with serial.Serial(PORT, BAUD, timeout=0.2) as sp, \
            open(OUT, "w", encoding="utf-8") as f:
        sp.reset_input_buffer()
        print(f"监听 {DURATION:.0f}s → {OUT}")
        while time.time() < t_end:
            line = sp.readline().decode("utf-8", "replace").rstrip()
            if not line:
                continue
            if any(k in line for k in KEYS):
                stamp = time.strftime("%H:%M:%S")
                rec = f"{stamp} {line}"
                print(rec)
                f.write(rec + "\n")
                f.flush()
                n += 1
    print(f"结束, 共 {n} 行 → {OUT}")


if __name__ == "__main__":
    main()
