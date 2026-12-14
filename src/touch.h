/**
 * ============================================================
 *  touch.h — FT6336G 电容触摸驱动 (I2C 0x38)
 * ============================================================
 *  FT6336G 寄存器:
 *    0x00 TD_STATUS  低 4 位 = 触摸点数
 *    0x01 P1_XH      高 4 位事件标志, 低 4 位 X[11:8]
 *    0x02 P1_XL      X[7:0]
 *    0x03 P1_YH      高 4 位 ID, 低 4 位 Y[11:8]
 *    0x04 P1_YL      Y[7:0]
 *    0xA3 CHIP_ID    应为 0x64 (FT6336G)
 * ============================================================
 */
#pragma once

#include <stdint.h>
#include "config.h"

struct TouchPoint {
    uint16_t x = 0;
    uint16_t y = 0;
    bool     pressed = false;
};

class Touch {
public:
    bool begin();

    // 主循环调用, 内部限速
    void update();

    const TouchPoint& point() const { return _pt; }

    // 事件: 本次 update 刚按下 / 刚抬起
    bool justPressed() const  { return _justPressed; }
    bool justReleased() const { return _justReleased; }

    // 上次触碰到现在多久 (ms), 用于静置判定
    uint32_t sinceLastTouch() const;

    // ---- 坐标映射 ----
    // FT6336G 报的是面板原始坐标, 和屏幕坐标不一定一一对应:
    // 不同批次可能 XY 互换 / 镜像 / 量程不同(比如按 320x480 上报)。
    // 这里做一次归一化映射, 参数存 NVS, 出厂用 config.h 的默认值。
    //
    // 若实测发现触摸位置"整体偏"或"轴反了", 不用改代码:
    //   串口里会打印原始值 [TP] raw=(x,y), 按提示改下面三个开关即可,
    //   或者调用 setCalib() 后自动存 NVS。
    void setCalib(uint16_t rawMaxX, uint16_t rawMaxY,
                  bool swapXY, bool mirrorX, bool mirrorY);
    void saveCalib();      // 持久化到 NVS
    void loadCalib();      // 从 NVS 恢复

    uint16_t rawMaxX() const { return _rawMaxX; }
    uint16_t rawMaxY() const { return _rawMaxY; }

    // ---- 四点校准 (触摸校准页用) ----
    // 用四个"已知屏幕坐标"的采样点做最小二乘直线拟合:
    //     screenX = ax * u + bx        u = 归一后的 raw X
    //     screenY = ay * v + by        v = 归一后的 raw Y
    //
    // ⚠️ 这里**不能**像最初那样把采样点的 raw 直接当成"屏幕边缘对应的 raw"
    //    (即 raw 47→屏幕 0, raw 214→屏幕 239)。校准十字是画在离屏幕边
    //    30px 处的, 不是画在角上(手指有面积, 贴边采样必然偏), 直接当边用
    //    等于把量程放大了约 1.43 倍 —— 实测表现为屏幕顶部点下去, 准星却
    //    出现在上方 65 像素处。必须带上"这个点本来应该在屏幕哪里"来拟合。
    //
    // 四点的好处: 单次点击有几像素抖动, 拟合会把它们平摊掉, 边缘不会被
    // 某一个点带偏(实测同一个角连点两次 raw X 能差 41 个单位)。
    void setCalibLinear(float ax, float bx, float ay, float by, bool swap);
    bool quadValid() const { return _quadValid; }

    // 丢掉四点校准, 退回 config.h 的默认映射 (调试台 'T' 命令用)
    void clearCalibQuad() { _quadValid = false; }

    // 最近一次按下时的原始坐标 (未经映射), 触摸校准页要记录下来
    uint16_t rawX() const { return _rawX; }
    uint16_t rawY() const { return _rawY; }

    // 本次触摸"刚按下那一瞬间"的原始坐标。
    // 校准必须用这个而不是 rawX/rawY: 抬手前手指一定会滑一点点,
    // 而 rawX/rawY 是每次轮询都在刷新的, 到 justReleased 时记录的
    // 已经是"手指离开的位置"了, 四个角各偏几毫米, 算出来的映射就歪。
    uint16_t pressRawX() const { return _pressRawX; }
    uint16_t pressRawY() const { return _pressRawY; }

    // 触摸是否真的存在。息屏逻辑要用它判断"还有没有唤醒手段":
    // 触摸没接时若照样把背光关掉, 就再也点不亮了。
    bool ready() const { return _ok; }

    // 直接读一个寄存器 —— 调试用(寄存器转储判断 I2C 通没通)
    bool readReg(uint8_t reg, uint8_t* out) { return _read(reg, out, 1); }

private:
    TouchPoint _pt;
    bool _ok           = false;  // begin() 成功置 true
    bool _justPressed  = false;
    bool _justReleased = false;
    bool _lastPressed  = false;
    uint8_t _failCnt   = 0;      // I2C 连续读失败计数 (见 update())
    uint32_t _lastTouchAt = 0;
    uint32_t _lastPoll    = 0;

    // 校准参数 (默认值来自 config.h)
    uint16_t _rawMaxX = TP_RAW_MAX_X;
    uint16_t _rawMaxY = TP_RAW_MAX_Y;
    bool     _swapXY  = TP_SWAP_XY;
    bool     _mirrorX = TP_MIRROR_X;
    bool     _mirrorY = TP_MIRROR_Y;

    // 原始坐标 → 屏幕坐标
    void _map(uint16_t rawX, uint16_t rawY, uint16_t& outX, uint16_t& outY) const;

    // 最近一次按下的原始坐标
    uint16_t _rawX = 0;
    uint16_t _rawY = 0;
    // 本次触摸按下瞬间的原始坐标(见 pressRawX 的注释)
    uint16_t _pressRawX = 0;
    uint16_t _pressRawY = 0;

    // 四点校准结果。_quadValid 为真时 _map() 走这套, 否则走
    // "量程归一化 + 镜像开关" 那套 (config.h 的 TP_* 默认值)。
    bool  _quadValid = false;
    bool  _quadSwap  = false;
    // screenX = _linAX*u + _linBX ; screenY = _linAY*v + _linBY
    float _linAX = 1.0f, _linBX = 0.0f;
    float _linAY = 1.0f, _linBY = 0.0f;

    bool _read(uint8_t reg, uint8_t* buf, uint8_t len);
    bool _write(uint8_t reg, uint8_t val);
};

extern Touch touch;
