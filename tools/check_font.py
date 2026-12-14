# -*- coding: utf-8 -*-
"""检查 src/*.cpp 里真正用在字符串里的中文, 是否都在 ui_font_cn.h 里

⚠️ 不能直接对整份源码做 "..." 正则: 注释里常写 "唤醒屏幕" 这种带 ASCII
   双引号的说明文字, 会被当成字符串字面量, 于是把一堆只出现在注释里的字
   误报成"缺字"。所以先去掉注释, 再提取字符串。
"""
import re, glob, io

def strip_comments(text):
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

chars = {}
for f in sorted(glob.glob('src/*.cpp')):
    if f.endswith('touchcal.cpp') and False:
        continue
    text = strip_comments(io.open(f, encoding='utf-8').read())
    for lit in re.findall(r'"((?:[^"\\]|\\.)*)"', text):
        for ch in lit:
            if 0x2E80 <= ord(ch) <= 0x9FFF:
                chars.setdefault(ch, f)

h = io.open('src/ui_font_cn.h', encoding='utf-8').read()
m = re.search(r'FONT_CN_CHARS\[\]\s*=\s*"((?:[^"\\]|\\.)*)"', h)
font = m.group(1)

missing = [(c, f) for c, f in chars.items() if c not in font]
out = io.open('tools/font_check.txt', 'w', encoding='utf-8')
out.write('font size: %d\nused: %d\nMISSING: %d\n' % (len(font), len(chars), len(missing)))
for c, f in missing:
    out.write('  %s  U+%04X  from %s\n' % (c, ord(c), f))
out.close()
print('font=%d used=%d missing=%d -> tools/font_check.txt' % (len(font), len(chars), len(missing)))
