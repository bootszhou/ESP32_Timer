# -*- coding: utf-8 -*-
"""
固件 / 试听 一致性校验

把 src/audio.cpp 里那段铃声合成代码 (kAlarm / kVoice / Osc / oscStart / oscNext)
原样抽出来, 用主机 g++ 编译成一个小程序, 逐采样跑一遍, 再和
铃声小样/铃声1_晨光琶音.wav 对比。

"编译通过" 只能说明语法没错; 这个脚本能说明板子上发出来的波形
和试听文件是同一个东西。

用法: python tools/_verify_firmware_ringtone.py
"""

import os
import re
import shutil
import struct
import subprocess
import sys
import wave

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
AUDIO_CPP = os.path.join(ROOT, "src", "audio.cpp")
WAV = os.path.join(ROOT, "铃声小样", "铃声1_晨光琶音.wav")
SR = 44100

# ---------------------------------------------------------------------------
# 1. 从 audio.cpp 抽出合成代码 (从 struct Note 到 RING_IDLE 之前)
# ---------------------------------------------------------------------------
src = open(AUDIO_CPP, encoding="utf-8").read()
m = re.search(r"(enum : uint8_t \{ VOICE_PLUCK.*?)\nenum : uint8_t \{ RING_IDLE",
              src, re.S)
if not m:
    sys.exit("!! 没在 audio.cpp 里找到铃声合成代码段 (VOICE_PLUCK ... RING_IDLE)")
dsp = m.group(1)

# ---------------------------------------------------------------------------
# 2. 生成校验程序: 复刻 nextRingSample 的循环方式
# ---------------------------------------------------------------------------
harness = r"""
#include <cstdint>
#include <cstdio>
#include <cmath>

#define AUDIO_TX_RATE 44100
#define AUDIO_ALARM_VOLUME 75

""" + dsp + r"""

int main() {
    int32_t amp = (int32_t)(32767.0f * 0.70f * (AUDIO_ALARM_VOLUME / 100.0f));
    float  ringAmp = (float)amp * kAlarmNorm;

    FILE* f = fopen("out.raw", "wb");
    if (!f) return 1;

    int32_t step = kAlarmSteps - 1;
    int32_t pos = 0, len = 0;
    Osc o; o.pos = 0; o.len = 0;
    int16_t last = 0;

    /* 2.04s 一个循环, 跑两遍确认循环接缝也没问题 */
    for (int k = 0; k < 89964 * 2; k++) {
        while (pos >= len) {
            step = (step + 1) % kAlarmSteps;
            oscStart(o, kAlarm[step]);
            pos = o.pos;
            len = o.len;
        }
        int32_t v = (int32_t)(oscNext(o) * ringAmp);
        if (v > 32767)  v = 32767;
        if (v < -32768) v = -32768;
        last = (int16_t)v;
        fwrite(&last, sizeof(last), 1, f);
        pos = o.pos;
        len = o.len;
    }
    fclose(f);
    return 0;
}
"""

work = os.path.join(ROOT, ".pio", "_verify")
os.makedirs(work, exist_ok=True)
cpp = os.path.join(work, "verify.cpp")
exe = os.path.join(work, "verify.exe")
open(cpp, "w", encoding="utf-8").write(harness)

gxx = shutil.which("g++") or r"C:\mingw64\bin\g++.exe"
if not os.path.exists(gxx):
    sys.exit("!! 找不到 g++ (装了 mingw 才能跑这个校验)")

print("[1/3] 编译校验程序 ...")
r = subprocess.run([gxx, "-O2", "-o", exe, cpp], capture_output=True,
                   text=True, encoding="utf-8", errors="replace")
if r.returncode != 0:
    print(r.stdout, r.stderr)
    sys.exit("!! 编译失败")

print("[2/3] 跑出波形 ...")
r = subprocess.run([exe], cwd=work, capture_output=True,
                   text=True, encoding="utf-8", errors="replace")
if r.returncode != 0:
    sys.exit("!! 运行失败: " + r.stderr)

raw = open(os.path.join(work, "out.raw"), "rb").read()
fw = list(struct.unpack("<%dh" % (len(raw) // 2), raw))

# ---------------------------------------------------------------------------
# 3. 和试听 WAV 比对
# ---------------------------------------------------------------------------
w = wave.open(WAV, "rb")
n = w.getnframes()
wav = list(struct.unpack("<%dh" % n, w.readframes(n)))

if len(fw) < n:
    sys.exit("!! 固件波形太短: %d < %d" % (len(fw), n))

fade = int(SR * 0.005)           # 试听文件头尾各有 5ms 防爆音淡入淡出

diffs = []
for i in range(n):
    if i < fade or i >= n - fade:     # 这两段只在试听文件里存在
        continue
    diffs.append(abs(fw[i] - wav[i]))

mx = max(diffs)
mean = sum(diffs) / len(diffs)
over = sum(1 for d in diffs if d > 40)     # 40 ≈ 满幅的 0.12%, 远低于可听阈值

print("[3/3] 逐采样比对 (跳过试听文件首尾各 %d 个淡入淡出采样)" % fade)
print("      对比样本   : %d 个" % len(diffs))
print("      最大偏差   : %d LSB (满幅 32768)" % mx)
print("      平均偏差   : %.2f LSB" % mean)
print("      偏差 >40   : %d 个" % over)

# 循环接缝: 第二遍开头应和第 0 帧附近一致
seam = abs(fw[n] - fw[0])
print("      循环接缝   : 第 2 遍首帧 vs 第 1 遍首帧 = %d" % seam)

ok = (mx <= 40) and (over == 0)
print("\n结论: " + ("通过 —— 板子播放的波形和试听 WAV 一致" if ok
                   else "!! 不一致, 需要检查合成代码与 gen_ringtones.py 的参数"))
sys.exit(0 if ok else 1)
