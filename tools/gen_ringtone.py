# -*- coding: utf-8 -*-
"""
把 铃声小样/*.wav 转成固件内嵌头文件 src/ringtone_data.h

  - 输入: 单声道 16bit 44.1kHz PCM WAV (默认 铃声小样/铃声6_机械闹铃_加厚版.wav)
    加厚版 = 听感响度优化版 (三簇能量 63/28/7 -> 35/43/22, 峰值不变), 见 gen_mechanical_alarm.py
  - 输出: src/ringtone_data.h (kRingtoneRate / kRingtoneLen / kRingtone[])
  - 峰值归一化到 32000: 闹铃走 alarmAmpOfPercent() (0-100 直接映射满幅),
    配合 AUDIO_ALARM_VOLUME=100 时实际输出峰值 = 32000 (约 -0.2dBFS), 留 ~2% 余量不削顶。

用法: python tools/gen_ringtone.py [wav路径]
"""
import os
import struct
import sys
import wave

SR = 44100
TARGET_PEAK = 32000
HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
DEFAULT_WAV = os.path.join(ROOT, "铃声小样", "铃声6_机械闹铃_加厚版.wav")
OUT_H = os.path.join(ROOT, "src", "ringtone_data.h")


def main():
    wav_path = sys.argv[1] if len(sys.argv) > 1 else DEFAULT_WAV
    w = wave.open(wav_path, "rb")
    ch, width, rate, n = w.getnchannels(), w.getsampwidth(), w.getframerate(), w.getnframes()
    raw = w.readframes(n)
    w.close()
    if ch != 1 or width != 2 or rate != SR:
        sys.exit("!! 需要 单声道/16bit/44100Hz, 实际: ch=%d width=%d rate=%d" % (ch, width, rate))
    samples = list(struct.unpack("<%dh" % n, raw))
    peak = max(max(samples), -min(samples))
    if peak == 0:
        sys.exit("!! 全零音频")
    # 目标峰值 32000
    out = [int(round(s * TARGET_PEAK / peak)) for s in samples]
    out = [max(-32768, min(32767, v)) for v in out]
    name = os.path.splitext(os.path.basename(wav_path))[0]

    lines = []
    lines.append("// %s.wav -> 单声道 16bit 44.1kHz PCM (峰值归一化到 %d)" % (name, TARGET_PEAK))
    lines.append("// 由 tools/gen_ringtone.py 生成, 共 %d 个采样, %.2f 秒" % (len(out), len(out) / SR))
    lines.append("#pragma once")
    lines.append("#include <stdint.h>")
    lines.append("")
    lines.append("static const uint32_t kRingtoneRate = %d;" % SR)
    lines.append("static const uint32_t kRingtoneLen  = %d;" % len(out))
    lines.append("")
    lines.append("__attribute__((aligned(4))) static const int16_t kRingtone[%d] = {" % len(out))
    for i in range(0, len(out), 12):
        lines.append("    " + ",".join(str(v) for v in out[i:i + 12]) + ",")
    lines.append("};")
    lines.append("")
    with open(OUT_H, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(lines))
    print("src/ringtone_data.h <- %s: %d 采样 (%.3fs), peak %d -> %d" %
          (os.path.basename(wav_path), len(out), len(out) / SR, peak, max(max(out), -min(out))))


if __name__ == "__main__":
    main()
