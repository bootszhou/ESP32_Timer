/**
 * ============================================================
 *  display.cpp — 屏幕 + 背光实现
 * ============================================================
 */
#include "display.h"
#include <TFT_eSPI.h>
#include <Arduino.h>

static TFT_eSPI s_tft;

Display display;

bool Display::begin() {
    // ---- 背光 PWM 先建立, 初始为 0 避免上电白屏刺眼 ----
    ledcSetup(BL_LEDC_CH, BL_LEDC_FREQ, BL_LEDC_BITS);
    ledcAttachPin(PIN_LCD_BL, BL_LEDC_CH);
    ledcWrite(BL_LEDC_CH, 0);
    _duty = 0;

    // ---- 屏初始化 ----
    s_tft.init();
    // 竖屏 240x320; UI_ROTATE_180=1 时旋转 2 (整体倒过来), 触摸见 touch.cpp _map()
    s_tft.setRotation(UI_ROTATE_180 ? 2 : 0);
    s_tft.fillScreen(TFT_BLACK);
    s_tft.setTextColor(TFT_WHITE, TFT_BLACK);

    Serial.printf("[LCD] ILI9341 初始化完成 %dx%d\n", s_tft.width(), s_tft.height());
    return true;
}

TFT_eSPI& Display::tft() { return s_tft; }

void Display::backlight(uint8_t duty) {
    _fading = false;                 // 直接设定会打断渐变
    _duty   = duty;
    ledcWrite(BL_LEDC_CH, duty);
}

void Display::backlightFadeTo(uint8_t target, uint16_t ms) {
    if (target == _duty && !_fading) return;
    // 已经在朝同一个目标渐变了 → 不要重启动画。
    // (主循环里"拿起即亮"/触摸唤醒每秒会调很多次, 不挡住的话
    //  _fadeStart 被不断刷新, 亮度永远到不了目标值。)
    if (_fading && target == _fadeTarget) return;
    _fadeFrom   = _duty;
    _fadeTarget = target;
    _fadeStart  = millis();
    _fadeMs     = (ms == 0) ? 1 : ms;
    _fading     = true;
}

void Display::update() {
    if (!_fading) return;

    uint32_t elapsed = millis() - _fadeStart;
    if (elapsed >= _fadeMs) {
        _duty   = _fadeTarget;
        _fading = false;
        ledcWrite(BL_LEDC_CH, _duty);
        return;
    }

    // 线性插值
    int32_t delta = (int32_t)_fadeTarget - (int32_t)_fadeFrom;
    int32_t val   = (int32_t)_fadeFrom + delta * (int32_t)elapsed / (int32_t)_fadeMs;
    if (val < 0)   val = 0;
    if (val > 255) val = 255;
    _duty = (uint8_t)val;
    ledcWrite(BL_LEDC_CH, _duty);
}
