/**
 * ============================================================
 *  ui.cpp — 界面绘制实现
 * ============================================================
 *  UI 重设计 (照 UI-1.png / UI-2.png):
 *    功能① 默认页 = 三列天气卡 + 青色七段大时间 + AM/PM + 双渐变数据条
 *    功能②③ 计时页 = 36 段彩虹圆环 + 环内七段大数字 + 环周状态小图标
 *    功能③ 设置页 = 深色卡片风 (几何/命中坐标完全不动)
 *
 *  脏区策略: 每个"横带"只清自己那一块, 且互不重叠。
 *  文字一律用不透明背景绘制 (setTextColor(fg,bg) / cnText 的 bg 参数),
 *  避免"先清屏再画"造成的闪烁。
 * ============================================================
 */
#include "ui.h"
#include "ui_theme.h"
#include "ui_font_cn.h"
#include "display.h"
#include "clock.h"
#include "weather.h"
#include "buzzer.h"
#include "battery.h"
#include "imu.h"
#include "app.h"
#include "wifisetting.h"
#include "touchcal.h"
#include <TFT_eSPI.h>
#include <Arduino.h>
#include <math.h>

Ui ui;

// 绘制目标: 平时是屏幕; 画"翻面旋转"的环内内容时临时指向精灵 (见 _pushRotated)
static TFT_eSPI* s_tgt = nullptr;
static TFT_eSPI& tft() { return s_tgt ? *s_tgt : display.tft(); }

// 状态栏电量区域的脏区键: 百分比 / 电压(0.01V 精度); 无 INA219 或读不到电压时电压键为 -1
static inline int16_t _battVoltKey() {
    return (Battery::hasSensor() && Battery::volts() >= 1.0f)
               ? (int16_t)(Battery::volts() * 100.0f + 0.5f)
               : -1;
}

// ---- 翻面内容旋转 (功能②) ----
// 环内可用区是半径 84 的圆: 内容画进 168x168 精灵, 再按面方向绕圆心旋转贴回。
static const int16_t kSprHalf = 84;                 // = RING_R_IN / 2*2
static inline int16_t sprX(int16_t x) { return x - RING_CX + kSprHalf; }
static inline int16_t sprY(int16_t y) { return y - RING_CY + kSprHalf; }
// 非精灵路径 (立放) 用屏幕坐标, 精灵路径用局部坐标
static inline int16_t wy(bool spr, int16_t y) { return spr ? sprY(y) : y; }

// 面 → 内容顺时针旋转角度: 设备往哪边倒, 内容就反着转回来, 保证正读
static uint8_t rotOf(FaceDir f) {
    switch (f) {
        case FACE_LEFT:  return 1;    // 逆时针 90°  → 内容顺转 90°
        case FACE_UP:    return 2;    // 逆时针 180°
        case FACE_RIGHT: return 3;    // 逆时针 270°
        default:         return 0;    // FACE_DOWN(立放) / FACE_UNKNOWN
    }
}

// ============================================================
//  中文点阵绘制
// ============================================================
// FONT_CN_CHARS 是 UTF-8 字符串, 每个汉字 3 字节
static int _cnIndex(const char* utf8char) {
    const char* p = FONT_CN_CHARS;
    int idx = 0;
    while (*p) {
        if (p[0] == utf8char[0] && p[1] == utf8char[1] && p[2] == utf8char[2])
            return idx;
        p += 3;
        idx++;
    }
    return -1;
}

int16_t cnTextWidth(const char* s, uint8_t scale) {
    int16_t n = 0;
    const char* p = s;
    while (*p) {
        if ((uint8_t)*p >= 0xE0) { p += 3; n += FONT_CN_W; }   // 汉字 16px
        else                     { p += 1; n += 6; }           // ASCII 6px
    }
    return n * scale;
}

void cnText(const char* s, int16_t x, int16_t y,
            uint16_t fg, uint16_t bg, uint8_t scale) {
    int16_t cx = x;
    const char* p = s;
    while (*p) {
        if ((uint8_t)*p >= 0xE0) {
            int idx = _cnIndex(p);
            if (idx >= 0) {
                const uint8_t* bmp = &FONT_CN_BITMAP[idx * 32];
                for (int row = 0; row < FONT_CN_H; row++) {
                    uint8_t hi = bmp[row * 2];
                    uint8_t lo = bmp[row * 2 + 1];
                    for (int col = 0; col < FONT_CN_W; col++) {
                        bool on = (col < 8) ? (hi & (0x80 >> col))
                                            : (lo & (0x80 >> (col - 8)));
                        tft().drawPixel(cx + col * scale, y + row * scale,
                                        on ? fg : bg);
                        if (scale > 1) {
                            tft().fillRect(cx + col * scale, y + row * scale,
                                           scale, scale, on ? fg : bg);
                        }
                    }
                }
            } else {
                // 字库缺字: 画一个空心方框占位, 一眼能看出"这里缺字"
                for (int i = 0; i < FONT_CN_W; i++) {
                    tft().drawPixel(cx + i * scale, y, fg);
                    tft().drawPixel(cx + i * scale, y + (FONT_CN_H - 1) * scale, fg);
                    tft().drawPixel(cx, y + i * scale, fg);
                    tft().drawPixel(cx + (FONT_CN_W - 1) * scale, y + i * scale, fg);
                }
            }
            cx += FONT_CN_W * scale;
            p  += 3;
        } else {
            char one[2] = { *p, 0 };
            tft().setTextColor(fg, bg);
            tft().setTextFont(FONT_SMALL);
            // ⚠️ 必须显式指定 TL_DATUM。调用方可能刚把 datum 设成 TR_DATUM 没还原
            tft().setTextDatum(TL_DATUM);
            tft().drawString(one, cx, y);
            tft().setTextFont(1);
            cx += 6 * scale;
            p  += 1;
        }
    }
}

void cnTextCenter(const char* s, int16_t cx, int16_t y,
                  uint16_t fg, uint16_t bg, uint8_t scale) {
    cnText(s, cx - cnTextWidth(s, scale) / 2, y, fg, bg, scale);
}

// ============================================================
//  图形小工具 (文件内静态, 不需要写进 ui.h)
// ============================================================
static uint16_t _rgb565(int r, int g, int b) {
    if (r < 0) r = 0; if (r > 255) r = 255;
    if (g < 0) g = 0; if (g > 255) g = 255;
    if (b < 0) b = 0; if (b > 255) b = 255;
    return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}

// 把 RGB565 压暗成"未点亮"的幽灵色 (保留一点原本的色相)
static uint16_t _dim565(uint16_t c) {
    int r = (c >> 11) & 0x1F;
    int g = (c >> 5)  & 0x3F;
    int b =  c        & 0x1F;
    r /= 5; g /= 5; b /= 5;
    return (uint16_t)((r << 11) | (g << 5) | b);
}

// 彩虹渐变: 青蓝 → 青绿 → 绿 → 黄绿 → 黄 → 橙 → 橙红
static uint16_t _ringColor(int i) {
    static const uint8_t K[][3] = {
        {  0, 200, 255 },
        {  0, 255, 170 },
        {120, 255,  60 },
        {220, 255,   0 },
        {255, 200,   0 },
        {255, 110,   0 },
        {255,  50,  40 },
    };
    const int NK = (int)(sizeof(K) / sizeof(K[0]));
    float t = (float)i / (float)(RING_SEGMENTS - 1) * (float)(NK - 1);
    int k = (int)t;
    if (k > NK - 2) k = NK - 2;
    float f = t - (float)k;
    int r = K[k][0] + (int)(f * ((int)K[k + 1][0] - (int)K[k][0]));
    int g = K[k][1] + (int)(f * ((int)K[k + 1][1] - (int)K[k][1]));
    int b = K[k][2] + (int)(f * ((int)K[k + 1][2] - (int)K[k][2]));
    return _rgb565(r, g, b);
}

// 一朵云 (天气图标的部件)
static void _cloud(int16_t cx, int16_t cy, uint16_t c) {
    tft().fillCircle(cx - 8, cy + 3, 6, c);
    tft().fillCircle(cx + 1, cy - 1, 8, c);
    tft().fillCircle(cx + 10, cy + 4, 6, c);
    tft().fillRect(cx - 8, cy + 3, 19, 8, c);
}

// 居中画 "24°C": 数字用内置字体, 度数用一个手绘小圆圈, 单位 C
// (不用 UTF-8 的 ° —— 内置 ASCII 字体里 0xC2 0xB0 会显示成 "Â°")
static void _drawTempC(int16_t cx, int16_t cy, float v, uint16_t col, uint16_t bg) {
    char num[8];
    sprintf(num, "%.0f", v);
    tft().setTextFont(FONT_SMALL);
    tft().setTextColor(col, bg);
    tft().setTextDatum(TL_DATUM);
    int16_t nw = tft().textWidth(num);
    const int16_t degW = 5, cW = 6;
    int16_t x0 = cx - (nw + degW + cW) / 2;
    int16_t yTop = cy - 8;                 // FONT_SMALL 16px 高
    tft().drawString(num, x0, yTop);
    tft().drawCircle(x0 + nw + 2, yTop + 3, 2, col);   // ° 小圈
    tft().drawString("C", x0 + nw + degW, yTop);
    tft().setTextFont(1);
    tft().setTextDatum(TL_DATUM);
}

// 环周 4 个小字形 (时钟/铃铛/电池/电源), 半径 RING_GLYPH_R
static void _drawGlyphShape(uint8_t which, int16_t x, int16_t y, uint16_t c) {
    switch (which) {
    case 0:  // 时钟
        tft().drawCircle(x, y, 5, c);
        tft().drawLine(x, y, x, y - 3, c);
        tft().drawLine(x, y, x + 3, y + 1, c);
        break;
    case 1:  // 铃铛
        tft().fillTriangle(x - 4, y + 3, x + 4, y + 3, x, y - 5, c);
        tft().fillRect(x - 5, y + 3, 10, 2, c);
        tft().fillCircle(x, y + 7, 1, c);
        break;
    case 2:  // 电池
        tft().drawRect(x - 5, y - 4, 10, 8, c);
        tft().fillRect(x - 4, y - 3, 5, 6, c);
        tft().fillRect(x + 5, y - 2, 2, 4, c);
        break;
    default: // 电源
        tft().drawCircle(x, y + 1, 4, c);
        tft().drawFastVLine(x, y - 6, 6, c);
        break;
    }
}

// ============================================================
//  Ui
// ============================================================
void Ui::begin() {
    _needFull = true;
    _dirty    = true;

    // 翻面旋转用的精灵: 168x168x16bit = 56KB, 只放环内内容
    _spr = new TFT_eSprite(&display.tft());
    _spr->setColorDepth(16);
    _sprOk = (_spr->createSprite(kSprHalf * 2, kSprHalf * 2) != nullptr);
    Serial.printf("[UI] 翻面旋转精灵 168x168x16 %s\n", _sprOk ? "ok" : "FAIL");
}

void Ui::setMode(AppMode m) {
    if (m == _mode) return;
    _mode     = m;
    _needFull = true;
    _dirty    = true;
}

void Ui::render(bool force) {
    // 触摸校准页: 全屏独占
    if (TouchCal::active()) {
        TouchCal::render(force);
        _lastWifi = -1;
        _needFull = true;
        _dirty    = true;
        return;
    }

    // WiFi 设置页是全屏独占的: 放在 _frozen 判断之前
    if (WifiCfg::active()) {
        WifiCfg::render(force);
        _lastWifi = -1;      // 退回主界面时状态栏要重画一次
        _needFull = true;
        _dirty    = true;
        return;
    }

    // 调试台在屏上画了测试图样时冻结渲染
    if (_frozen && !force) return;

    // 背光全灭时完全跳过渲染 —— 这是省电关键
    if (display.isOff() && !force) return;

    // ⚠️ 时间/倒计时是"自己会变"的内容, 不能靠 invalidate() 驱动
    _pollTimeDrivenContent();

    if (!_dirty && !force) return;

    bool full = _needFull || force;
    _needFull = false;
    _dirty    = false;

    if (full) {
        tft().fillScreen(COL_BG);
        _drawStatusBar();
        _drawModeTabs();
        _lastMinute = _lastSecond = -1;
        _lastTemp   = -999;
        _lastFace   = -1;
        _lastRemainS= -1;
        _lastSetSec = -1;
        _lastFlipSub= -1;
        _lastCustomRun = -1;
        _lastDay    = -1;
        _lastWeatherVer = -1;
        _lastBatt   = Battery::percent();
        _lastVolt   = _battVoltKey();
        _lastWifi   = clk.synced() ? 1 : 0;   // 刚画过状态栏, 记为已同步
    } else {
        int16_t wf = clk.synced() ? 1 : 0;
        if (wf != _lastWifi) {
            _lastWifi = wf;
            _drawStatusBar();     // 只重画状态栏
        }

        // 电量百分比或电池电压变了 → 重画状态栏
        int16_t bp = Battery::percent();
        int16_t bv = _battVoltKey();
        if (bp != _lastBatt || bv != _lastVolt) {
            _lastBatt = bp;
            _lastVolt = bv;
            _drawStatusBar();
        }
    }

    switch (_mode) {
    case MODE_CLOCK:  _renderClock(full);  break;
    case MODE_FLIP:   _renderFlip(full);   break;
    case MODE_CUSTOM: _renderCustom(full); break;
    default: break;
    }
}

// 检查"随时间自动变化"的内容, 有变化就标脏
void Ui::_pollTimeDrivenContent() {
    // 状态栏电池百分比/电压 (所有功能页都显示): 变化时置脏, 不能等页面自己刷
    if ((int16_t)Battery::percent() != _lastBatt || _battVoltKey() != _lastVolt) {
        _dirty = true;
    }

    if (_mode == MODE_CLOCK) {
        DateTime dt = clk.now();
        int nowMin = dt.hour * 60 + dt.minute;
        if (nowMin != _lastMinute || dt.second != _lastSecond ||
            dt.day != _lastDay) _dirty = true;
        // 天气数据变了也要刷 (一次 fetch 同时更新 3 天预报 / 温度 / 湿度)
        const WeatherData& w = weather.data();
        if ((int32_t)w.fetchedAt != _lastWeatherVer) _dirty = true;
        // WiFi 在线状态(状态栏信号柱)变了也要刷
        int16_t wf = clk.synced() ? 1 : 0;
        if (wf != _lastWifi) _dirty = true;
    }
    else if (_mode == MODE_FLIP) {
        // ⚠️ 子状态跳变必须置脏, 否则进入 FM_RUNNING 后界面会卡在"等待翻面"
        int16_t sub = (int16_t)app.flipMode();
        if (sub != _lastFlipSub) _dirty = true;

        if (app.flipMode() != FM_WAITING) {
            int16_t rs = (int16_t)((app.flipRemainMs() + 999) / 1000);
            if (rs != _lastRemainS) _dirty = true;
        }
        if ((int16_t)imu.stableFace() != _lastFace) _dirty = true;
    }
    else if (_mode == MODE_CUSTOM) {
        if (app.customRunning() || app.customDoneWait()) {
            int16_t rs = (int16_t)((app.customRemainMs() + 999) / 1000);
            if (rs != _lastRemainS) _dirty = true;
        } else {
            // 设置态: 数值变化要重画大数字
            if ((int16_t)app.customSetSeconds() != _lastSetSec) _dirty = true;
        }
    }
}

// ------------------------------------------------------------
//  状态栏: 左侧 WiFi 信号柱, 右侧日期 (保持原样)
// ------------------------------------------------------------
void Ui::_drawStatusBar() {
    DateTime dt = clk.now();

    bool online = clk.synced();
    uint16_t c  = online ? COL_OK : COL_FG_DIM;
    tft().fillRect(4,  18, 3, 4, c);
    tft().fillRect(9,  14, 3, 8, c);
    tft().fillRect(14, 10, 3, 12, c);

    char buf[16];
    sprintf(buf, "%02u-%02u", dt.month, dt.day);

    tft().setTextFont(FONT_SMALL);
    int16_t dateW = tft().textWidth(buf);

    tft().setTextDatum(TR_DATUM);
    tft().setTextColor(COL_FG_DIM, COL_BG);
    tft().drawString(buf, SCR_W - 4, 8);
    tft().setTextFont(1);
    tft().setTextDatum(TL_DATUM);

    const char* wd = Clock::weekdayName(dt.weekday);
    int16_t wdW = cnTextWidth(wd, 1);
    int16_t wdX = SCR_W - 4 - dateW - 6 - wdW;
    cnText(wd, wdX, (STATUS_H - FONT_CN_H) / 2, COL_FG_DIM, COL_BG);

    // ---- 电量: 电池图标 + 百分比 + (有 INA219 时) 电压小字 ----
    uint8_t pct = Battery::percent();
    uint16_t bc = (pct >= 50) ? COL_OK : (pct >= 20 ? COL_YELLOW : COL_RED);
    tft().drawRect(22, 9, 20, 10, COL_FG_DIM);
    tft().fillRect(42, 12, 2, 4, COL_FG_DIM);
    tft().fillRect(23, 10, 18, 8, COL_BG);   // 先擦内芯: 百分比下降时旧的填充不能残留
    int16_t fillW = (int16_t)((18.0f * pct) / 100.0f + 0.5f);
    if (fillW > 0) tft().fillRect(23, 10, fillW, 8, bc);

    tft().setTextFont(FONT_SMALL);
    tft().setTextDatum(TL_DATUM);
    tft().setTextColor(bc, COL_BG);
    char pb[8];
    sprintf(pb, "%u%%", pct);
    // 百分比用固定宽度的槽位: "100%" → "9%" 变短时不会留下旧字
    int16_t pctSlot = tft().textWidth("100%") + 2;
    tft().fillRect(48, 7, pctSlot, 16, COL_BG);
    tft().drawString(pb, 48, 7);

    // 电压小字 (右对齐到"周X"左侧的固定槽位); 充电中显示橙色
    int16_t vSlotX = 48 + pctSlot + 4;
    int16_t vSlotW = wdX - 4 - vSlotX;
    if (vSlotW > 0) {
        tft().fillRect(vSlotX, 7, vSlotW, 16, COL_BG);
        float v = Battery::volts();
        if (Battery::hasSensor() && v >= 1.0f) {
            char vb[12];
            sprintf(vb, "%.2fV", v);
            int16_t vw = tft().textWidth(vb);
            if (vw > vSlotW) { sprintf(vb, "%.1fV", v); vw = tft().textWidth(vb); }
            if (vw <= vSlotW) {
                tft().setTextColor(Battery::charging() ? COL_ACCENT2 : COL_FG_DIM, COL_BG);
                tft().drawString(vb, vSlotX + vSlotW - vw, 7);
            }
        }
    }
    tft().setTextFont(1);
}

// ------------------------------------------------------------
//  底部三段式功能条 (替代原来的三个 4px 小圆点)
//    ┌────────┬────────┬────────┐
//    │ 默认   │ 翻转   │ 自定义 │   ← 选中格整块填蓝
//    └────────┴────────┴────────┘
//  每个格子 80x34, 是原来圆点命中面积(36x34)的 2 倍多, 且整格都是热区。
// ------------------------------------------------------------
void Ui::_drawModeTabs() {
    static const char* kLabel[3] = { "默认", "翻转", "自定义" };

    tft().fillRect(0, TAB_Y, SCR_W, TAB_H, COL_CARD);

    for (int i = 0; i < 3; i++) {
        int16_t x = (int16_t)(i * TAB_W);
        bool on = ((int)_mode == i);
        if (on) tft().fillRect(x, TAB_Y, TAB_W, TAB_H, COL_TAB_ON);

        // 竖分隔线 (选中格不描左边线, 免得蓝块边上多一道灰)
        if (i > 0 && !on) tft().drawFastVLine(x, TAB_Y, TAB_H, COL_TAB_EDGE);

        cnTextCenter(kLabel[i], x + TAB_W / 2,
                     TAB_Y + (TAB_H - FONT_CN_H) / 2,
                     on ? COL_WHITE : COL_FG_DIM,
                     on ? COL_TAB_ON : COL_CARD);
    }

    // 外框: 上边线 + 左右下三条 (fillRect 已经把底色铺满)
    tft().drawFastHLine(0, TAB_Y, SCR_W, COL_TAB_EDGE);
}

void Ui::_clearMain() {
    tft().fillRect(0, MAIN_Y, SCR_W, BOTTOM_Y - MAIN_Y, COL_BG);
}

// ============================================================
//  功能① 时钟页 (UI-1.png)
// ============================================================

// 三列天气卡: 表头 / 矢量图标 / 最高温 / 分隔线
void Ui::_drawWeatherCards() {
    const WeatherData& w = weather.data();
    const int16_t cx[3] = { 40, 120, 200 };
    static const char* kHead[3] = { "今天", "明天", "后天" };

    tft().fillRect(0, MAIN_Y, SCR_W, CLK_WX_LINE_Y - MAIN_Y + 2, COL_BG);

    for (int i = 0; i < 3; i++) {
        uint16_t hc = (i == 0) ? COL_CYAN : COL_FG_DIM;
        cnTextCenter(kHead[i], cx[i], CLK_WX_HEAD_Y, hc, COL_BG);

        uint8_t code = w.valid ? w.days[i].code : 3;
        _wxIcon(cx[i], CLK_WX_ICON_CY, code, hc);
    }

    if (w.valid) {
        for (int i = 0; i < 3; i++) {
            _drawTempC(cx[i], CLK_WX_TMAX_Y + 6, w.days[i].tMax,
                       (i == 0) ? COL_WHITE : COL_FG_DIM, COL_BG);
        }
    } else {
        cnTextCenter("无网络", SCR_W / 2, CLK_WX_TMAX_Y, COL_FG_DIM, COL_BG);
    }

    tft().drawFastHLine(12, CLK_WX_LINE_Y, SCR_W - 24, COL_CARD_EDGE);
}

// 矢量天气图标 (按 WMO code 分型, 约 30x30)
void Ui::_wxIcon(int16_t cx, int16_t cy, uint8_t code, uint16_t col) {
    (void)col;
    if (code == 0) {                                  // 晴: 太阳 + 8 道光芒
        tft().fillCircle(cx, cy, 7, COL_YELLOW);
        for (int i = 0; i < 8; i++) {
            float a = i * 3.14159265f / 4.0f;
            tft().drawLine(cx + (int16_t)(10 * sin(a)), cy - (int16_t)(10 * cos(a)),
                           cx + (int16_t)(14 * sin(a)), cy - (int16_t)(14 * cos(a)),
                           COL_YELLOW);
        }
    }
    else if (code <= 2) {                             // 多云: 露一半的太阳 + 云
        tft().fillCircle(cx + 6, cy - 6, 6, COL_YELLOW);
        _cloud(cx - 2, cy + 2, COL_FG);
    }
    else if (code == 3) {                             // 阴
        _cloud(cx, cy, COL_FG_DIM);
    }
    else if (code == 45 || code == 48) {              // 雾: 三条横线
        for (int i = 0; i < 3; i++)
            tft().drawFastHLine(cx - 12, cy - 6 + i * 7, 24, COL_FG_DIM);
    }
    else if (code >= 95) {                            // 雷阵雨: 云 + 黄色闪电 + 雨
        _cloud(cx, cy - 3, COL_FG_DIM);
        tft().fillTriangle(cx - 1, cy + 7, cx + 4, cy + 7, cx, cy + 13, COL_YELLOW);
        tft().fillTriangle(cx - 2, cy + 12, cx + 3, cy + 12, cx - 3, cy + 18, COL_YELLOW);
        tft().drawFastVLine(cx + 8, cy + 12, 5, COL_CYAN);
    }
    else if ((code >= 51 && code <= 67) ||
             (code >= 80 && code <= 82)) {            // 雨 / 阵雨
        _cloud(cx, cy - 3, COL_FG_DIM);
        for (int i = -1; i <= 1; i++)
            tft().drawFastVLine(cx + i * 8, cy + 11, 6, COL_CYAN);
    }
    else if (code >= 71 && code <= 77) {              // 雪
        _cloud(cx, cy - 3, COL_FG_DIM);
        for (int i = -1; i <= 1; i++)
            tft().fillCircle(cx + i * 8, cy + 14, 2, COL_WHITE);
    }
    else {
        _cloud(cx, cy, COL_FG_DIM);
    }
}

// 一条数据条: 图标 + 渐变轨道 + 数值
// kind: 0=温度(温度计) 1=湿度(水滴)
void Ui::_drawDataBar(int16_t y, uint8_t kind, float value, float ratio,
                      uint16_t c1, uint16_t c2) {
    const WeatherData& w = weather.data();
    tft().fillRect(0, y - 8, SCR_W, 30, COL_BG);

    uint16_t ic = (kind == 0) ? COL_ORANGE : COL_CYAN;
    if (kind == 0) {                                  // 温度计
        tft().fillRoundRect(20, y - 6, 5, 13, 2, ic);
        tft().fillCircle(22, y + 9, 4, ic);
    } else {                                          // 水滴
        tft().fillTriangle(22, y - 7, 17, y + 3, 27, y + 3, ic);
        tft().fillCircle(22, y + 3, 5, ic);
    }

    tft().drawRoundRect(CLK_BAR_X, y, CLK_BAR_W, CLK_BAR_H, 5, COL_TRACK);
    if (ratio < 0) ratio = 0;
    if (ratio > 1) ratio = 1;
    int fillW = (int)((CLK_BAR_W - 4) * ratio);
    if (fillW > 2)
        tft().fillRectHGradient(CLK_BAR_X + 2, y + 2, fillW, CLK_BAR_H - 4, c1, c2);

    if (!w.valid) {
        cnTextCenter("--", 214, y - 2, COL_FG_DIM, COL_BG);
    } else if (kind == 0) {
        _drawTempC(214, y + 5, value, COL_WHITE, COL_BG);
    } else {
        char b[8];
        sprintf(b, "%u%%", (uint8_t)value);
        tft().setTextFont(FONT_SMALL);
        tft().setTextColor(COL_WHITE, COL_BG);
        tft().setTextDatum(MC_DATUM);
        tft().drawString(b, 214, y + 5);
        tft().setTextFont(1);
        tft().setTextDatum(TL_DATUM);
    }
}

void Ui::_drawClockDate() {
    DateTime dt = clk.now();
    char buf[24];
    sprintf(buf, "%u月%u日 %s", dt.month, dt.day, Clock::weekdayName(dt.weekday));
    // 只清 194..214 (文字 198..214), 不碰到下面 y=216 起的第一条数据条
    tft().fillRect(0, CLK_DATE_Y - 4, SCR_W, 20, COL_BG);
    cnTextCenter(buf, SCR_W / 2, CLK_DATE_Y, COL_FG, COL_BG);
}

void Ui::_renderClock(bool full) {
    DateTime dt = clk.now();
    int nowMin = dt.hour * 60 + dt.minute;
    const WeatherData& w = weather.data();
    int32_t wv = (int32_t)w.fetchedAt;
    bool weatherChanged = (wv != _lastWeatherVer);

    // ---- 三列天气卡 (天气 fetch 后重画) ----
    if (full || weatherChanged) {
        _drawWeatherCards();
    }

    // ---- 青色七段大时间 HH:MM + AM/PM 徽标 (只在分钟变化时重画) ----
    if (full || nowMin != _lastMinute) {
        _lastMinute = nowMin;

        char hm[8];
        Clock::fmtHM(dt, hm);        // 24 小时制, 与 UI-1 的 "17:53 + PM" 一致

        tft().fillRect(0, 118, 194, 64, COL_BG);        // 时间带 (x 0..194)
        tft().fillRect(194, 118, 46, 34, COL_BG);       // AM/PM 带

        tft().setTextDatum(MC_DATUM);
        tft().setTextColor(COL_CYAN, COL_BG);
        tft().setTextFont(FONT_TIME_HUGE);              // 七段数码管
        tft().drawString(hm, SCR_W / 2, CLK_TIME_CY);
        tft().setTextFont(1);
        tft().setTextDatum(TL_DATUM);

        // 橙红 AM/PM 徽标
        bool pm = (dt.hour >= 12);
        tft().fillRoundRect(CLK_PM_X, CLK_PM_Y, CLK_PM_W, CLK_PM_H, 4,
                            pm ? COL_ORANGE : COL_CARD);
        tft().setTextDatum(MC_DATUM);
        tft().setTextColor(COL_BG, pm ? COL_ORANGE : COL_CARD);
        tft().setTextFont(FONT_SMALL);
        tft().drawString(pm ? "PM" : "AM", CLK_PM_X + CLK_PM_W / 2,
                         CLK_PM_Y + CLK_PM_H / 2);
        tft().setTextFont(1);
        tft().setTextDatum(TL_DATUM);
    }

    // ---- 秒 (小字, 每秒) ----
    if (full || dt.second != _lastSecond) {
        _lastSecond = dt.second;
        tft().fillRect(194, 154, 46, 28, COL_BG);
        tft().setTextDatum(TR_DATUM);
        tft().setTextColor(COL_FG_DIM, COL_BG);
        tft().setTextFont(FONT_SMALL);
        char s[4];
        sprintf(s, "%02u", dt.second);
        tft().drawString(s, CLK_SEC_X, CLK_SEC_Y);
        tft().setTextFont(1);
        tft().setTextDatum(TL_DATUM);
    }

    // ---- 日期行 (跨天重画) ----
    if (full || dt.day != _lastDay) {
        _lastDay = dt.day;
        _drawClockDate();
    }

    // ---- 温度 / 湿度 两条渐变数据条 ----
    if (full || weatherChanged) {
        float tr = w.valid ? (w.tempC + 10.0f) / 50.0f : 0.0f;
        float hr = w.valid ? (float)w.humidity / 100.0f : 0.0f;
        _drawDataBar(CLK_BAR1_Y, 0, w.tempC,        tr, COL_LIME,  COL_YELLOW);
        _drawDataBar(CLK_BAR2_Y, 1, (float)w.humidity, hr, COL_CYAN,  COL_GREEN);
    }

    _lastWeatherVer = wv;
    _lastTemp = w.valid ? (int16_t)(w.tempC * 10) : -999;
}

// ============================================================
//  功能②③ 共用: 分段彩虹圆环 (UI-2.png)
// ============================================================
// p = 剩余比例 [0..1]; 亮段数 = round(p*N), 从 12 点顺时针排布。
// singleColor=true 时用 col 单色 (功能②等待页用面对应色)。
// 每帧重画全部段: 每段都用两片 fillTriangle 完全覆盖, 不需要额外清屏。
void Ui::_drawSegmentRing(float p, bool singleColor, uint16_t col) {
    if (p < 0) p = 0;
    if (p > 1) p = 1;
    int litN = (int)(p * RING_SEGMENTS + 0.5f);
    const float step = 360.0f / (float)RING_SEGMENTS;   // 10°
    const float gap  = 2.0f;
    const float D2R  = 3.14159265f / 180.0f;

    for (int i = 0; i < RING_SEGMENTS; i++) {
        float a0 = (i * step + gap * 0.5f) * D2R;
        float a1 = ((i + 1) * step - gap * 0.5f) * D2R;
        float s0 = sin(a0), c0 = cos(a0);
        float s1 = sin(a1), c1 = cos(a1);
        // 自定义角度约定: 0° = 12 点, 顺时针增大
        int16_t ox0 = RING_CX + (int16_t)(RING_R_OUT * s0);
        int16_t oy0 = RING_CY - (int16_t)(RING_R_OUT * c0);
        int16_t ox1 = RING_CX + (int16_t)(RING_R_OUT * s1);
        int16_t oy1 = RING_CY - (int16_t)(RING_R_OUT * c1);
        int16_t ix0 = RING_CX + (int16_t)(RING_R_IN  * s0);
        int16_t iy0 = RING_CY - (int16_t)(RING_R_IN  * c0);
        int16_t ix1 = RING_CX + (int16_t)(RING_R_IN  * s1);
        int16_t iy1 = RING_CY - (int16_t)(RING_R_IN  * c1);

        uint16_t c;
        if (singleColor) {
            c = (i < litN) ? col : COL_SEG_OFF;
        } else {
            uint16_t base = _ringColor(i);
            c = (i < litN) ? base : _dim565(base);
        }
        tft().fillTriangle(ox0, oy0, ox1, oy1, ix1, iy1, c);
        tft().fillTriangle(ox0, oy0, ix1, iy1, ix0, iy0, c);
    }
}

void Ui::_drawRingGlyphs() {
    static const int ang[4] = { 45, 135, 225, 315 };
    const float D2R = 3.14159265f / 180.0f;
    for (int i = 0; i < 4; i++) {
        float a = ang[i] * D2R;
        int16_t x = RING_CX + (int16_t)(RING_GLYPH_R * sin(a));
        int16_t y = RING_CY - (int16_t)(RING_GLYPH_R * cos(a));
        _drawGlyphShape(i, x, y, COL_FG_DIM);
    }
}

// 计时页整页重画 (功能②计时态 / 功能③计时态共用)
void Ui::_drawTimerPage(uint32_t remainMs, uint32_t durMs, bool ringing,
                        const char* status, bool singleColor, uint16_t col,
                        bool full) {
    if (full) _clearMain();

    float rem = (durMs == 0) ? 1.0f : (float)remainMs / (float)durMs;
    if (rem < 0) rem = 0;
    if (rem > 1) rem = 1;

    // 清内圆 (半径 RING_R_IN-2, 不碰环), 避免旧数字/旧状态文字残留
    tft().fillCircle(RING_CX, RING_CY, RING_R_IN - 2, COL_BG);

    _drawSegmentRing(rem, singleColor, col);
    _drawRingGlyphs();
    _drawBigTime(RING_CX, RING_TIME_CY, remainMs, ringing);

    if (status && *status) {
        cnTextCenter(status, RING_CX, RING_STATUS_Y,
                     ringing ? COL_RING : COL_FG_DIM, COL_BG);
    }
}

// ============================================================
//  功能② 翻转定时
// ============================================================
// ---- 环内"等待翻面"内容 (按面旋转) ----
void Ui::_drawFlipInnerWaiting(uint8_t rot) {
    FaceDir f = imu.stableFace();
    uint16_t col = (f == FACE_UNKNOWN) ? COL_FG_DIM : FACE_COLORS[f & 0x07];

    display.tft().fillCircle(RING_CX, RING_CY, RING_R_IN - 2, COL_BG);

    bool spr = (rot != 0 && _sprOk);
    if (spr) { _spr->fillSprite(COL_BG); s_tgt = _spr; }
    const int16_t cx = spr ? kSprHalf : RING_CX;

    if (f == FACE_UNKNOWN) {
        cnTextCenter("请翻面", cx, wy(spr, RING_TIME_CY - 16), COL_FG, COL_BG);
        cnTextCenter("选择时长", cx, wy(spr, RING_STATUS_Y), COL_FG_DIM, COL_BG);
    } else {
        char buf[8];
        sprintf(buf, "%u", FACE_MINUTES[f]);
        tft().setTextDatum(MC_DATUM);
        tft().setTextColor(col, COL_BG);
        tft().setTextFont(FONT_TIME_HUGE);
        tft().drawString(buf, cx, wy(spr, RING_TIME_CY));
        tft().setTextFont(1);
        tft().setTextDatum(TL_DATUM);
        cnTextCenter("分钟", cx, wy(spr, RING_STATUS_Y), col, COL_BG);
    }
    if (spr) { s_tgt = nullptr; _pushRotated(rot); }
}

// ---- 环内"计时/响铃"内容 (按面旋转) ----
void Ui::_drawFlipInnerTimer(uint32_t remainMs, bool ringing, const char* status,
                             uint8_t rot) {
    display.tft().fillCircle(RING_CX, RING_CY, RING_R_IN - 2, COL_BG);

    bool spr = (rot != 0 && _sprOk);
    if (spr) { _spr->fillSprite(COL_BG); s_tgt = _spr; }
    const int16_t cx = spr ? kSprHalf : RING_CX;

    _drawBigTime(cx, wy(spr, RING_TIME_CY), remainMs, ringing);
    if (status && *status)
        cnTextCenter(status, cx, wy(spr, RING_STATUS_Y),
                     ringing ? COL_RING : COL_FG_DIM, COL_BG);

    if (spr) { s_tgt = nullptr; _pushRotated(rot); }
}

// 精灵 → 屏幕: 只贴圆内像素, 黑色背景跳过 (圆盘已清成黑底)
void Ui::_pushRotated(uint8_t rot) {
    TFT_eSPI& g  = display.tft();
    const int16_t S  = kSprHalf * 2;
    const int32_t r2 = (int32_t)(RING_R_IN - 2) * (RING_R_IN - 2);
    for (int16_t dy = 0; dy < S; dy++) {
        int16_t py = dy - kSprHalf;
        for (int16_t dx = 0; dx < S; dx++) {
            int16_t px = dx - kSprHalf;
            if ((int32_t)px * px + (int32_t)py * py > r2) continue;
            int16_t qx, qy;
            switch (rot) {           // 反算源坐标: R(-θ)·p
                case 1:  qx =  py; qy = -px; break;
                case 2:  qx = -px; qy = -py; break;
                case 3:  qx = -py; qy =  px; break;
                default: qx =  px; qy =  py; break;
            }
            uint16_t c = _spr->readPixel(qx + kSprHalf, qy + kSprHalf);
            if (c == COL_BG) continue;
            // ⚠️ 必须减掉精灵半边: dx 是精灵内坐标 (0..167), 不是相对圆心的偏移,
            //    以前写成 RING_CX+dx 会把内容整体推到右下并裁掉 (文字不在环心)
            g.drawPixel(RING_CX - kSprHalf + dx, RING_CY - kSprHalf + dy, c);
        }
    }
}

void Ui::_renderFlip(bool full) {
    FaceDir f = imu.stableFace();
    uint8_t rot = rotOf(f);
    int16_t sub = (int16_t)app.flipMode();
    bool subChanged = (sub != _lastFlipSub);
    bool rotChanged = (rot != _innerRot);
    _innerRot = rot;

    // 朝向 / 子状态跳变 → 整页重画
    if (full || (int16_t)f != _lastFace || subChanged) {
        _lastFace = f;
        _lastFlipSub = sub;
        full = true;
        _lastRemainS = -1;      // 清屏后必须复位, 否则倒计时不再重画
    }
    if (full) _clearMain();

    // ---- 等待翻面: 单色环 (颜色 = 当前面对应色) + 面时长 ----
    if (app.flipMode() == FM_WAITING) {
        if (full || rotChanged) {
            // 待命环用灰色: 整圈亮绿会被误看成"100% 剩余"
            _drawSegmentRing(1.0f, true, COL_FG_DIM);
            _drawRingGlyphs();
            _drawFlipInnerWaiting(rot);
        }
        return;
    }

    // ---- 计时 / 响铃 / 等待退出: 彩虹环 ----
    int16_t rs = (int16_t)((app.flipRemainMs() + 999) / 1000);

    // ---- 暂停: 灰色环 + 冻结的剩余时间 ----
    if (app.flipMode() == FM_PAUSED) {
        if (full || rotChanged || rs != _lastRemainS) {
            _lastRemainS = rs;
            _drawSegmentRing((float)app.flipRemainMs() / (float)app.flipDurationMs(),
                             true, COL_FG_DIM);
            _drawRingGlyphs();
            _drawFlipInnerTimer(app.flipRemainMs(), false, "已暂停", rot);
        }
        return;
    }

    // ⚠️ 必须带上 subChanged: FM_RINGING → FM_EXIT_WAIT 时 remain 一直是 0
    if (full || rs != _lastRemainS || rotChanged) {
        _lastRemainS = rs;
        bool ringing = (app.flipMode() == FM_RINGING);
        const char* st;
        if (app.flipMode() == FM_EXIT_WAIT || ringing) st = "时间到";
        else                                          st = "翻转中";
        _drawSegmentRing((float)app.flipRemainMs() / (float)app.flipDurationMs(),
                         false, 0);
        _drawRingGlyphs();
        _drawFlipInnerTimer(app.flipRemainMs(), ringing, st, rot);
    }
}

// ============================================================
//  功能③ 自定义定时
// ============================================================
void Ui::_renderCustom(bool full) {
    // 设置页 <-> 计时页 切换时必须整块重画
    int8_t runPage = (app.customRunning() || app.customDoneWait()) ? 1 : 0;
    if (runPage != _lastCustomRun) {
        _lastCustomRun = runPage;
        full = true;
        _lastRemainS = -1;
        _lastSetSec  = -1;
    }

    if (runPage) {
        int16_t rs = (int16_t)((app.customRemainMs() + 999) / 1000);
        if (full || rs != _lastRemainS) {
            _lastRemainS = rs;
            bool ringing = app.customRinging();
            bool flatPaused = app.customFlatPaused();
            const char* st = (app.customDoneWait() || ringing) ? "时间到"
                             : (flatPaused ? "已暂停" : "点击暂停");
            _drawTimerPage(app.customRemainMs(), app.customDurationMs(), ringing,
                           st, flatPaused, COL_FG_DIM, full);
        }
    } else {
        _renderCustomSetup(full);
    }
}

// ---- 功能③ 设置态: 60 分钟圆环表盘 ----
// 交互: 点圆环上任意位置 → 该位置的角度 (12 点 = 0/60 分, 顺时针) 即定时分钟;
//       "开始定时" 放在环心 → 选时间 + 开始在同一屏完成, 不用再按 +/-。
// 脏区: 环内 (r<RING_R_IN) 每次整个重画; 环外的 15/30/45/60 标签在圈外, 不会被动到。
void Ui::_renderCustomSetup(bool full) {
    uint32_t setSec = app.customSetSeconds();

    if (full) _clearMain();

    if (full || (int16_t)setSec != _lastSetSec) {
        _lastSetSec = (int16_t)setSec;

        // 清环内: 旧大数字 / 旧按钮都在这个圈里, 不清会叠字
        tft().fillCircle(RING_CX, RING_CY, RING_R_IN - 2, COL_BG);
        _drawSegmentRing((float)setSec / 3600.0f, false, 0);
        _drawDialLabels();
        cnTextCenter("点击圆环选分钟", RING_CX, DIAL_HINT_Y, COL_FG_DIM, COL_BG);
        _drawBigTime(SCR_W / 2, DIAL_TIME_CY, setSec * 1000UL, false);
        _drawDialStartButton();
    }
}

// 环外四向刻度: 上 60 / 右 15 / 下 30 / 左 45 (半径 DIAL_LABEL_R, 在环带外侧)
void Ui::_drawDialLabels() {
    static const char* kTxt[4] = { "60", "15", "30", "45" };
    for (int i = 0; i < 4; i++) {
        float a = (float)i * 90.0f * 0.0174533f;
        int16_t x = RING_CX + (int16_t)(DIAL_LABEL_R * sinf(a));
        int16_t y = RING_CY - (int16_t)(DIAL_LABEL_R * cosf(a));
        tft().setTextDatum(MC_DATUM);
        tft().setTextColor(COL_FG_DIM, COL_BG);
        tft().setTextFont(FONT_SMALL);
        tft().drawString(kTxt[i], x, y);
        tft().setTextFont(1);
        tft().setTextDatum(TL_DATUM);
    }
}

// 环心主按钮 (命中区见 app.cpp: DIAL_BTN_Y/DIAL_BTN_W/DIAL_BTN_H)
void Ui::_drawDialStartButton() {
    int16_t x = (SCR_W - DIAL_BTN_W) / 2;
    tft().fillRoundRect(x, DIAL_BTN_Y, DIAL_BTN_W, DIAL_BTN_H, 10, COL_CYAN);
    cnTextCenter("开始定时", SCR_W / 2,
                 DIAL_BTN_Y + (DIAL_BTN_H - FONT_CN_H) / 2, COL_BG, COL_CYAN);
}

// ============================================================
//  共用绘制
// ============================================================
// ⚠️ FONT_TIME_HUGE(7) 是七段数码管字体: 数字宽 32, 冒号 12, 高 48。
//    "MM:SS" = 4*32+12 = 140px, 恰好放进内半径 84 的环内。
//    本机 CUSTOM_MAX_SECONDS = 99*60+59, 永远不会出现 h>0 的 "H:MM:SS"。
void Ui::_drawBigTime(int16_t cx, int16_t centerY, uint32_t remainMs, bool ringing) {
    uint32_t r = (remainMs + 999) / 1000;
    uint8_t h = r / 3600;
    uint8_t m = (r % 3600) / 60;
    uint8_t s = r % 60;

    char buf[16];
    if (h > 0) sprintf(buf, "%u:%02u:%02u", h, m, s);
    else       sprintf(buf, "%02u:%02u", m, s);

    uint16_t col = ringing ? COL_RING : COL_WHITE;

    tft().setTextDatum(MC_DATUM);
    tft().setTextColor(col, COL_BG);
    tft().setTextFont(FONT_TIME_HUGE);
    tft().drawString(buf, cx, centerY);
    tft().setTextFont(1);
    tft().setTextDatum(TL_DATUM);
}

// 旧版留着但已无人调用; 保留符号只为兼容
void Ui::_drawProgressBar(int y, float p, uint16_t color) {
    const int x = 20, w = SCR_W - 40, h = 8;
    if (p < 0) p = 0;
    if (p > 1) p = 1;
    tft().drawRoundRect(x, y, w, h, 4, COL_FG_DIM);
    int fill = (int)((w - 4) * p);
    if (fill > 0) tft().fillRoundRect(x + 2, y + 2, fill, h - 4, 2, color);
}

// 旧版留着但已无人调用; 保留符号只为兼容
void Ui::_customLayout(int16_t& y) const {
    y = CS_PRE_Y0;
}

// ============================================================
//  触摸 (导航部分)
// ============================================================
bool Ui::onTap(int16_t x, int16_t y) {
    // 触摸校准页独占触摸
    if (TouchCal::active()) return TouchCal::onTap(x, y);

    // WiFi 设置页独占触摸
    if (WifiCfg::active()) return WifiCfg::onTap(x, y);

    // 底部三段式功能条: 每格 80x34, 整格都是热区 (原来 4px 圆点只有 ±18 的容错)
    if (y < TAB_Y) return false;
    int i = x / TAB_W;
    if (i < 0 || i > 2) return false;
    app.setMode((AppMode)i);
    return true;
}
