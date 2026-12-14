# -*- coding: utf-8 -*-
import io
import re
import sys

sys.stdout.reconfigure(encoding="utf-8")

h = io.open(r"E:\ESP32_VSCODE_PROJ\ESP32_Timer\src\ui_font_cn.h", encoding="utf-8").read()
chars = re.search(r'FONT_CN_CHARS\[\]\s*=\s*"([^"]*)"', h).group(1)
body = h.split("FONT_CN_BITMAP")[1]
data = [int(x, 16) for x in re.findall(r"0x([0-9A-Fa-f]{2})", body)]
print("chars", len(chars), "bytes", len(data), "glyphs", len(data) // 32)
for ch in sys.argv[1] if len(sys.argv) > 1 else "圆环":
    i = chars.index(ch)
    g = data[i * 32:(i + 1) * 32]
    print("--- %s U+%04X idx=%d ---" % (ch, ord(ch), i))
    for r in range(16):
        hi, lo = g[r * 2], g[r * 2 + 1]
        print("".join("#" if (byte >> (7 - b)) & 1 else "." for byte in (hi, lo) for b in range(8)))
