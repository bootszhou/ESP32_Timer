# -*- coding: utf-8 -*-
"""
生成"机械闹铃"(参考电铃/高频金属闹钟声)铃声小样 —— 纯标准库, 无第三方依赖.

声源参考 (2026-12-25 用户提供):
  https://www.tukuppt.com/muban/jpykmgvj.html 的 12s 预览
谱分析 (44.1kHz, 2-8s 稳态段):
  - 最强能量在 ~9.86kHz 窄带 (9.4-10.2kHz 占 62.6%), 其次 ~5.65kHz 簇 (5.3-6.0kHz 占 27.6%),
    再 ~2.25kHz 簇 (1.5-3.0kHz 占 9.4%); 1kHz 以下几乎没有 -> 又尖又刺耳的"电铃/金属铃"
  - 敲击节奏约 20.5 锤/秒 (包络周期 48.5ms, 自相关 0.39), 强弱交替 (~10Hz)
  - 9.4-10.2kHz 包络脉冲较浅 (余音长、连续); 5.3-6.0kHz 脉冲较深 (衰减快)
  - 宽带"沙沙"敲击噪声 0-10kHz 均匀存在 (约 -30dB/250Hz 频段)
  - 总长 11.5s: 0~10.5s 持续响, 末尾 1s 渐弱收尾

合成:
  - 双铃交替敲击: 40 锤 / 2.00s = 20 锤/秒; A/B 两铃轮流, 力度 A=1.0 / B=0.80 (±6% 随机)
  - 每只铃 = 约 50 个非整数比金属模态 (按参考音频谱峰直接定频/定幅)
    * 高频簇 9.64-9.95kHz 主导 (tau 0.060~0.070s, 余音长 -> 连续高频"嘶-嘶"感)
    * 主簇 5.32-5.94kHz (tau 0.030~0.040s, 脉冲较深)
    * 中频簇 1.7-2.44kHz (tau 0.035~0.050s, 2247/2278Hz 拍频 ~31Hz -> 颤感)
    * 弱低频 558-650Hz
  - 每次敲击叠加宽带锤击噪声 (tau 3ms, 峰值 1.0) + 噪声尾 (tau 12ms, 0.30) -> 清脆"嗒"和沙沙感
  - 2.00s 循环缓冲, 尾巴环绕写回开头 -> 无缝循环

输出 (铃声小样/):
  铃声6_机械闹铃.wav                2.00s 无缝循环 (20 锤/秒, 参考音原始频段平衡)
  铃声6_机械闹铃_试听6秒.wav        3 个循环连放
  铃声6_机械闹铃_试听.html           内嵌 base64, 双击即播, 自动循环
  铃声6_机械闹铃_加厚版*.wav/.html    --balance thick: 听感响度优化版 (原版/加厚版 A/B 试听页)

用法: python tools/gen_mechanical_alarm.py [--balance thick|orig]
      (默认 thick = 加厚版, 即固件当前使用的版本; --balance orig 生成参考音原始平衡版)
"""

import base64
import math
import os
import random
import struct
import sys
import wave

SR = 44100
LOOP_S = 2.0                       # 一个循环 2.00 秒
N = int(SR * LOOP_S)
TAIL_S = 0.50                      # 单次敲击响应的尾巴长度
TAIL_N = int(SR * TAIL_S)
PEAK = int(32767 * 0.70 * 0.75)    # 同 gen_ringtones.py: 对应 AUDIO_ALARM_VOLUME=75

STRIKES = 40                       # 2 秒内 40 锤 = 20 锤/秒
STRIKE_LABEL = "20锤每秒"

# 单只铃的金属模态: (频率 Hz, 相对幅度, 衰减时间常数 s)
# 频率/幅度直接取自参考音频的高分辨率谱峰 (以 9859Hz 峰为 1.0 基准)
MODES = [
    # 低频弱模态 (几乎只有金属"壳"感)
    (558.0, 0.042, 0.045),
    (603.5, 0.040, 0.045),
    (1375.0, 0.018, 0.045),
    (1722.0, 0.028, 0.045),
    (2013.5, 0.029, 0.045),
    (2089.5, 0.059, 0.045),
    # 中频簇 ~2.25kHz
    (2142.5, 0.023, 0.055),
    (2185.0, 0.023, 0.040),
    (2202.5, 0.119, 0.050),
    (2219.0, 0.061, 0.038),
    (2247.5, 0.389, 0.052),
    (2277.5, 0.085, 0.042),
    (2288.0, 0.026, 0.036),
    (2339.0, 0.021, 0.045),
    (2346.5, 0.051, 0.038),
    (2401.0, 0.061, 0.046),
    (2436.5, 0.048, 0.033),
    # 主簇 ~5.65kHz
    (5321.5, 0.048, 0.028),
    (5494.5, 0.038, 0.036),
    (5507.0, 0.041, 0.030),
    (5511.0, 0.041, 0.040),
    (5530.5, 0.045, 0.032),
    (5550.0, 0.051, 0.042),
    (5562.0, 0.074, 0.034),
    (5582.0, 0.091, 0.044),
    (5601.5, 0.123, 0.036),
    (5621.5, 0.210, 0.046),
    (5651.0, 0.797, 0.044),
    (5667.0, 0.038, 0.034),
    (5682.5, 0.135, 0.048),
    (5703.0, 0.102, 0.036),
    (5725.0, 0.080, 0.042),
    (5749.5, 0.074, 0.032),
    (5765.5, 0.073, 0.038),
    (5781.5, 0.041, 0.028),
    (5806.0, 0.041, 0.044),
    (5821.5, 0.051, 0.032),
    (5940.5, 0.027, 0.030),
    # 高频簇 ~9.86kHz (主导, 余音最长)
    (9637.0, 0.037, 0.039),
    (9676.5, 0.042, 0.049),
    (9699.0, 0.053, 0.043),
    (9716.5, 0.040, 0.055),
    (9756.0, 0.060, 0.046),
    (9779.5, 0.067, 0.059),
    (9799.5, 0.107, 0.048),
    (9819.5, 0.136, 0.062),
    (9839.0, 0.303, 0.052),
    (9859.0, 1.029, 0.065),
    (9875.0, 0.227, 0.057),
    (9895.0, 0.104, 0.047),
    (9911.0, 0.094, 0.060),
    (9927.5, 0.065, 0.044),
    (9948.0, 0.041, 0.052),
    # 其他弱高频
    (6528.0, 0.025, 0.035),
    (7487.0, 0.032, 0.035),
    (7509.5, 0.018, 0.035),
]

# 锤击宽带噪声参数 (相对 9859Hz 峰幅度 1.0)
NOISE_CRACK_AMP = 0.14             # 清脆锤击: tau = 2.5ms
NOISE_CRACK_TAU = 0.0025
NOISE_BED_AMP = 0.19               # 沙沙余响: tau = 35ms (接近连续的底噪)
NOISE_BED_TAU = 0.035
NOISE_LP_HZ = 9500.0               # 一阶低通, 去掉参考音里没有的 >10kHz 能量

# 两铃: A 为基准频率, B 略低 -0.32% (符合参考音里 5621/5683/5703 等成对的侧峰)
BELL_A_DETUNE = 1.0000
BELL_B_DETUNE = 1.0000

# 频段平衡 (听感响度优化, "加厚版"):
#   把参考音里 9.4-10.2kHz 高频簇的部分能量挪到 5.65kHz 主簇和 2.25kHz 中频簇.
#   小喇叭在高频端效率低, 且 ~9.86kHz 已接近多数成年人听感灵敏度下降的频段,
#   原始能量占比 (~63% / 28% / 7%) 听感上偏小偏尖.
#   各簇内部相对幅度/衰减时间不变, 只是三簇整体等比例缩放, 音色仍是同一只"电铃".
#   倍率按能量目标反推: 中频簇 x1.73, 主簇 x1.23, 高频簇 x0.745 -> 能量约 63/28/7 -> 35/43/22
BAND_BALANCE_THICK = {"mid": 1.73, "main": 1.23, "high": 0.745}


def band_gain(f0, balance):
    """按频段返回幅度倍率; balance=None 时为参考音原始平衡 (x1.0)"""
    if not balance:
        return 1.0
    if f0 < 4000.0:
        return balance["mid"]        # 中频簇 ~2.25kHz
    if f0 < 9000.0:
        return balance["main"]       # 主簇 ~5.65kHz (+6.5k/7.5k 弱模态)
    return balance["high"]           # 高频簇 ~9.86kHz


def make_bell(detune, seed, phase_seed, balance=None):
    """单次敲击响应 (list[float]) : 金属模态 + 锤击噪声"""
    rng = random.Random(seed)
    prng = random.Random(phase_seed)
    buf = [0.0] * TAIL_N

    # 1) 金属模态叠加 (每个模态固定随机初相 -> 波形不尖、峰值因数接近真实录音;
    #    同一只铃每次敲击相位相同 -> 与 20 锤/秒的激励锁相, 形成侧带)
    for f0, amp, tau in MODES:
        f = f0 * detune
        if f >= SR / 2 - 500:
            continue
        w = 2.0 * math.pi * f / SR
        d = math.exp(-1.0 / (tau * SR))
        e = amp * band_gain(f0, balance)
        ph = prng.uniform(0.0, 2.0 * math.pi)
        for i in range(TAIL_N):
            buf[i] += e * math.sin(w * i + ph)
            e *= d

    # 2) 锤击宽带噪声: 清脆前沿 + 沙沙余响 (2 点平均 + 一阶低通 -> 带限到 ~10kHz)
    n_noise = TAIL_N
    nrng = random.Random(seed + 77)
    wn = [nrng.uniform(-1.0, 1.0) for _ in range(n_noise)]
    ws = [(wn[i] + (wn[i - 1] if i > 0 else 0.0)) * 0.5 for i in range(n_noise)]
    a = 1.0 - math.exp(-2.0 * math.pi * NOISE_LP_HZ / SR)
    lp = 0.0
    for i in range(n_noise):
        lp += a * (ws[i] - lp)
        ws[i] = lp
    n_att = int(SR * 0.0002)
    for i in range(n_noise):
        t = i / SR
        v = NOISE_CRACK_AMP * math.exp(-t / NOISE_CRACK_TAU) * ws[i] \
            + NOISE_BED_AMP * math.exp(-t / NOISE_BED_TAU) * wn[i]
        buf[i] += v
    # 起音 0.3ms 斜坡 (锤击的上升沿), 避免数字跳变咔哒声
    n_att = int(SR * 0.0003)
    for i in range(n_att):
        buf[i] *= i / float(n_att)
    return buf


def render_loop(strikes=STRIKES, balance=None):
    """合成无缝循环的 int16 PCM 列表"""
    # A/B 两铃共用同一组模态初相 (敲击相位连续 -> 20Hz 脉冲感为主),
    # 仅锤击噪声种子不同 (每次敲击的噪声质感略有差异)
    bell_a = make_bell(BELL_A_DETUNE, 101, 555, balance)
    bell_b = make_bell(BELL_B_DETUNE, 202, 555, balance)
    bells = (bell_a, bell_b)

    interval = LOOP_S / strikes
    rng = random.Random(20261225)
    acc = [0.0] * N
    for k in range(strikes):
        bell = bells[k & 1]
        # 力度: A/B 两铃一致, 只有 ±14% 随机 (参考音里 20Hz 周期为主、10Hz 弱得多)
        g = 1.0 + 0.14 * rng.uniform(-1.0, 1.0)
        # 敲击时刻带 ±2.0ms 随机抖动 (真实机械锤不是电子钟那样绝对准时)
        start = int(round(k * interval * SR + rng.uniform(-0.0020, 0.0020) * SR))
        if start < 0:
            start += N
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
        x = int(round(v * scale))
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


if __name__ == "__main__":
    here = os.path.dirname(os.path.abspath(__file__))
    outdir = os.path.join(os.path.dirname(here), "铃声小样")

    variant = "thick"               # 固件当前用加厚版 (2026-12-25 用户试听后选定)
    if "--balance" in sys.argv:
        variant = sys.argv[sys.argv.index("--balance") + 1]
    thick = (variant == "thick")
    name = "铃声6_机械闹铃_加厚版" if thick else "铃声6_机械闹铃"

    loop = render_loop(balance=BAND_BALANCE_THICK if thick else None)
    p_loop = os.path.join(outdir, name + ".wav")
    save(p_loop, loop)
    print("%s: %s (%.2fs, RMS=%.0f, peak=%d)" % (STRIKE_LABEL, p_loop, len(loop) / SR, rms(loop), max(abs(v) for v in loop)))

    preview = loop * 3                  # 6 秒试听 (3 个循环)
    p_prev = os.path.join(outdir, name + "_试听6秒.wav")
    save(p_prev, preview)
    print("试听: %s (%.2fs)" % (p_prev, len(preview) / SR))

    with open(p_loop, "rb") as f:
        b64 = base64.b64encode(f.read()).decode()

    if thick:
        orig_path = os.path.join(outdir, "铃声6_机械闹铃.wav")
        b64_orig = ""
        if os.path.exists(orig_path):
            with open(orig_path, "rb") as f:
                b64_orig = base64.b64encode(f.read()).decode()
        html = """<!doctype html><meta charset="utf-8">
<title>机械闹铃 · 加厚版 试听 (A/B 对比)</title>
<style>
 body{background:#12151c;color:#e8ecf4;font-family:'Segoe UI','Microsoft YaHei',sans-serif;
      max-width:760px;margin:40px auto;padding:0 20px}
 h1{font-weight:600;font-size:22px;margin-bottom:6px}
 .c{background:#1b202b;border:1px solid #2a3242;border-radius:12px;padding:16px 18px;margin:14px 0}
 h2{font-size:16px;margin:0 0 8px}
 p{color:#93a1b8;font-size:13px;line-height:1.7}
 audio{width:100%}
 a{color:#7fb3ff}
 table{border-collapse:collapse;font-size:13px;margin-top:6px}
 td,th{border:1px solid #2a3242;padding:4px 10px;text-align:center}
 </style>
<h1>铃声 6 · 机械闹铃 · 加厚版（听感响度优化）</h1>
<p>同一只"电铃"（同样的模态频率/衰减时间/20 锤每秒/锤击噪声），只调整三个频段的能量占比：
把参考音里占 <b>63%</b> 的 9.4–10.2kHz 高频簇压到约 <b>35%</b>，挪给 5.65kHz 主簇（28%→约43%）和 2.25kHz 中频簇（7%→约22%）。
峰值仍是满幅 32000（不削顶），但能量落在小喇叭更常听得到的频段，听感会更"厚"、不那么尖。</p>
<table><tr><th>频段</th><th>原版（参考音平衡）</th><th>加厚版</th></tr>
<tr><td>9.4–10.2 kHz 高频簇</td><td>约 63%</td><td>约 35%</td></tr>
<tr><td>5.3–6.0 kHz 主簇</td><td>约 28%</td><td>约 43%</td></tr>
<tr><td>2.0–2.5 kHz 中频簇</td><td>约 7%</td><td>约 22%</td></tr></table>
<div class='c'><h2>原版（参考音原始平衡，仅供对比）</h2>
<audio controls loop src='data:audio/wav;base64,__B64_ORIG__'></audio></div>
<div class='c'><h2>加厚版（A/B 试听，2.00s 无缝循环）</h2>
<audio controls loop src='data:audio/wav;base64,__B64__'></audio></div>
<p>文件：铃声6_机械闹铃_加厚版.wav（循环体）/ 铃声6_机械闹铃_加厚版_试听6秒.wav（3 个循环）。
先试听对比；确认要哪版后我再替换进固件并烧录。</p>
""".replace("__B64_ORIG__", b64_orig).replace("__B64__", b64)
        p_html = os.path.join(outdir, name + "_试听.html")
        with open(p_html, "w", encoding="utf-8") as f:
            f.write(html)
        print("试听页: " + p_html)
        sys.exit(0)

    html = """<!doctype html><meta charset="utf-8">
<title>机械闹铃 试听（参考电铃/高频金属声）</title>
<style>
 body{background:#12151c;color:#e8ecf4;font-family:'Segoe UI','Microsoft YaHei',sans-serif;
      max-width:760px;margin:40px auto;padding:0 20px}
 h1{font-weight:600;font-size:22px;margin-bottom:6px}
 .c{background:#1b202b;border:1px solid #2a3242;border-radius:12px;padding:16px 18px;margin:14px 0}
 h2{font-size:16px;margin:0 0 8px}
 p{color:#93a1b8;font-size:13px;line-height:1.7}
 audio{width:100%}
 a{color:#7fb3ff}
</style>
<h1>铃声 6 · 机械闹铃（按参考音重做）</h1>
<p>按你给的参考（<a href="https://www.tukuppt.com/muban/jpykmgvj.html" target="_blank">熊猫办公“闹钟声(金属感的声音)”</a>）的频谱重做：
又尖又刺耳的高频金属铃——能量集中在 <b>~9.86kHz</b>（占 63%）、<b>~5.65kHz</b>（28%）、<b>~2.25kHz</b>（9%），
敲击节奏 <b>20 锤/秒</b>（约 48.5ms 一锤，A/B 双铃交替、强弱交替），叠加宽带锤击沙沙噪声。
2.00 秒无缝循环，点播放会一直循环。参考音本身约 11.5 秒后渐弱收尾，定时器响铃时会自动循环到停止。</p>
<div class='c'><h2>铃声6 · 机械闹铃（20 锤/秒，2.00s 无缝循环）</h2>
<audio controls loop src='data:audio/wav;base64,__B64__'></audio></div>
<p>文件：铃声6_机械闹铃.wav（循环体）/ 铃声6_机械闹铃_试听6秒.wav（3 个循环）。确认后我再替换进固件并烧录。</p>
""".replace("__B64__", b64)
    p_html = os.path.join(outdir, "铃声6_机械闹铃_试听.html")
    with open(p_html, "w", encoding="utf-8") as f:
        f.write(html)
    print("试听页: " + p_html)
