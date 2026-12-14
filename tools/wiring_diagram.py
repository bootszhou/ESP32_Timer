# -*- coding: utf-8 -*-
"""
接线对应图 v2 —— 按模块【实物排针顺序】重排
MAX98357AETE(功放) / INMP441(麦克风) / QMI8658A(IMU) → ESP32-S3-DevKitC-1 N16R8
"""
import os
from PIL import Image, ImageDraw, ImageFont

S = 2
W, H = 1680, 1240

FONT = r"C:\Windows\Fonts\msyh.ttc"
FONTB = r"C:\Windows\Fonts\msyhbd.ttc"

BG = "#F4F6F9"
CARD = "#FFFFFF"
BORDER = "#D8DEE7"
TXT = "#1F2937"
MUTED = "#5B6472"
FAINT = "#98A2B3"
AMP = "#E8590C"
MIC = "#1C7ED6"
I2C = "#2F9E44"
V5 = "#C92A2A"
V3 = "#B8860B"
GNDN = "#495057"
HEAD = "#243447"

img = Image.new("RGB", (W * S, H * S), BG)
d = ImageDraw.Draw(img)
_fc = {}


def font(size, bold=False):
    k = (size, bold)
    if k not in _fc:
        _fc[k] = ImageFont.truetype(FONTB if bold else FONT, int(size * S))
    return _fc[k]


def text(x, y, s, size=14, color=TXT, bold=False, anchor="la"):
    d.text((x * S, y * S), s, font=font(size, bold), fill=color, anchor=anchor)


def tw(s, size, bold=False):
    return d.textlength(s, font=font(size, bold)) / S


def rr(x1, y1, x2, y2, r=10, fill=CARD, outline=BORDER, width=1.4):
    d.rounded_rectangle([x1 * S, y1 * S, x2 * S, y2 * S], radius=r * S,
                        fill=fill, outline=outline, width=int(width * S))


def line(pts, color, width=2.4, dash=False):
    pts = [(x * S, y * S) for x, y in pts]
    if not dash:
        d.line(pts, fill=color, width=int(width * S), joint="curve")
        return
    for i in range(len(pts) - 1):
        (x1, y1), (x2, y2) = pts[i], pts[i + 1]
        ln = ((x2 - x1) ** 2 + (y2 - y1) ** 2) ** 0.5
        n = max(1, int(ln / (12 * S)))
        for k in range(n):
            a, b = k / n, (k + 0.55) / n
            d.line([(x1 + (x2 - x1) * a, y1 + (y2 - y1) * a),
                    (x1 + (x2 - x1) * b, y1 + (y2 - y1) * b)],
                   fill=color, width=int(width * S))


def dot(x, y, r=4.2, color=TXT):
    d.ellipse([(x - r) * S, (y - r) * S, (x + r) * S, (y + r) * S], fill=color)


def pill_right(x_right, y, label, fg="#fff", bg=MUTED, size=11, h=19):
    w = tw(label, size, True) + 15
    x1 = x_right - w
    d.rounded_rectangle([x1 * S, (y - h / 2) * S, x_right * S, (y + h / 2) * S],
                        radius=(h / 2) * S, fill=bg)
    text((x1 + x_right) / 2, y, label, size, fg, True, anchor="mm")
    return x1


# ================= 标题 =================
text(48, 22, "ESP32-S3 音频 + 六轴 IMU 接线对应图（按实物排针重排）", 28, TXT, True)
text(48, 64, "MAX98357AETE · INMP441 · QMI8658A  →  ESP32-S3-DevKitC-1 N16R8"
            "      功放 / 麦克风各 3 根信号直连，电源与地三个模块共用", 14, MUTED)
line([(48, 88), (1632, 88)], "#E2E7EE", 1.2)

# ================= 板子 =================
BX1, BX2, BY1, BY2 = 640, 1040, 126, 1006
rr(BX1, BY1, BX2, BY2, r=12, fill=CARD, outline="#C9D1DB", width=1.6)
d.rounded_rectangle([BX1 * S, BY1 * S, BX2 * S, (BY1 + 44) * S], radius=12 * S, fill=HEAD)
d.rectangle([BX1 * S, (BY1 + 30) * S, BX2 * S, (BY1 + 44) * S], fill=HEAD)
text(BX1 + 18, BY1 + 22, "ESP32-S3-DevKitC-1 · N16R8", 14, "#FFFFFF", True, anchor="lm")

LEFT = [
    ("3V3", "电源输出", V3), ("3V3", "电源输出", V3), ("RST", "复位", None),
    ("4", "触摸 INT", None), ("5", "I2C SDA", I2C), ("6", "触摸 RST", None),
    ("7", "I2C SCL", I2C), ("15", "LCD 背光", None), ("16", "LCD SCK", None),
    ("17", "LCD MOSI", None), ("18", "LCD DC", None), ("8", "LCD RST", None),
    ("3", "strapping", None), ("46", "strapping", None), ("9", "LCD CS", None),
    ("10", "IMU INT1", I2C), ("11", "蜂鸣器", None),
    ("12", "I2S0 DIN", AMP), ("13", "I2S0 BCLK", AMP), ("14", "I2S0 LRC", AMP),
    ("5V", "电源输出", V5), ("GND", "公共地", GNDN),
]
RIGHT = [
    ("G", "地", GNDN), ("TX", "UART0 · 43", None), ("RX", "UART0 · 44", None),
    ("1", "I2S1 WS", MIC), ("2", "I2S1 SD", MIC), ("42", "I2S1 SCK · JTAG", MIC),
    ("41", "空闲 · JTAG", None), ("40", "按键3", None), ("39", "按键2", None),
    ("38", "按键1", None),
]

YL, YR, STEP = 172, 200, 36
PIN_Y = {}
for i, (silk, func, col) in enumerate(LEFT):
    y = YL + i * STEP
    PIN_Y[("L", i + 1)] = y
    dot(BX1 + 4, y, 4.2, col or "#C9D1DB")
    text(BX1 + 18, y, silk, 13.5, TXT if col else MUTED, True, anchor="lm")
    text(BX1 + 62, y, func, 10.6, col or FAINT, anchor="lm")

for i, (silk, func, col) in enumerate(RIGHT):
    y = YR + i * STEP
    PIN_Y[("R", silk)] = y
    dot(BX2 - 4, y, 4.2, col or "#C9D1DB")
    text(BX2 - 18, y, silk, 13.5, TXT if col else MUTED, True, anchor="rm")
    text(BX2 - 58, y, func, 10.6, col or FAINT, anchor="rm")

text(BX1 + 18, 950, "左列：丝印自上而下；12/13/14 是最后三个空闲针", 10.2, AMP)
text(BX1 + 18, 968, "　　　5V / GND 紧随其后（第 21 / 22 针）", 10.2, MUTED)
text(BX1 + 18, 986, "右列：42 = JTAG，占用后无法 USB-JTAG 调试", 10.2, MIC)

# ================= 卡片 =================
def header(x1, y, no, name, sub, color):
    d.rounded_rectangle([(x1 + 4) * S, (y + 10) * S, (x1 + 9) * S, (y + 44) * S],
                        radius=3 * S, fill=color)
    text(x1 + 20, y + 14, no, 14, color, True)
    text(x1 + 40, y + 11, name, 17, TXT, True)
    text(x1 + 40, y + 35, sub, 11, MUTED)


# ---------- ① 功放 ----------
AX1, AX2 = 48, 560
rr(AX1, 556, AX2, 952)
header(AX1, 556, "①", "MAX98357AETE",
       "I2S 功放 3.2W @5V · 实物排针自上而下：VCC GND SD GAIN DIN BCLK LRC", AMP)

AMP_ROWS = [
    (640, "VCC",  "5V（2.5–5.5V）", "5V", V5, False),
    (676, "GND",  "共地", "GND", GNDN, False),
    (712, "SD",   "拉低=关断，拉高=左声道", "接 VCC 5V", "#B65C1E", False),
    (748, "GAIN", "悬空=9dB，接GND=15dB", "悬空", FAINT, False),
    (784, "DIN",  "I2S 数据", "GPIO12", AMP, True),
    (820, "BCLK", "I2S 位时钟", "GPIO13", AMP, True),
    (856, "LRC",  "I2S 左右时钟", "GPIO14", AMP, True),
]
for y, name, note, right, col, wire in AMP_ROWS:
    text(AX1 + 22, y, name, 14.5, TXT, True, anchor="lm")
    text(AX1 + 86, y, note, 10.6, MUTED, anchor="lm")
    if wire:
        text(AX2 - 20, y, right, 12.5, col, True, anchor="rm")
        dot(AX2 - 6, y, 3.6, col)
    else:
        pill_right(AX2 - 10, y, right, "#fff", col)

# SD → VCC 跳线（模块上就地短接）
line([(AX2, 640), (AX2 + 11, 640), (AX2 + 11, 712), (AX2, 712)], "#B65C1E", 1.6, dash=True)
text(AX2 + 15, 668, "SD↔VCC", 8.6, "#B65C1E", anchor="lm")

# 喇叭端子
d.rounded_rectangle([(AX1 + 16) * S, 872 * S, (AX1 + 250) * S, 934 * S],
                    radius=7 * S, fill="#F3F4F6", outline="#CBD5E1")
text(AX1 + 34, 903, "+", 16, TXT, True, anchor="mm")
text(AX1 + 76, 903, "−", 16, TXT, True, anchor="mm")
text(AX1 + 100, 892, "喇叭 4Ω / 8Ω", 10.6, TXT, True, anchor="lm")
text(AX1 + 100, 912, "接左侧螺钉端子 · 两端都不接 GND", 10.2, MUTED, anchor="lm")

# ---------- ② 麦克风 ----------
MX1, MX2 = 1120, 1632
rr(MX1, 126, MX2, 476)
header(MX1, 126, "②", "INMP441",
       "I2S 麦克风 24bit / 3.3V · 实物 2×3 双排，下表按列展开", MIC)

MIC_ROWS = [
    (200, "GND", "第1列上 · 公共地", "G 针", GNDN, True),
    (236, "L/R", "第1列下 · 声道选择", "→ GND", GNDN, False),
    (272, "VDD", "第2列上 · 严禁 5V", "3V3", V3, False),
    (308, "WS",  "第2列下 · 左右时钟", "GPIO1", MIC, True),
    (344, "SD",  "第3列上 · 数据输出", "GPIO2", MIC, True),
    (380, "SCK", "第3列下 · 位时钟", "GPIO42", MIC, True),
]
for y, name, note, right, col, wire in MIC_ROWS:
    text(MX1 + 92, y, name, 14.5, TXT, True, anchor="lm")
    text(MX1 + 150, y, note, 10.6, MUTED, anchor="lm")
    if wire:
        text(MX1 + 80, y, right, 11.8, col, True, anchor="rm")
        dot(MX1 + 2, y, 3.6, col)
    else:
        pill_right(MX2 - 12, y, right, "#fff", col)
        line([(MX2 - 6, y), (MX2 - 14, y)], col, 2.0)

# L/R → GND 短接（卡片内侧竖虚线）
line([(MX1 + 16, 200), (MX1 + 16, 236)], GNDN, 1.6, dash=True)
dot(MX1 + 16, 200, 2.6, GNDN)
dot(MX1 + 16, 236, 2.6, GNDN)
text(MX1 + 22, 219, "1cm", 8.4, GNDN, anchor="lm")

# 实物焊盘图
gx, gy = MX1 + 300, 320
text(gx, 300, "实物焊盘（俯视）", 9.6, FAINT)
grid = [("GND", "VDD", "SD"), ("L/R", "WS", "SCK")]
for r, rowp in enumerate(grid):
    for c, nm in enumerate(rowp):
        cx, cy = gx + 20 + c * 62, gy + 22 + r * 44
        d.ellipse([(cx - 8) * S, (cy - 8) * S, (cx + 8) * S, (cy + 8) * S],
                  fill="#E8EDF3", outline="#8FA0B5")
        text(cx, cy + 20, nm, 8.4, MUTED, anchor="mm")

text(MX1 + 20, 440, "L/R 与 GND 之间用短线短接 → 右声道", 9.8, MUTED)
text(MX1 + 20, 458, "INMP441 无 LDO，VDD 只能 3.3V", 9.8, MIC)

# ---------- ③ IMU ----------
IX1, IX2 = 48, 560
rr(IX1, 126, IX2, 430)
header(IX1, 126, "③", "QMI8658A", "六轴 IMU · I2C 0x6A · 沿用现有接线，无需改动", I2C)

IMU_ROWS = [
    (200, "VCC",  "3.3V", "3V3", V3, False),
    (236, "GND",  "共地", "GND", GNDN, False),
    (272, "SDA",  "与触摸共用总线", "GPIO5", I2C, True),
    (308, "SCL",  "与触摸共用总线", "GPIO7", I2C, True),
    (344, "INT1", "翻转 / 唤醒中断", "GPIO10", I2C, True),
    (380, "AD0",  "接 GND → 地址 0x6A", "→ GND", GNDN, False),
]
for y, name, note, right, col, wire in IMU_ROWS:
    text(IX1 + 22, y, name, 14.5, TXT, True, anchor="lm")
    text(IX1 + 96, y, note, 10.6, MUTED, anchor="lm")
    if wire:
        text(IX2 - 20, y, right, 12.5, col, True, anchor="rm")
        dot(IX2 - 6, y, 3.6, col)
    else:
        pill_right(IX2 - 10, y, right, "#fff", col)

# ================= 导线 =================
for y in (784, 820, 856):
    line([(AX2, y), (BX1, y)], AMP, 2.4)

for y in (200, 308, 344, 380):
    line([(MX1, y), (BX2, y)], (GNDN if y == 200 else MIC), 2.4)

line([(IX2, 272), (612, 272), (612, 316), (BX1, 316)], I2C, 2.4)
line([(IX2, 308), (592, 308), (592, 388), (BX1, 388)], I2C, 2.4)
line([(IX2, 344), (572, 344), (572, 712), (BX1, 712)], I2C, 2.4)

# ================= 底部 =================
PY1, PY2 = 1030, 1216
rr(48, PY1, 840, PY2)
text(64, PY1 + 12, "电源 / 地：三个模块挂在同一条线上", 13, TXT, True)


def rail(y, label, color, taps):
    text(64, y, label, 11.5, color, True, anchor="lm")
    dot(190, y, 3.4, color)
    line([(190, y), (462, y)], color, 2.4)
    if len(taps) == 1:
        text(478, y, taps[0], 11.2, MUTED, anchor="lm")
        return
    ys = [y + (i - (len(taps) - 1) / 2) * 25 for i in range(len(taps))]
    line([(462, ys[0]), (462, ys[-1])], color, 2.4)
    for ty, lab in zip(ys, taps):
        line([(462, ty), (472, ty)], color, 2.4)
        text(480, ty, lab, 11.2, MUTED, anchor="lm")


rail(1078, "ESP32 5V", V5, ["MAX98357A  VCC"])
rail(1126, "ESP32 3V3", V3, ["INMP441  VDD", "QMI8658A  VCC"])
rail(1180, "ESP32 GND", GNDN, ["MAX98357A  GND", "INMP441  GND", "QMI8658A  GND"])

rr(856, PY1, 1632, PY2)
text(872, PY1 + 12, "接线要点", 13, "#C2410C", True)
NOTES = [
    ("两路 I2S 必须分开", "功放走 I2S0、麦克风走 I2S1，BCLK/WS 不能并联（旧驱动不支持全双工）"),
    ("麦克风只吃 3.3V", "INMP441 无 LDO，接 5V 立即损坏；只有功放 VCC 用 5V"),
    ("喇叭不接地", "MAX98357A 是 BTL 差分输出，SPK− 接 GND 会保护/发烫"),
    ("SD / GAIN 是选择脚", "SD 拉高=左声道（接模块自己的 VCC=5V，别接 3V3）；GAIN 悬空=9dB"),
    ("3V3 / GND 可串接", "总电流 < 300mA，一进一出即可，不必单独拉线"),
]
ny = PY1 + 44
for h, b in NOTES:
    text(872, ny, "·", 12, "#C2410C", True, anchor="lm")
    text(886, ny, h, 11.2, TXT, True, anchor="lm")
    text(886 + tw(h, 11.2, True) + 8, ny, b, 10.4, MUTED, anchor="lm")
    ny += 30

img = img.resize((W, H), Image.LANCZOS)
out = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))),
                   "接线图_音频与IMU.png")
img.save(out)
print("saved:", out, img.size)