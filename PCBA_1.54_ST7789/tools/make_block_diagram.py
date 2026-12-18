from PIL import Image, ImageDraw, ImageFont
import math, os

W, H = 1800, 1180
BG = "#F7F9FC"
INK = "#1F2933"
MUTED = "#52606D"
POWER = "#C2410C"
POWER_FILL = "#FFF1E8"
DIGI = "#1D4ED8"
DIGI_FILL = "#EAF0FF"
AUDIO = "#15803D"
AUDIO_FILL = "#E9F8EE"
IFACE = "#475569"
IFACE_FILL = "#F1F5F9"
RAIL = "#B91C1C"

FONT_DIR = r"C:\Windows\Fonts"
def font(size, bold=False):
    name = "msyhbd.ttc" if bold else "msyh.ttc"
    return ImageFont.truetype(os.path.join(FONT_DIR, name), size)

F_TITLE = font(38, True)
F_SUB = font(20)
F_BOX_T = font(23, True)
F_BOX_S = font(17)
F_LABEL = font(17, True)
F_SMALL = font(15)

img = Image.new("RGB", (W, H), BG)
d = ImageDraw.Draw(img)

def text(x, y, s, f, fill=INK, anchor="la"):
    d.text((x, y), s, font=f, fill=fill, anchor=anchor)

def box(x, y, w, h, title, sub=None, color=DIGI, fill=DIGI_FILL, tsize=23):
    d.rounded_rectangle([x, y, x+w, y+h], radius=12, fill=fill, outline=color, width=3)
    text(x+w/2, y+12, title, font(tsize, True), color, "ma")
    if sub:
        lines = sub if isinstance(sub, (list, tuple)) else [sub]
        yy = y + 12 + tsize + 8
        for ln in lines:
            text(x+14, yy, ln, F_BOX_S, MUTED, "la")
            yy += 24
    return (x, y, x+w, y+h)

def arrow(points, color=INK, width=3, label=None, lpos=None, dashed=False):
    pts = [tuple(p) for p in points]
    for i in range(len(pts)-1):
        if dashed:
            # simple dashed line
            x1, y1 = pts[i]; x2, y2 = pts[i+1]
            dist = math.hypot(x2-x1, y2-y1)
            if dist == 0: continue
            ux, uy = (x2-x1)/dist, (y2-y1)/dist
            t = 0
            while t < dist:
                t2 = min(t+10, dist)
                d.line([(x1+ux*t, y1+uy*t), (x1+ux*t2, y1+uy*t2)], fill=color, width=width)
                t += 18
        else:
            d.line([pts[i], pts[i+1]], fill=color, width=width)
    # arrowhead on last segment
    x1, y1 = pts[-2]; x2, y2 = pts[-1]
    ang = math.atan2(y2-y1, x2-x1)
    L, Wd = 16, 9
    p1 = (x2, y2)
    p2 = (x2 - L*math.cos(ang) + Wd*math.sin(ang), y2 - L*math.sin(ang) - Wd*math.cos(ang))
    p3 = (x2 - L*math.cos(ang) - Wd*math.sin(ang), y2 - L*math.sin(ang) + Wd*math.cos(ang))
    d.polygon([p1, p2, p3], fill=color)
    if label:
        lx, ly = lpos if lpos else (x2+8, y2+8)
        bb = d.textbbox((lx, ly), label, font=F_LABEL)
        pad = 4
        d.rounded_rectangle([bb[0]-pad, bb[1]-pad, bb[2]+pad, bb[3]+pad], radius=4, fill=BG)
        text(lx, ly, label, F_LABEL, color, "la")

# title
text(60, 30, "1.54″ 240×240 ST7789 + CST816D 单板 PCBA 系统框图", F_TITLE, INK, "la")
text(60, 82, "ESP32_Timer 重设计评估稿 v0.1 · 2026-12-14 · 45×62 mm 4 层板参考方案", F_SUB, MUTED, "la")

# legend
lx = 1230
for label, col in [("电源/充电", POWER), ("数字/控制", DIGI), ("音频", AUDIO), ("接口/调试", IFACE)]:
    d.rounded_rectangle([lx, 96, lx+18, 114], radius=4, fill=col)
    text(lx+26, 94, label, F_SMALL, MUTED, "la")
    lx += 140

# power chain
usb = box(60, 200, 190, 80, "USB-C 5V", ["16P 母座 · CC 5.1k", "充电 + 原生 USB"], POWER, POWER_FILL, 22)
esd = box(300, 200, 150, 80, "ESD/PPTC", ["USBLC6-2SC6", "1.5A PPTC"], POWER, POWER_FILL, 21)
chg = box(300, 320, 200, 120, "BQ24074", ["1S 线性充电 500mA", "Power Path / TS 温控", "4.2V 终止"], POWER, POWER_FILL, 22)
bat = box(60, 470, 200, 110, "1S LiPo 1500mAh", ["45×35×8 mm · 带 PCM", "NTC 10k · 2A 保护"], POWER, POWER_FILL, 21)
sw = box(60, 630, 200, 80, "P-MOS 电源开关", ["AO3401A · 侧拨开关", "关断系统，充电独立"], POWER, POWER_FILL, 21)
buck = box(500, 470, 200, 110, "TPS63020", ["Buck-Boost 3.3V / 2A", "2.5–5.5V 输入"], POWER, POWER_FILL, 22)
boost = box(500, 640, 200, 100, "TPS61023", ["Boost 5V / 1.5A", "给功放供电"], POWER, POWER_FILL, 22)
gauge = box(60, 770, 200, 80, "MAX17048", ["I2C 0x36 · 电量计", "ModelGauge"], IFACE, IFACE_FILL, 21)

# ESP32
esp = box(760, 300, 340, 310, "ESP32-S3-WROOM-1U", ["N16R8 · 16MB Flash / 8MB PSRAM", "WiFi/BLE · 240MHz · IPEX 外置天线", "", "LCD SPI2   ·  Touch I2C", "IMU I2C    ·  Audio I2S", "USB-OTG    ·  UART0"], DIGI, DIGI_FILL, 24)

# peripherals
disp = box(1200, 190, 330, 170, "1.54″ TFT 240×240", ["ST7789 · 4-wire SPI · 3.3V", "有效区 27.72×27.72 mm", "FPC 16P / 0.5mm", "VCC / IOVCC / TP_VCC = 3.3V"], DIGI, DIGI_FILL, 23)
bl = box(1570, 200, 180, 110, "背光驱动", ["Q1 AO3400A", "GPIO15 PWM 5kHz", "LED-A/K 待实测"], DIGI, DIGI_FILL, 21)
touch = box(1200, 400, 330, 110, "CST816D 触摸", ["I2C 0x15 (待确认)", "TP_INT / TP_RST", "与 FT6336G 寄存器不同"], DIGI, DIGI_FILL, 22)
imu = box(1200, 550, 330, 100, "QMI8658A IMU", ["I2C 0x6A · INT1", "翻转/重力检测"], DIGI, DIGI_FILL, 22)
amp = box(1200, 700, 330, 150, "MAX98357A + 扬声器", ["I2S · 3.2W Class-D · 5V", "20×20×5 mm / 4Ω 3W", "腔体 ≈2cc，侧出声"], AUDIO, AUDIO_FILL, 22)

# debug / USB
uart = box(760, 690, 340, 150, "USB / UART / BOOT", ["接 ESP32 UART0 / 原生 USB", "6P：3V3/GND/TX/RX/BOOT/EN", "BOOT(GPIO0) / EN 复位", "TP：3V3/5V/VBAT/LED-K"], IFACE, IFACE_FILL, 22)

# power arrows
arrow([(250, 240), (300, 240)], POWER, 3, "5V", (258, 210))
arrow([(375, 280), (375, 320)], POWER, 3)
arrow([(300, 380), (260, 380), (260, 470)], POWER, 3, "BAT", (270, 400))
arrow([(160, 580), (160, 630)], POWER, 3)
arrow([(260, 670), (450, 670), (450, 525), (500, 525)], POWER, 3, "VSYS", (330, 640))
arrow([(400, 440), (400, 490), (500, 490)], POWER, 3, "VSYS", (410, 455))
arrow([(450, 525), (450, 690), (500, 690)], POWER, 3, "VSYS", (458, 560))

# 3V3 to ESP32 and display
arrow([(700, 500), (730, 500), (730, 150), (1365, 150), (1365, 190)], POWER, 4, "3V3 / 2A", (760, 120))
arrow([(730, 260), (760, 260), (760, 340)], POWER, 4, "3V3", (735, 265))
# 5V to amp
arrow([(700, 655), (1130, 655), (1130, 725), (1200, 725)], POWER, 4, "5V_AUDIO", (860, 625))

# ESP32 to display SPI
arrow([(1100, 350), (1200, 330)], DIGI, 3, "SPI2", (1105, 325))
# ESP32 to touch
arrow([(1100, 450), (1200, 450)], DIGI, 3, "I2C 0x15", (1105, 420))
# ESP32 to IMU
arrow([(1100, 520), (1200, 595)], DIGI, 3, "I2C 0x6A", (1105, 535))
# ESP32 to amp I2S
arrow([(1100, 600), (1150, 600), (1150, 775), (1200, 775)], AUDIO, 3, "I2S", (1155, 620))
# ESP32 to gauge (dashed)
arrow([(760, 555), (720, 555), (720, 805), (260, 805)], IFACE, 2, "I2C 0x36", (430, 775), dashed=True)
# battery to gauge sense (dashed)
arrow([(160, 580), (40, 580), (40, 810), (60, 810)], IFACE, 2, "VBAT", (46, 600), dashed=True)
# ESP32 to backlight: route below the display, around the right edge
arrow([(1100, 320), (1150, 320), (1150, 370), (1770, 370), (1770, 250), (1750, 250)], DIGI, 3, "BL PWM", (1160, 380))
# backlight to display
arrow([(1570, 250), (1530, 250)], POWER, 3)
# notes
text(60, 1050, "备注：VCC / IOVCC / TP_VCC 均为 3.3V；背光 LED-A/K 的串并联与 Vf/If 必须先用样屏实测，"
     "再决定 3.3V 直驱还是 5V/升压恒流。", F_SMALL, MUTED, "la")
text(60, 1075, "CST816D 的 7 位 I2C 地址常见为 0x15（以样品为准）；ST7789 240×240 若出现 80 行偏移，"
     "用 TFT_OFFSET / rowstart 修正。", F_SMALL, MUTED, "la")
text(60, 1100, "本图为方案级框图，去耦、ESD、匹配、测试点等细节在原理图阶段展开；天线使用 WROOM-1U + IPEX FPC，"
     "避开电池/扬声器磁体。", F_SMALL, MUTED, "la")
text(60, 1125, "3V3 经去耦后分别供触摸、IMU、电量计与背光驱动；图中为清晰起见未画全部电源分支。", F_SMALL, MUTED, "la")
text(60, 1150, "USB D+/D- 从 USB-C 直接进 ESP32 GPIO19/20；UART0（GPIO43/44）引到 6P 调试座，兼容现有 CH343 工具链。", F_SMALL, MUTED, "la")

out = os.path.join(os.path.dirname(__file__), "..", "系统框图.png")
img.save(os.path.abspath(out), "PNG")
print(os.path.abspath(out))
