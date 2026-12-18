# -*- coding: utf-8 -*-
"""
生成 5 种闹铃小样 (WAV, 44100Hz / 单声道 / PCM16)

刻意和固件 src/audio.cpp 的闹铃发声方式保持一致:
  - 采样率 AUDIO_TX_RATE = 44100
  - 每个音符 = 基频 + 少量 2/3 次谐波 (整数谐波, MCU 用查表或 sinf 即可复现)
  - 每个音符自带 attack / decay, 不会在切换时"咔"一声
  - 峰值归一化到 0.70 * 32767 * 75% = 17203, 对应 AUDIO_ALARM_VOLUME = 75 的响度

每首曲子就是一张 (hz, ms, voice) 表 —— 选中的那张可以直接抄进 audio.cpp
替换 kAlarmHz / kAlarmMs。

用法: python tools/gen_ringtones.py
"""

import math
import os
import struct
import wave

SR = 44100
PEAK = int(32767 * 0.70 * 0.75)          # 与 ampOfPercent(75) 一致

# ---------------------------------------------------------------------------
# 音名 -> 频率 (十二平均律, A4 = 440)
# ---------------------------------------------------------------------------
N = {
    "C4": 262, "E4": 330, "G4": 392, "A4": 440, "B4": 494,
    "C5": 523, "D5": 587, "E5": 659, "F5": 698, "G5": 784, "A5": 880, "B5": 988,
    "C6": 1047, "D6": 1175, "E6": 1319, "F6": 1397, "G6": 1568, "A6": 1760, "B6": 1976,
    "C7": 2093, "D7": 2349, "E7": 2637, "G7": 3136,
}
REST = 0

# voice 决定谐波构成和包络:
#   "bell"  钟/铃: 亮, 衰减快       -> 谐波 [1, .30, .12], tau = 0.42*dur
#   "soft"  柔和: 闷一点, 起音慢     -> 谐波 [1, .16, .04], 平顶 + 长起音
#   "pluck" 弹拨: 清脆, 有颗粒       -> 谐波 [1, .40, .18], tau = 0.28*dur
#   "pulse" 脉冲: 硬朗, 方波味       -> 谐波 [1, .50, .28]
VOICE = {
    "bell":  ([1.00, 0.30, 0.12], 0.42),
    "soft":  ([1.00, 0.16, 0.04], 0.90),
    "pluck": ([1.00, 0.40, 0.18], 0.28),
    "pulse": ([1.00, 0.52, 0.30], 0.60),
}


def note_samples(hz, ms, voice, amp=1.0):
    """一个音符(含包络) -> list[float]"""
    if hz == 0:
        return [0.0] * int(SR * ms / 1000)

    parts, tau_ratio = VOICE[voice]
    n = int(SR * ms / 1000)
    tau = max(0.012, ms / 1000.0 * tau_ratio)

    att = int(SR * (0.006 if voice != "soft" else 0.020))
    rel = int(SR * min(0.030, ms / 1000.0 * 0.35))

    # 相位连续: 每个音符从 0 相位起, 但相邻音符之间不会同相叠加(同一时刻只有一音)
    out = []
    for i in range(n):
        t = i / SR
        env = math.exp(-t / tau)

        # 起音
        if i < att:
            env *= i / att
        # 收尾
        if i >= n - rel:
            env *= (n - i) / max(1, rel)
        # soft 音色: 前 40% 缓慢渐强, 像"晨光"
        if voice == "soft" and t < ms / 1000.0 * 0.40:
            env *= 0.45 + 0.55 * (t / (ms / 1000.0 * 0.40))

        ph = 2.0 * math.pi * hz * t
        v = parts[0] * math.sin(ph)
        if len(parts) > 1:
            v += parts[1] * math.sin(2.0 * ph)
        if len(parts) > 2:
            v += parts[2] * math.sin(3.0 * ph)
        out.append(v * env * amp)
    return out


def render(seq):
    """[(hz, ms, voice), ...] -> 归一化后的 int16 列表"""
    buf = []
    for hz, ms, voice in seq:
        buf.extend(note_samples(hz, ms, voice))

    peak = max((abs(v) for v in buf), default=0.0)
    if peak <= 1e-9:
        return [0] * len(buf)
    k = PEAK / peak

    # 文件头尾各 5ms 淡入淡出, 避免点开播放时有"噗"声
    fade = int(SR * 0.005)
    total = len(buf)
    pcm = []
    for i, v in enumerate(buf):
        g = 1.0
        if i < fade:
            g = i / fade
        elif i > total - fade:
            g = (total - i) / fade
        pcm.append(int(max(-32768, min(32767, v * k * g))))
    return pcm


def save(path, pcm):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with wave.open(path, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(SR)
        w.writeframes(struct.pack("<%dh" % len(pcm), *pcm))


# ---------------------------------------------------------------------------
# 5 个候选 (每张表都是天然无缝循环的: 结尾留了足够的静音间隔)
# ---------------------------------------------------------------------------

# ① 晨光琶音 —— 大调琶音上行, 明亮有精神, 两句话一循环
R1 = [
    (N["G5"], 120, "pluck"), (N["C6"], 120, "pluck"),
    (N["E6"], 120, "pluck"), (N["G6"], 340, "bell"),
    (REST, 220, "soft"),
    (N["A5"], 120, "pluck"), (N["D6"], 120, "pluck"),
    (N["F6"], 120, "pluck"), (N["A6"], 340, "bell"),
    (REST, 420, "soft"),
]

# ② 温柔叮咚 —— 门铃式二音, 钟声长衰减, 不吵人
R2 = [
    (N["E6"], 280, "bell"),
    (N["C6"], 760, "bell"),
    (REST, 700, "soft"),
]

# ③ 节奏脉冲 —— 高低交替 + 越敲越快, 最容易叫醒人
R3 = [
    (N["A5"], 130, "pulse"), (N["E6"], 130, "pulse"),
    (N["A5"], 120, "pulse"), (N["E6"], 120, "pulse"),
    (N["A5"], 105, "pulse"), (N["E6"], 105, "pulse"),
    (N["A5"],  95, "pulse"), (N["E6"],  95, "pulse"),
    (N["E6"], 380, "pulse"),
    (REST, 520, "soft"),
]

# ④ 轻快旋律 —— 五声音阶小动机, 欢快不刺耳
R4 = [
    (N["E6"], 170, "pluck"), (N["G6"], 170, "pluck"),
    (N["A6"], 170, "pluck"), (N["G6"], 170, "pluck"),
    (N["E6"], 170, "pluck"), (N["D6"], 170, "pluck"),
    (N["C6"], 340, "bell"),  (REST,  170, "soft"),
    (N["A5"], 170, "pluck"), (N["C6"], 170, "pluck"),
    (N["D6"], 170, "pluck"), (N["E6"], 170, "pluck"),
    (N["G6"], 340, "bell"),  (REST,  520, "soft"),
]

# ⑤ 水滴风铃 —— 下行长音, 柔和渐弱, 适合浅眠
R5 = [
    (N["C7"], 180, "bell"),
    (N["G6"], 220, "bell"),
    (N["E6"], 280, "bell"),
    (N["C6"], 420, "bell"),
    (REST, 800, "soft"),
]

CLIPS = [
    ("铃声1_晨光琶音", R1),
    ("铃声2_温柔叮咚", R2),
    ("铃声3_节奏脉冲", R3),
    ("铃声4_轻快旋律", R4),
    ("铃声5_水滴风铃", R5),
]

if __name__ == "__main__":
    here = os.path.dirname(os.path.abspath(__file__))
    outdir = os.path.join(os.path.dirname(here), "铃声小样")

    for i, (name, seq) in enumerate(CLIPS, 1):
        pcm = render(seq)
        path = os.path.join(outdir, name + ".wav")
        save(path, pcm)
        ms = sum(d for _, d, _ in seq)
        # 循环 3 遍的试听长度
        print("%d. %-14s %5.2fs/循环  %6d 帧  %s"
              % (i, name, ms / 1000.0, len(pcm), path))

    # 生成一个自包含的对比试听页(内嵌 base64, 双击即可播)
    import base64
    rows = []
    for i, (name, seq) in enumerate(CLIPS, 1):
        with open(os.path.join(outdir, name + ".wav"), "rb") as f:
            b64 = base64.b64encode(f.read()).decode()
        rows.append(
            f"<div class='c'><h2>{i}. {name}</h2>"
            f"<p>{sum(d for _, d, _ in seq) / 1000.0:.2f} 秒 / 循环, 随固件一起循环播放</p>"
            f"<audio controls loop src='data:audio/wav;base64,{b64}'></audio></div>")

    html = """<!doctype html><meta charset="utf-8">
<title>闹铃小样试听</title>
<style>
 body{background:#12151c;color:#e8ecf4;font-family:'Segoe UI','Microsoft YaHei',sans-serif;
      max-width:760px;margin:40px auto;padding:0 20px}
 h1{font-weight:600;font-size:22px;margin-bottom:6px}
 .c{background:#1b202b;border:1px solid #2a3242;border-radius:12px;padding:16px 18px;margin:14px 0}
 h2{font-size:16px;margin:0 0 4px}
 p{margin:0 0 10px;color:#93a1b8;font-size:13px}
 audio{width:100%}
</style>
<h1>闹铃小样 · 5 选 1</h1>
<p style="color:#93a1b8">44.1kHz 单声道 PCM16, 与板子 MAX98357A 上播放的波形一致。点播放后会自动循环, 可以边听边比。</p>
""" + "\n".join(rows)

    with open(os.path.join(outdir, "试听.html"), "w", encoding="utf-8") as f:
        f.write(html)
    print("\n试听页: " + os.path.join(outdir, "试听.html"))
