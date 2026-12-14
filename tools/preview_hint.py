# -*- coding: utf-8 -*-
"""用真实字库位图渲染一行屏上文字, 确认每个字都不是方块 (调试用)

用法: python tools/preview_hint.py "点击圆环选分钟" [输出.png]
"""
import io
import re
import sys

from PIL import Image

sys.stdout.reconfigure(encoding="utf-8")

HDR = r"E:\ESP32_VSCODE_PROJ\ESP32_Timer\src\ui_font_cn.h"
h = io.open(HDR, encoding="utf-8").read()
chars = re.search(r'FONT_CN_CHARS\[\]\s*=\s*"([^"]*)"', h).group(1)
body = h.split("FONT_CN_BITMAP")[1]
data = [int(x, 16) for x in re.findall(r"0x([0-9A-Fa-f]{2})", body)]

text = sys.argv[1] if len(sys.argv) > 1 else "点击圆环选分钟"
out = sys.argv[2] if len(sys.argv) > 2 else r"E:\ESP32_VSCODE_PROJ\ESP32_Timer\hint_preview.png"

S = 3          # 放大倍数
W, H = 16 * len(text) * S, 16 * S
img = Image.new("RGB", (W, H), (0, 0, 0))
px = img.load()

missing = []
for i, ch in enumerate(text):
    if ch not in chars:
        missing.append(ch)
        continue
    g = data[chars.index(ch) * 32:(chars.index(ch) + 1) * 32]
    for row in range(16):
        hi, lo = g[row * 2], g[row * 2 + 1]
        for col in range(16):
            byte = hi if col < 8 else lo
            bit = (byte >> (7 - (col % 8))) & 1
            if bit:
                for dy in range(S):
                    for dx in range(S):
                        px[i * 16 * S + col * S + dx, row * S + dy] = (200, 200, 200)

img.save(out)
print("saved", out, "missing:", missing or "none")
