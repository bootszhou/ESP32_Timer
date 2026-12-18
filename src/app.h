/**
 * ============================================================
 *  app.h — 应用状态机 (三个功能的调度中心)
 * ============================================================
 *  职责:
 *    - 当前处于哪个功能 (MODE_CLOCK / FLIP / CUSTOM)
 *    - 功能② 的翻转联动: 朝向变化 → 重新开始计时
 *    - 功能③ 的设置值 + 运行控制
 *    - 超时自动退出回功能①
 *    - 静置息屏判定
 * ============================================================
 */
#pragma once

#include <stdint.h>
#include <Arduino.h>      // millis()
#include "display.h"      // _isDimmed() 用
#include "config.h"

// 功能② 的运行子状态
enum FlipMode : uint8_t {
    FM_WAITING = 0,   // 还没确定朝向, 等翻面
    FM_RUNNING,       // 计时中
    FM_PAUSED,        // 点内圈暂停, 再点内圈接着跑
    FM_RINGING,       // 响铃中
    FM_EXIT_WAIT      // 响完了, 等超时退出
};

class App {
public:
    void begin();

    // 主循环
    void update();

    AppMode mode() const { return _mode; }
    void    setMode(AppMode m);

    // ---------- 功能② ----------
    FlipMode flipMode()      const { return _flipMode; }
    uint32_t flipDurationMs() const;
    uint32_t flipRemainMs()  const { return _flipRemain; }
    FaceDir  flipFace()      const { return _flipFace; }
    // 是否因为屏幕朝上/朝下平放而自动暂停 (区别于手动点内圈暂停)
    bool     flipFlatPaused() const { return _flipPausedByFlat; }

    // ---------- 功能③ ----------
    uint32_t customSetSeconds() const { return _customSetSec; }
    void     customAddSeconds(int16_t delta);
    void     customSetSeconds(uint32_t s);
    void     customStart();
    void     customPause();
    void     customStop();
    void     customRestart();      // 响铃后 10s 内有人操作 → 按原时长重开

    bool     customRunning()    const { return _customRunning; }
    bool     customRinging()    const { return _customRinging; }
    bool     customDoneWait()   const { return _customDoneWait; }
    bool     customFlatPaused() const { return _customFlatPaused; }
    uint32_t customRemainMs()   const;
    uint32_t customDurationMs() const { return _customDurMs; }

    // ---------- 静置/息屏 ----------
    uint32_t idleMs() const { return millis() - _lastActivity; }
    void     poke();

    // 由 UI 层转发触摸 (导航之外的区域)
    void handleTap(int16_t x, int16_t y);

    // 长按 (按住 >= LONGPRESS_MS)
    void handleLongPress(int16_t x, int16_t y);

    // ---- 调试: 功能② 时长倍率 ----
    // 5/10/30/60 分钟是产品要求, 但坐在桌边等 5 分钟才能看到"响铃+超时退出"
    // 这一段没法反复验。给它乘一个系数(比如 0.01 → 5 分钟变 3 秒),
    // 状态机本身一行不改, 只是把 millis 时间轴压缩一下。
    // 倍率 1.0 是正常工作状态, 断电不保存。
    void setTestSpeed(float m);
    float testSpeed() const { return _testSpeed; }

    // 打印一行完整状态, 给串口自动化测试断言用
    void dumpState();

private:
    AppMode  _mode          = MODE_CLOCK;
    uint32_t _lastActivity  = 0;

    // 功能②
    FaceDir  _flipFace      = FACE_UNKNOWN;
    FlipMode _flipMode      = FM_WAITING;
    // 用户手动取消(点屏)后置 true: 在"朝向再变一次"之前不再自动开跑,
    // 否则 FM_WAITING 一看到已知朝向就立刻重开, 用户根本停不下来。
    bool     _flipHold      = false;
    bool     _flipPausedByFlat = false;   // 平放暂停(恢复立放自动继续)
    uint32_t _flipStartAt   = 0;
    uint32_t _flipRingAt    = 0;
    uint32_t _flipExitAt    = 0;
    uint32_t _flipRemain    = 0;
    uint32_t _flipDurMs     = 0;

    // 功能③
    uint32_t _customSetSec  = 300;
    bool     _customRunning = false;
    uint32_t _customStartAt = 0;
    uint32_t _customDurMs   = 0;
    bool     _customRinging = false;
    uint32_t _customRingAt  = 0;
    bool     _customDoneWait= false;
    uint32_t _customExitAt  = 0;
    bool     _customFlatPaused  = false;  // 平放暂停(恢复立放自动继续)
    uint32_t _customPauseRemainMs = 0;    // 平放暂停时冻结的剩余毫秒

    float _testSpeed = 1.0f;   // 调试倍率, 1.0 = 正常
    uint32_t _faceDurMs(FaceDir f) const;

    void _updateFlip();
    void _updateCustom();
    void _updateIdleDim();
    void _holdFlipAtCurrentFace();

    // ---- 长按识别 ----
    // 触摸驱动只给"刚按下/刚抬起", 没有时长信息。要开 WiFi 设置页
    // 又不能平白多加一个物理按键, 就在状态机这一层做长按判定:
    // 记住按下的位置和时刻, 抬起时根据按住时长决定是"点击"还是"长按"。
    bool     _pressActive = false;
    uint32_t _pressAt     = 0;
    int16_t  _pressX      = 0;
    int16_t  _pressY      = 0;
    bool     _longFired   = false;   // 本次按住已触发长按, 抬起时不再当点击

    // 当前亮度低于"正常"水平(息屏/夜间暗屏) —— 用于判断这次触摸是不是
    // 只该用来唤醒, 而不该顺手触发一个按钮。
    // 注意用 display.isAwake() 而不是和 BL_BRIGHT_DEFAULT 硬比:
    // 渐亮过程中 _duty 还没到位, 用硬比会把"正在亮起来"误判成暗屏。
    bool _isDimmed() const { return !display.isAwake(); }

    static bool _inRect(int16_t px, int16_t py,
                        int16_t x, int16_t y, int16_t w, int16_t h);
};

extern App app;
