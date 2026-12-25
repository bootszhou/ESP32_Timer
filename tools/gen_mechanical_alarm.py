# -*- coding: utf-8 -*-
"""
生成"机械闹铃"(双铃发条闹钟)铃声小样 —— 纯标准库, 无第三方依赖.

原理 (加性合成 + 冲击噪声, 全部确定值, 可复现):
  - 双铃闹钟的锤子来回敲两个金属铃: 每锤间隔 1/RATE 秒, 左/右铃交替被敲
    (A 略高 +0.9%, B 略低 -0.7% -> 交替击打产生"叮铃叮铃"的抖动感)
  - 每个铃 = 10 个不成整数比的金属模态 (1, 1.98, 2.56, 3.09, ... 8.4 倍基频),
    高次模态衰减更快 (tau 0.20s -> 0.02s), 敲击互相叠尾 -> 连续"铃"声
  - 每次敲击另叠加 8ms 宽带冲击噪声 (锤击"嗒"的清脆声) + 30ms 低频"闷响"
    (锤头/机芯的实体感)
  - 循环体长 2.00s, 尾巴环绕写回开头 -> 无缝循环

速度 (2026-12-25 首版 25 锤/秒嫌太快, 改慢; 现在页面里给出 8/10/12/16 锤每秒四档):
  默认 12 锤/秒 (2s 内 24 锤): 铃声小样/铃声6_机械闹铃.wav

输出 (铃声小样/):
  铃声6_机械闹铃.wav              默认 12 锤/秒, 2.00s 无缝循环
  铃声6_机械闹铃_试听6秒.wav      默认速度 3 个循环连放
  铃声6_机械闹铃_8锤每秒.wav 等   其余速度的 2s 循环小样
  铃声6_机械闹铃_试听.html        内嵌 base64, 双击即播, 各速度自动循环

用法: python tools/gen_mechanical_alarm.py
"""

import base64
import math
import os
import random
import struct
import wave

SR = 44100
LOOP_S = 2.0                       # 一个循环 2.00 秒
N = int(SR * LOOP_S)
TAIL_S = 0.50                      # 单次敲击响应的尾巴长度
TAIL_N = int(SR * TAIL_S)
PEAK = int(32767 * 0.70 * 0.75)    # 同 gen_ringtones.py: 对应 AUDIO_ALARM_VOLUME=75

# 速度候选: (标签, 2 秒内的锤数)  -> 锤/秒 = strikes / LOOP_S
RATES = [
    ("8锤每秒", 16),
    ("10锤每秒", 20),
    ("12锤每秒", 24),
    ("16锤每秒", 32),
]
DEFAULT_STRIKES = 24               # 默认 12 锤/秒
DEFAULT_LABEL = "12锤每秒"

# 金属模态: (相对基频倍数, 幅度, 衰减时间常数 s)
MODES = [
    (1.00, 0.50, 0.200),
    (1.98, 0.80, 0.130),
    (2.56, 1.00, 0.100),
    (3.09, 0.72, 0.080),
    (3.75, 0.62, 0.062),
    (4.42, 0.50, 0.050),
    (5.20, 0.38, 0.040),
    (6.05, 0.28, 0.032),
    (7.10, 0.20, 0.026),
    (8.40, 0.14, 0.020),
]

BELL_BASE = 1030.0                 # 基频 Hz (两只铃略有偏差)


def make_bell(detune, seed):
    """单次敲击响应 (list[float]) : 金属模态 + 锤击噪声 + 低频闷响"""
    rng = random.Random(seed)
    base = BELL_BASE * detune
    buf = [0.0] * TAIL_N

    # 1) 金属模态叠加 (随机初相位 -> 降低峰值因数)
    for ratio, amp, tau in MODES:
        f = base * ratio
        if f >= SR / 2 - 200:
            continue
        ph = rng.uniform(0.0, 2.0 * math.pi)
        w = 2.0 * math.pi * f / SR
        for i in range(TAIL_N):
            t = i / SR
            buf[i] += amp * math.exp(-t / tau) * math.sin(w * i + ph)

    # 2) 锤击宽带噪声 (8ms)
    n_crack = int(SR * 0.008)
    nrng = random.Random(seed + 77)
    for i in range(n_crack):
        t = i / SR
        buf[i] += nrng.uniform(-1.0, 1.0) * 0.55 * math.exp(-t / 0.0018)

    # 3) 机芯/锤头的低频闷响 (30ms)
    n_thud = int(SR * 0.030)
    for i in range(n_thud):
        t = i / SR
        buf[i] += 0.32 * math.sin(2.0 * math.pi * 190.0 * t) * math.exp(-t / 0.007)

    # 起音防咔哒 (0.25ms, 约 11 个采样)
    n_att = int(SR * 0.00025)
    for i in range(min(n_att, TAIL_N)):
        buf[i] *= i / float(n_att)
    return buf


def render_loop(strikes):
    """按给定锤数(2 秒内)合成无缝循环的 int16 PCM 列表"""
    bell_a = make_bell(+1.009, 101)   # 1 号铃: 略高
    bell_b = make_bell(-0.993, 202)   # 2 号铃: 略低
    bells = (bell_a, bell_b)

    interval = LOOP_S / strikes
    rng = random.Random(20261225)
    acc = [0.0] * N
    for k in range(strikes):
        bell = bells[k & 1]
        # 锤击力度: 交替略有强弱 + 小幅随机, 避免死板
        g = 1.0 + 0.05 * rng.uniform(-1.0, 1.0)
        g *= 1.02 if (k & 1) == 0 else 0.97
        start = int(round(k * interval * SR))
        for j in range(TAIL_N):
            idx = start + j
            if idx >= N:               # 尾巴环绕开头 -> 无缝
                idx -= N
            acc[idx] += bell[j] * g

    peak = max(abs(v) for v in acc)
    if peak <= 1e-9:
        return [0] * N
    scale = PEAK / peak

    pcm = []
    for v in acc:
        x = int(v * scale)
        if x > 32767:
            x = 32767
        elif x < -32768:
            x = -32768
        pcm.append(x)
    return pcm


def save(path, pcm):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with wave.open(path, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(SR)
        w.writeframes(struct.pack("<%dh" % len(pcm), *pcm))


def rms(pcm):
    if not pcm:
        return 0.0
    return math.sqrt(sum(float(v) * v for v in pcm) / len(pcm))


def wav_bytes(pcm):
    """把 PCM 列表打成 wav 字节 (内嵌试听页用)"""
    import io
    bio = io.BytesIO()
    with wave.open(bio, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(SR)
        w.writeframes(struct.pack("<%dh" % len(pcm), *pcm))
    return bio.getvalue()


if __name__ == "__main__":
    here = os.path.dirname(os.path.abspath(__file__))
    outdir = os.path.join(os.path.dirname(here), "铃声小样")

    cycles = {}
    for label, strikes in RATES:
        pcm = render_loop(strikes)
        cycles[strikes] = pcm
        if strikes == DEFAULT_STRIKES:
            path = os.path.join(outdir, "铃声6_机械闹铃.wav")
        else:
            path = os.path.join(outdir, "铃声6_机械闹铃_%s.wav" % label)
        save(path, pcm)
        print("%s: %s (%.2fs, RMS=%.0f)" % (label, path, len(pcm) / SR, rms(pcm)))

    loop = cycles[DEFAULT_STRIKES]
    preview = loop * 3                  # 6 秒试听 (3 个循环)
    p_prev = os.path.join(outdir, "铃声6_机械闹铃_试听6秒.wav")
    save(p_prev, preview)
    print("默认速度试听: %s" % p_prev)

    # 自包含试听页: 四档速度各一个循环播放器 (2s 无缝循环)
    rows = []
    for label, strikes in RATES:
        with open(os.path.join(outdir, "铃声6_机械闹铃.wav"
                               if strikes == DEFAULT_STRIKES
                               else "铃声6_机械闹铃_%s.wav" % label), "rb") as f:
            b64 = base64.b64encode(f.read()).decode()
        tag = " · <b>当前默认</b>" if strikes == DEFAULT_STRIKES else ""
        rows.append(
            "<div class='c'><h2>%s（%d 锤/秒）%s</h2>"
            "<audio controls loop src='data:audio/wav;base64,%s'></audio></div>"
            % (label, strikes // 2, tag, b64))

    html = """<!doctype html><meta charset="utf-8">
<title>机械闹铃 试听 · 速度可选</title>
<style>
 body{background:#12151c;color:#e8ecf4;font-family:'Segoe UI','Microsoft YaHei',sans-serif;
      max-width:760px;margin:40px auto;padding:0 20px}
 h1{font-weight:600;font-size:22px;margin-bottom:6px}
 .c{background:#1b202b;border:1px solid #2a3242;border-radius:12px;padding:16px 18px;margin:14px 0}
 h2{font-size:16px;margin:0 0 8px}
 p{color:#93a1b8;font-size:13px}
 audio{width:100%}
</style>
<h1>铃声 6 · 机械闹铃（速度可选）</h1>
<p>双铃发条闹钟: 锤子来回敲两只金属铃（基频 1030Hz 上下差约 1%），10 个非整数比金属模态 + 锤击噪声/低频闷响。
每档都是 2.00 秒无缝循环, 点播放就会一直循环。上一版是 25 锤/秒，这里改慢成四档对比，默认用 12 锤/秒。</p>
__ROWS__
""".replace("__ROWS__", "\n".join(rows))
    p_html = os.path.join(outdir, "铃声6_机械闹铃_试听.html")
    with open(p_html, "w", encoding="utf-8") as f:
        f.write(html)
    print("试听页: " + p_html)
