/**
 * ============================================================
 *  ui.h — 界面绘制层
 * ============================================================
 *  设计原则 (省电 + 不闪):
 *    - 不用 LVGL: 三个界面都是静态布局, 直绘更快更省 RAM
 *    - 脏区标记: 只有"变化的那个数字"才重绘, 时钟页每分钟只刷 1 次
 *    - 背光关闭时完全不渲染, 亮起时强制全量重画
 *    - 文字用不透明白底绘制(setTextColor(fg,bg)), 避免先清屏再画造成闪烁
 *
 *  UI 重设计 (UI-1.png / UI-2.png):
 *    功能① 时钟页 = 三列天气卡 + 青色七段大时间 + 双渐变数据条
 *    功能②③ 计时页 = 36 段彩虹圆环 + 环内七段大数字
 *    各脏区按"互不重叠的横带"划分, 局部清理不会擦到相邻内容。
 * ============================================================
 */
#pragma once

#include <stdint.h>
#include "config.h"
#include "buzzer.h"

class TFT_eSprite;

// 触摸命中区域
struct Rect {
    int16_t x, y, w, h;
    bool hit(int16_t px, int16_t py) const {
        return px >= x && px < x + w && py >= y && py < y + h;
    }
};

class Ui {
public:
    void begin();

    // 主循环调用。force=true 时全量重绘
    void render(bool force = false);

    // 触摸事件分发给当前界面, 返回 true 表示消费了事件
    bool onTap(int16_t x, int16_t y);

    // 标记需要重绘
    void invalidate() { _dirty = true; }

    // 计时状态发生跳变(开始/暂停/重开/回等待)时调用。
    // 只 invalidate() 是不够的: 倒计时区域靠 "秒数变了才重画" 做脏区优化,
    // 若跳变后第一帧的秒数恰好和上一帧相同, 界面就会停在旧状态。
    void countdownChanged() { _lastRemainS = -1; _lastFlipSub = -1; _dirty = true; }

    // 从息屏唤醒: 必须强制全量重画, 否则屏幕内容还是黑的
    void wakeFull() {
        _dirty    = true;
        _needFull = true;
    }

    // 冻结/恢复渲染。
    // 调试台的 b/g/c/e 是直接往屏上画测试图样的, 但主循环每秒都会
    // render() 一次(秒数变了), 不冻结的话图样活不过 1 秒, 根本没法看。
    void freeze(bool on) { _frozen = on; }
    bool frozen() const  { return _frozen; }

    // 当前界面上的按钮 (供调试)
    AppMode mode() const { return _mode; }
    void setMode(AppMode m);

private:
    AppMode  _mode        = MODE_CLOCK;
    bool     _dirty       = true;
    bool     _needFull    = true;
    bool     _frozen      = false;

    // 脏区追踪: 记住上次画的值, 只有变了才重画
    int16_t  _lastMinute  = -1;
    int16_t  _lastSecond  = -1;
    int16_t  _lastTemp    = -999;
    int16_t  _lastWifi    = -1;
    int16_t  _lastBatt    = -1;   // 电量百分比 (状态栏脏区)
    int16_t  _lastVolt    = -1;   // 电池电压 ×100 (状态栏电压小字脏区, -1 = 无读数)
    int16_t  _lastFace    = -1;
    int16_t  _lastRemainS = -1;
    int16_t  _lastSetSec  = -1;
    int16_t  _lastFlipSub = -1;   // 功能② 的子状态(等待/计时/响铃/等待退出)
    int8_t   _lastCustomRun = -1; // 功能③ 是否在"计时/结果"页 (0=设置页, 1=计时页)
    int16_t  _lastDay     = -1;   // 日期行(跨天重画)
    int32_t  _lastWeatherVer = -1;// weather.data().fetchedAt, 天气卡/数据条的脏区依据

    // ---- 子绘制 ----
    void _drawStatusBar();
    void _drawModeTabs();
    void _clearMain();
    void _pollTimeDrivenContent();

    void _renderClock(bool full);
    void _renderFlip(bool full);
    void _renderCustom(bool full);
    void _renderCustomSetup(bool full);
    void _drawDialLabels();
    void _drawDialStartButton();

    // ---- 计时界面共用 ----
    void _drawBigTime(int16_t cx, int16_t centerY, uint32_t remainMs, bool ringing);
    void _drawProgressBar(int y, float p, uint16_t color);

    // ---- UI 重设计: 功能① 时钟页 ----
    void _drawWeatherCards();
    void _wxIcon(int16_t cx, int16_t cy, uint8_t code, uint16_t col);
    void _drawDataBar(int16_t y, uint8_t kind, float value, float ratio,
                      uint16_t c1, uint16_t c2);
    void _drawClockDate();

    // ---- UI 重设计: 功能②③ 分段圆环 ----
    void _drawSegmentRing(float p, bool singleColor, uint16_t col);
    void _drawRingGlyphs();
    void _drawTimerPage(uint32_t remainMs, uint32_t durMs, bool ringing,
                        const char* status, bool singleColor, uint16_t col,
                        bool full);

    // ---- 功能② 翻面: 环内时间/文字跟着面方向转 ----
    // 内容先画进精灵, 再按 face 旋转后贴回环内 (环本身是圆, 不用转)
    TFT_eSprite* _spr      = nullptr;
    bool         _sprOk    = false;
    uint8_t      _innerRot = 0;   // 0/1/2/3 = 内容顺时针 0°/90°/180°/270°
    void _drawFlipInnerWaiting(uint8_t rot);
    void _drawFlipInnerTimer(uint32_t remainMs, bool ringing, const char* status,
                             uint8_t rot);
    void _pushRotated(uint8_t rot);

    // ---- 功能③ 按钮布局 ----
    void _customLayout(int16_t& y) const;
};

extern Ui ui;

// ---- 中文点阵绘制 (给其它模块也可用) ----
void cnText(const char* s, int16_t x, int16_t y,
            uint16_t fg, uint16_t bg, uint8_t scale = 1);
void cnTextCenter(const char* s, int16_t cx, int16_t y,
                  uint16_t fg, uint16_t bg, uint8_t scale = 1);
int16_t cnTextWidth(const char* s, uint8_t scale = 1);
