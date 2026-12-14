"""
UI 预览稿: 底部三段式功能条 + 功能③ 60 分钟圆环选时
按 ui_theme.h / ui.cpp 的实际常量 1:1 画 (再放大 2 倍输出), 只作视觉确认用。
"""
from PIL import Image, ImageDraw, ImageFont

S = 2                      # 放大倍数
W, H = 240, 320
FONT = r"C:\Windows\Fonts\msyh.ttc"
FONTB = r"C:\Windows\Fonts\msyhbd.ttc"

COL_BG, COL_FG, COL_DIM = (0, 0, 0), (255, 255, 255), (128, 128, 128)
COL_CYAN, COL_CARD = (0, 255, 255), (16, 16, 32)
COL_TAB_ON, COL_TAB_EDGE = (74, 128, 184), (24, 24, 40)
COL_SEG_OFF = (16, 16, 32)
K = [(0, 200, 255), (0, 255, 170), (120, 255, 60), (220, 255, 0),
     (255, 200, 0), (255, 110, 0), (255, 50, 40)]

CN = ImageFont.truetype(FONT, 16)
CNB = ImageFont.truetype(FONTB, 16)
BIG = ImageFont.truetype(FONTB, 44)
SM = ImageFont.truetype(FONT, 12)


def ring_color(i, n):
    t = i / (n - 1) * (len(K) - 1)
    k = int(t)
    if k > len(K) - 2:
        k = len(K) - 2
    f = t - k
    return tuple(int(K[k][j] + f * (K[k + 1][j] - K[k][j])) for j in range(3))


def dim(c, f=5):
    return tuple(v // f for v in c)


def seg_ring(d, p, single=False):
    import math
    lit = int(p * 36 + 0.5)
    step, gap = 10.0, 2.0
    cx, cy, ro, ri = 120, 150, 102, 84
    for i in range(36):
        a0 = math.radians(i * step + gap / 2)
        a1 = math.radians((i + 1) * step - gap / 2)
        s0, c0, s1, c1 = math.sin(a0), math.cos(a0), math.sin(a1), math.cos(a1)
        col = ring_color(i, 36) if not single else COL_CYAN
        col = col if i < lit else dim(col)
        d.polygon([(cx + ro * s0, cy - ro * c0), (cx + ro * s1, cy - ro * c1),
                   (cx + ri * s1, cy - ri * c1), (cx + ri * s0, cy - ri * c0)],
                  fill=col)


def tabs(d, active):
    labels = ["默认", "翻转", "自定义"]
    d.rectangle([0, 286, W, 320], fill=COL_CARD)
    for i, s in enumerate(labels):
        x = i * 80
        if i == active:
            d.rectangle([x, 286, x + 80, 320], fill=COL_TAB_ON)
        elif i > 0:
            d.line([x, 286, x, 320], fill=COL_TAB_EDGE)
        fg = COL_FG if i == active else COL_DIM
        d.text((x + 40, 295), s, font=CN, fill=fg, anchor="ma")
    d.line([0, 286, W, 286], fill=COL_TAB_EDGE)


def status(d):
    d.rectangle([4, 18, 6, 22], fill=COL_DIM)
    d.rectangle([9, 14, 11, 22], fill=COL_DIM)
    d.rectangle([14, 10, 16, 22], fill=COL_DIM)
    d.text((W - 4, 8), "12-14", font=SM, fill=COL_DIM, anchor="ra")
    d.text((W - 52, 8), "周四", font=SM, fill=COL_DIM, anchor="ra")


def panel_custom():
    img = Image.new("RGB", (W, H), COL_BG)
    d = ImageDraw.Draw(img)
    status(d)
    seg_ring(d, 25 / 60)
    for i, s in enumerate(["60", "15", "30", "45"]):
        import math
        a = math.radians(i * 90)
        x, y = 120 + 112 * math.sin(a), 150 - 112 * math.cos(a)
        d.text((x, y), s, font=SM, fill=COL_DIM, anchor="mm")
    import math
    d.ellipse([120 - 82, 150 - 82, 120 + 82, 150 + 82], fill=COL_BG)
    # 上面那行圆内底色会盖住环内圈, 重新画环
    seg_ring(d, 25 / 60)
    # 与 ui_theme.h 的 DIAL_HINT_Y / DIAL_TIME_CY / DIAL_BTN_Y 保持一致
    d.text((120, 99), "点击圆环选分钟", font=CN, fill=COL_DIM, anchor="mm")
    d.text((120, 140), "25:00", font=BIG, fill=COL_CYAN, anchor="mm")
    d.rounded_rectangle([60, 172, 180, 202], radius=10, fill=COL_CYAN)
    d.text((120, 187), "开始定时", font=CN, fill=COL_BG, anchor="mm")
    tabs(d, 2)
    return img


def panel_flip():
    img = Image.new("RGB", (W, H), COL_BG)
    d = ImageDraw.Draw(img)
    status(d)
    seg_ring(d, 0.62)
    d.ellipse([120 - 82, 150 - 82, 120 + 82, 150 + 82], fill=COL_BG)
    seg_ring(d, 0.62)
    d.text((120, 142), "12:34", font=BIG, fill=COL_FG, anchor="mm")
    d.text((120, 184), "翻转中", font=CN, fill=COL_DIM, anchor="mm")
    tabs(d, 1)
    return img


a, b = panel_custom(), panel_flip()
gap = 16
out = Image.new("RGB", ((W * 2 + gap) * S, H * S), (32, 32, 32))
out.paste(a.resize((W * S, H * S), Image.LANCZOS), (0, 0))
out.paste(b.resize((W * S, H * S), Image.LANCZOS), ((W + gap) * S, 0))
out.save(r"E:\ESP32_VSCODE_PROJ\ESP32_Timer\UI预览_三段条与圆环选时.png")
print("ok")
