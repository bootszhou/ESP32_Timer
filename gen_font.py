#!/usr/bin/env python3
"""
gen_font.py — 生成 16x16 中文点阵字库 (C 头文件)

用法:
    python gen_font.py

输出:
    src/ui_font_cn.h

原理:
    用 Pillow 把每个汉字渲染成 16x16 灰度图, 阈值化成 1bit 位图,
    每字 32 字节 (16 行 x 2 字节/行), 按字符顺序存进数组。
    索引通过 FONT_CN_CHARS 字符串 strstr 查表得到。

    这是最笨但最可靠的办法 —— 不依赖任何外部库, 编译后直接进 Flash。
"""
import os

try:
    from PIL import Image, ImageDraw, ImageFont
except ImportError:
    raise SystemExit("需要 Pillow: pip install Pillow")

# ---------------- 需要收录的字符 ----------------
# 手写的基础集合 (界面文案)。真正的字符集会**再自动并上**源码里
# 所有 cnText()/cnTextCenter() 字面量中的汉字 —— 以前靠手写,
# 结果代码里用了"击/择/点/选/钟/长/面"这些字, 字库里没有,
# 屏幕上直接显示成空白。现在改成自动扫描, 从根上避免漏字。
BASE_CHARS = (
    # 功能名
    "翻转定时重力自定义默认天气"
    # 时间单位
    "分秒时小长面钟"
    # 星期
    "周一二三四五六日"
    # 天气状态
    "晴朗多云阴雨雪雾雷阵小中大暴"
    # 操作
    "开始暂停继续停止清零设置确认取消返回选择点击"
    # 状态提示
    "倒计到已正常运行请等待无网络连接"
    # 数字与标点(半角由 ASCII 字库处理, 这里只补全角)
    "上午下午"
)

# 允许"有意不收录"的字符(比如日志里的字, 不会画到屏上)
IGNORE = set()


def strip_comments(text):
    """去掉 C/C++ 注释, 保留字符串字面量原样

    状态机而不是正则: 正则处理不了 "http://..." 里的 // 和
    "a /* b" 这类引号内部的注释符号, 会把字符串截断。
    """
    out = []
    i, n = 0, len(text)
    state = None          # None / 'line' / 'block' / 'str' / 'chr'
    while i < n:
        c = text[i]
        nxt = text[i + 1] if i + 1 < n else ''
        if state is None:
            if c == '/' and nxt == '/':
                state = 'line'; i += 2; continue
            if c == '/' and nxt == '*':
                state = 'block'; i += 2; continue
            if c == '"':
                state = 'str'; out.append(c); i += 1; continue
            if c == "'":
                state = 'chr'; out.append(c); i += 1; continue
            out.append(c); i += 1; continue
        if state == 'line':
            if c == '\n':
                state = None; out.append(c)
            i += 1; continue
        if state == 'block':
            if c == '*' and nxt == '/':
                state = None; i += 2; continue
            # 块注释内的换行保留, 免得行号错位(这里虽然不用行号, 但无害)
            i += 1; continue
        if state in ('str', 'chr'):
            q = '"' if state == 'str' else "'"
            if c == '\\':
                out.append(c); out.append(nxt); i += 2; continue
            if c == q:
                state = None
            out.append(c); i += 1; continue
    return ''.join(out)


def strip_log_calls(text):
    """删掉 Serial.print/printf/println 的实参

    日志是从串口以 UTF-8 原样发出去的, 不经过点阵字库, 所以日志里那些
    汉字("响铃结束""超时无操作"之类)**完全不需要进字库**。每字 32 字节,
    日志用词又杂, 顺手收进去白占 Flash 还让字库表膨胀。
    只删日志调用的实参, cnText()/cnTextCenter() 的字面量照旧全收。
    """
    out = []
    i, n = 0, len(text)
    KEY = "Serial."
    while i < n:
        j = text.find(KEY, i)
        if j < 0:
            out.append(text[i:])
            break
        out.append(text[i:j])
        k = j + len(KEY)
        while k < n and (text[k].isalnum() or text[k] == "_"):
            k += 1
        name = text[j + len(KEY):k]
        if name in ("print", "printf", "println", "write"):
            while k < n and text[k] in " \t":
                k += 1
            if k < n and text[k] == "(":
                depth = 0
                while k < n:
                    if text[k] == "(":
                        depth += 1
                    elif text[k] == ")":
                        depth -= 1
                        if depth == 0:
                            k += 1
                            break
                    k += 1
                i = k
                continue
        out.append(KEY)
        i = j + len(KEY)
    return "".join(out)


def scan_source_chars():
    """扫描 src/*.cpp 里所有字符串字面量的汉字

    为什么扫"所有字面量"而不是只扫 cnText("..."):
      以前只认 cnText 的直接字面量, 结果 WiFi 设置页把文字通过变量传进去
      (fieldName() 返回 "名称"/"密码", hint 指向另一种提示串), 那些字一个
      都没被收进字库, 屏幕上就是一片空白 —— 而且编译、运行都不报错,
      只有肉眼能发现。宁可笑纳几个只出现在日志里的字, 也不要漏掉一个
      要显示的。

    为什么不把 Serial.print* 的实参排除掉:
      试过, 字库能从 381 字降到 132 字, 省 8.8KB Flash。但当前 Flash 只用了
      15%(6.5MB 里用 1MB), 省这点毫无意义; 而一旦排除规则写漏(比如某句
      界面文案恰好也在 printf 里出现过), 屏上就会冒出空心方框 —— 这种
      bug 编译不报、运行不报, 只能靠肉眼发现。宁可贵 8.8KB。

    为什么要先去注释:
      注释里常写 "唤醒屏幕" 这种带 ASCII 双引号的说明, 直接做正则会被
      当成字符串字面量, 于是一堆只存在于注释里的字也被收进字库 ——
      每个字 32 字节, 白占 Flash。
    """
    import glob
    import re

    found = []
    here = os.path.dirname(os.path.abspath(__file__))
    for path in glob.glob(os.path.join(here, "src", "*.cpp")):
        text = strip_comments(open(path, encoding="utf-8").read())
        for lit in re.findall(r'"((?:[^"\\]|\\.)*)"', text):
            for ch in lit:
                # CJK 统一表意文字区
                if 0x2E80 <= ord(ch) <= 0x9FFF and ch not in IGNORE:
                    found.append(ch)
    return found


RAW = BASE_CHARS + "".join(scan_source_chars())

# 去重并保持顺序
seen = set()
CHARS = "".join(c for c in RAW if not (c in seen or seen.add(c)))

FONT_PATH = "C:/Windows/Fonts/simhei.ttf"   # 黑体, 小字号下比宋体清晰
SIZE = 16
THRESHOLD = 110       # 0-255, 越低笔画越粗

# 个别字在黑体 16px 下笔画会糊成一坨(例如"圆"的里面全并成实心块),
# 单独换一种字形更清楚的字体渲染, 其余字符保持黑体不变。
FONT_OVERRIDE = {
    "圆": "C:/Windows/Fonts/msyh.ttc",   # 微软雅黑: 内框"员"分得开
    "环": "C:/Windows/Fonts/msyh.ttc",
}


def render(char, font):
    """渲染单字为 16x16 的 0/1 网格"""
    img = Image.new("L", (SIZE, SIZE), 0)
    d = ImageDraw.Draw(img)
    bbox = d.textbbox((0, 0), char, font=font)
    w = bbox[2] - bbox[0]
    h = bbox[3] - bbox[1]
    # 居中, 中文字通常在 16px 框里偏上, 手动 +1 微调
    x = (SIZE - w) // 2 - bbox[0]
    y = (SIZE - h) // 2 - bbox[1] + 1
    d.text((x, y), char, fill=255, font=font)

    return [[1 if img.getpixel((cx, cy)) >= THRESHOLD else 0
             for cx in range(SIZE)] for cy in range(SIZE)]


def to_bytes(grid):
    """16 行, 每行 2 字节; 高位在前"""
    out = []
    for row in grid:
        hi = 0
        lo = 0
        for x in range(8):
            if row[x]:
                hi |= (0x80 >> x)
        for x in range(8, 16):
            if row[x]:
                lo |= (0x80 >> (x - 8))
        out.append(hi)
        out.append(lo)
    return out


def main():
    if not os.path.exists(FONT_PATH):
        raise SystemExit(f"字体不存在: {FONT_PATH}")

    fonts = {}

    def font_for(ch):
        path = FONT_OVERRIDE.get(ch, FONT_PATH)
        if path not in fonts:
            fonts[path] = ImageFont.truetype(path, SIZE)
        return fonts[path]

    n = len(CHARS)
    data = []

    for ch in CHARS:
        grid = render(ch, font_for(ch))
        data.extend(to_bytes(grid))
        # 终端预览前几个字, 方便肉眼确认渲染是否正常
        if len(data) <= 32 * 3:
            print(f"--- {ch} ---")
            for row in grid:
                print("".join("#" if v else "." for v in row))

    lines = []
    lines.append("/**")
    lines.append(" * ============================================================")
    lines.append(" *  ui_font_cn.h — 16x16 中文点阵字库 (自动生成, 勿手改)")
    lines.append(" * ============================================================")
    lines.append(f" *  字符数: {n}   数据: {n*32} 字节")
    lines.append(" *  重新生成: python gen_font.py")
    lines.append(" * ============================================================")
    lines.append(" */")
    lines.append("#pragma once")
    lines.append("#include <stdint.h>")
    lines.append("")
    lines.append("#define FONT_CN_W     16")
    lines.append("#define FONT_CN_H     16")
    lines.append(f"#define FONT_CN_COUNT {n}")
    lines.append("")
    lines.append("// UTF-8 字符表, 顺序与位图数组一一对应")
    lines.append(f'static const char FONT_CN_CHARS[] = "{CHARS}";')
    lines.append("")
    lines.append("// 每个字符 32 字节 (16 行 x 2 字节)")
    lines.append("static const uint8_t FONT_CN_BITMAP[] = {")

    for i in range(0, len(data), 16):
        chunk = data[i:i + 16]
        lines.append("    " + ", ".join(f"0x{b:02X}" for b in chunk) + ",")

    lines.append("};")
    lines.append("")

    out_path = os.path.join(os.path.dirname(os.path.abspath(__file__)),
                            "src", "ui_font_cn.h")
    with open(out_path, "w", encoding="utf-8") as f:
        f.write("\n".join(lines) + "\n")

    print(f"\n生成完成: {out_path}")
    print(f"字符数 {n}, 字库 {n*32} 字节 ({n*32/1024:.1f} KB)")


if __name__ == "__main__":
    main()
