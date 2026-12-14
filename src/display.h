/**
 * ============================================================
 *  display.h — 屏幕抽象层 (TFT_eSPI + 背光 PWM)
 * ============================================================
 */
#pragma once

#include <stdint.h>
#include "config.h"

class TFT_eSPI;

class Display {
public:
    bool begin();

    // 直接拿到 TFT 实例, 给 UI 层画图用
    TFT_eSPI& tft();

    // ---- 背光 (0-255) ----
    void backlight(uint8_t duty);
    void backlightFadeTo(uint8_t target, uint16_t ms = 300);
    uint8_t backlightDuty() const { return _duty; }

    // 背光灭掉的快捷方式 (息屏)
    void backlightOff() { backlight(0); }
    // 恢复正常亮度
    void backlightOn()  { backlight(BL_BRIGHT_DEFAULT); }

    // 真正"黑屏": 亮度为 0 且没有正在渐亮
    // (否则刚唤醒那一帧 _duty 还是 0, 会被 UI 误判成息屏而跳过渲染)
    bool isOff() const { return _duty == 0 && !_fading; }

    // 是否处于"正常可用"亮度 (含正在渐亮到正常亮度的过程中)
    // 用于判断一次触摸该"唤醒屏幕"还是"操作界面"。
    bool isAwake() const {
        return !isOff() &&
               (_duty >= BL_BRIGHT_DEFAULT ||
                (_fading && _fadeTarget >= BL_BRIGHT_DEFAULT));
    }

    // 渐亮动画需要主循环驱动
    void update();

private:
    uint8_t  _duty       = 0;
    uint8_t  _fadeTarget = 0;
    uint8_t  _fadeFrom   = 0;
    uint32_t _fadeStart  = 0;
    uint16_t _fadeMs     = 0;
    bool     _fading     = false;
};

extern Display display;
