#!/usr/bin/env python3
"""
fn_test.py — 功能②③ 的自动化回归测试（一个串口会话里跑完）。

为什么需要这个：功能② 的时长是 5/10/60/30 分钟，手点一次要等一小时；
功能③ 有"响铃5秒 + 等10秒"的固定节拍。靠人工逐条发命令、逐条读数，
既慢又容易在串口开关之间把板子复位掉（CH343 的 DTR/RTS 接了自动下载
电路）。这里一次开串口、按脚本顺序发命令、边发边收日志，最后断言。

用法:
    python tools/fn_test.py            # 全跑
    python tools/fn_test.py -k flip    # 只跑功能②
    python tools/fn_test.py -k custom  # 只跑功能③
"""
import argparse
import re
import sys
import time

import serial

PORT = "COM9"
BAUD = 115200


class Board:
    def __init__(self, port, settle=0.4):
        # ⚠️ 打开串口会把 DTR/RTS 拉低, 经自动下载电路等于复位板子。
        #    先建对象、把两个脚设为 False, 再 open()。
        self.sp = serial.Serial()
        self.sp.port = port
        self.sp.baudrate = BAUD
        self.sp.timeout = 0.2
        self.sp.dtr = False
        self.sp.rts = False
        self.sp.open()
        time.sleep(settle)
        self.sp.reset_input_buffer()

    def close(self):
        self.sp.close()

    def cmd(self, line, wait):
        """发一条命令, 收 wait 秒的输出, 返回纯文本。"""
        self.sp.write(line.encode())
        self.sp.write(b"\n")
        self.sp.flush()
        return self.collect(wait)

    def collect(self, secs):
        t0 = time.time()
        out = []
        while time.time() - t0 < secs:
            chunk = self.sp.read(4096)
            if chunk:
                out.append(chunk.decode("utf-8", "replace"))
        return "".join(out)

    def state(self):
        """读一条 [ST] 行, 解析成 dict。"""
        txt = self.cmd("#?", 1.2)
        m = re.search(r"\[ST\] (.*)", txt)
        if not m:
            return {}
        d = {}
        for k, v in re.findall(r"(\w+)=([^\s]+)", m.group(1)):
            d[k] = v
        return d


PASS, FAIL = [], []


def fixms(v):
    """'3200ms' -> 3200; 取不到就 0。"""
    m = re.match(r"(\d+)ms", v or "")
    return int(m.group(1)) if m else 0


def check(name, cond, detail=""):
    if cond:
        PASS.append(name)
        print(f"  [OK]   {name}")
    else:
        FAIL.append(name)
        print(f"  [FAIL] {name}   {detail}")


# ---------------- 功能③ ----------------
def test_custom(b):
    print("\n=== 功能③ 自定义定时 ===")

    b.cmd("#s", 0.6)
    txt = b.cmd("#t12", 1.5)
    check("启动时有日志", "[CUSTOM] 开始 12 秒" in txt, txt[-200:])

    st = b.state()
    check("进入运行态", st.get("crun") == "1", str(st))
    check("剩余时长在 12 秒以内", 0 < int(fixms(st.get("cremain"))) <= 12000, str(st))

    # 等 12 秒到点 → 响铃 5s → 等 10s，共 27s 左右。分两段收，便于看到中间态。
    txt = b.collect(13)
    check("到时响铃", "[CUSTOM] 到时" in txt, txt[-300:])

    txt = b.collect(6)
    check("响铃结束进入等待", "[CUSTOM] 响铃结束" in txt, txt[-300:])

    txt = b.collect(12)
    check("超时自动退出", "[CUSTOM] 超时无操作" in txt, txt[-300:])
    check("退出回功能①", "切换到功能 0" in txt, txt[-300:])

    st = b.state()
    check("状态已复位", st.get("mode") == "CLOCK", str(st))


# ---------------- 功能② ----------------
def test_flip(b):
    print("\n=== 功能② 翻转定时（时长压缩 100 倍）===")

    b.cmd("#v100", 0.8)
    # 用状态查询判断而不是看回显 —— 刚烧完的板子启动日志很吵, 回显窗口容易漏
    st = b.state()
    check("倍率设置生效", st.get("speed") == "0.0100", str(st))

    txt = b.cmd("#f1", 1.2)
    check("朝上自动开跑 5 分钟", "[FLIP] 开始 5 分钟" in txt, txt[-300:])

    st = b.state()
    check("进入 FM_RUNNING", st.get("flip") == "RUNNING", str(st))
    check("时长被压缩到 3 秒量级", 2500 <= fixms(st.get("fdur")) <= 3500, str(st))

    # 3 秒后响铃
    txt = b.collect(4)
    check("压缩后 3 秒到点响铃", "[FLIP] 到时" in txt, txt[-300:])

    # 响铃 5s → EXIT_WAIT
    txt = b.collect(6)
    check("响铃结束进入等待", "[FLIP] 响铃结束" in txt, txt[-300:])

    # 等待期翻面 → 逆时针 90° 那面(LEFT)=10 分钟（压缩后 6s）
    txt = b.cmd("#f3", 1.2)
    check("等待期翻面重开", "重开 10 分钟" in txt, txt[-300:])

    txt = b.collect(20)
    check("重开后 6 秒到点", "[FLIP] 到时" in txt, txt[-300:])

    # 响铃中翻面 → 倒放那面(DOWN)=60 分钟，立即开新一轮（压缩后 36s）
    # 注意: 若此时上一轮已响完并退出到功能①，翻面等价于"重新进入功能②后开跑"，
    #       两种情况映射到的分钟数相同，都算通过。
    txt = b.cmd("#f2", 1.2)
    check("翻到倒放面即 60 分钟",
          ("响铃中翻面, 重开 60 分钟" in txt) or ("[FLIP] 开始 60 分钟" in txt),
          txt[-300:])

    # 收尾：关模拟、恢复正常倍率，回功能①
    b.cmd("#f0", 0.6)
    b.cmd("#v1", 0.6)
    b.cmd("1", 0.8)
    st = b.state()
    check("收尾回功能①", st.get("mode") == "CLOCK", str(st))
    check("倍率已恢复 1.0", st.get("speed") == "1.0000", str(st))

    # 关掉模拟后重进功能②，不能带着上一轮的朝向/时长自己跑起来
    # （曾经踩过：#f2 之后 #f0，#stableFace 还残留 FACE_DOWN，
    #   一进功能② 就直接开始数 60 分钟，而 IMU 根本没接。）
    b.cmd("1", 0.6)
    txt = b.cmd("2", 1.5)
    st = b.state()
    check("无 IMU 时进功能② 停在等待态", st.get("flip") == "WAITING", str(st))
    check("关闭模拟后朝向已清空", st.get("face") == "0", str(st))
    check("上一轮时长未残留", fixms(st.get("fdur")) == 0, str(st))
    check("没有自己开跑", "[FLIP] 开始" not in txt, txt[-200:])


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("-k", "--kind", choices=["all", "flip", "custom"], default="all")
    ap.add_argument("-p", "--port", default=PORT)
    args = ap.parse_args()

    try:
        sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    except Exception:
        pass

    b = Board(args.port)
    try:
        if args.kind in ("all", "custom"):
            test_custom(b)
        if args.kind in ("all", "flip"):
            test_flip(b)
    finally:
        b.close()

    print("\n" + "=" * 46)
    print(f"通过 {len(PASS)} 项, 失败 {len(FAIL)} 项")
    if FAIL:
        for f in FAIL:
            print("  x " + f)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
