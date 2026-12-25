/**
 * ============================================================
 *  debug.cpp — 串口调试台实现
 * ============================================================
 */
#include "debug.h"
#include "config.h"
#include "display.h"
#include "touch.h"
#include "imu.h"
#include "clock.h"
#include "weather.h"
#include "buzzer.h"
#include "audio.h"
#include "battery.h"
#include "app.h"
#include "ui.h"
#include "ui_theme.h"
#include "wifisetting.h"
#include "touchcal.h"
#include <Arduino.h>
#include <Wire.h>
#include <WiFi.h>
#include <TFT_eSPI.h>

static bool s_imuStream   = false;
static bool s_touchStream = false;
static uint32_t s_streamAt = 0;

namespace Dbg {

bool imuStreamOn()   { return s_imuStream; }
bool touchStreamOn() { return s_touchStream; }

// ---------------- 测试图样 ----------------
static void drawColorBars() {
    TFT_eSPI& t = display.tft();
    static const uint16_t cols[8] = {
        TFT_WHITE, TFT_YELLOW, TFT_CYAN, TFT_GREEN,
        TFT_MAGENTA, TFT_RED, TFT_BLUE, TFT_BLACK
    };
    const int bw = SCR_W / 8;
    for (int i = 0; i < 8; i++)
        t.fillRect(i * bw, 0, bw, SCR_H, cols[i]);
    // 加边框, 便于看清边缘是否被裁掉(SPI 时序问题常表现为边缘错位)
    t.drawRect(0, 0, SCR_W, SCR_H, TFT_WHITE);
    ui.freeze(true);   // 冻住渲染, 否则主循环 1 秒内就把图样刷掉
    Serial.println("[DBG] 画了 8 色条 + 白边框. 检查: 1)从左到右白黄青绿紫红蓝黑 "
                   "2)竖条边界清晰无锯齿 3)最外一圈白框完整");
    Serial.println("[DBG] 按 q 恢复界面刷新");
}

static void drawGrid() {
    TFT_eSPI& t = display.tft();
    t.fillScreen(TFT_BLACK);
    for (int x = 0; x < SCR_W; x += 20) t.drawFastVLine(x, 0, SCR_H, 0x4208);
    for (int y = 0; y < SCR_H; y += 20) t.drawFastHLine(0, y, SCR_W, 0x4208);
    t.drawRect(0, 0, SCR_W, SCR_H, TFT_WHITE);
    // 四角标记: 若某个角出现, 而别一个角看不到, 说明分辨率/rotation 错了
    t.fillRect(0, 0, 6, 6, TFT_RED);
    t.fillRect(SCR_W - 6, 0, 6, 6, TFT_GREEN);
    t.fillRect(0, SCR_H - 6, 6, 6, TFT_BLUE);
    t.fillRect(SCR_W - 6, SCR_H - 6, 6, 6, TFT_YELLOW);
    ui.freeze(true);
    Serial.printf("[DBG] 画了 20px 网格. 数格子: 横向应有 %d 格, 纵向 %d 格\n",
                  SCR_W / 20, SCR_H / 20);
    Serial.println("[DBG] 四角: 左上红 右上绿 左下蓝 右下黄");
    Serial.println("[DBG] 按 q 恢复界面刷新");
}

static void drawCenterText() {
    TFT_eSPI& t = display.tft();
    t.fillScreen(TFT_BLACK);
    t.setTextDatum(MC_DATUM);
    t.setTextColor(TFT_WHITE, TFT_BLACK);
    t.setTextFont(4);
    t.drawString("240x320", SCR_W / 2, SCR_H / 2 - 24);
    t.setTextFont(2);
    t.setTextColor(TFT_CYAN, TFT_BLACK);
    t.drawString("lcdwiki MSP2834", SCR_W / 2, SCR_H / 2 + 6);
    t.drawString("ILI9341 + FT6336G", SCR_W / 2, SCR_H / 2 + 26);
    t.setTextFont(1);
    t.setTextDatum(TL_DATUM);
    // 中文点阵自检 (缺字会画成空心方框)
    cnTextCenter("时间分钟开始", SCR_W / 2, SCR_H / 2 + 48, TFT_YELLOW, TFT_BLACK);
    cnTextCenter("请翻面清零自定义", SCR_W / 2, SCR_H / 2 + 70, TFT_GREEN, TFT_BLACK);
    ui.freeze(true);
    Serial.println("[DBG] 居中文字测试. 检查: 文字应水平垂直都居中, 不偏不裁");
    Serial.println("[DBG] 下面两行中文若有空心方框 → ui_font_cn.h 缺字, 跑 gen_font.py 重新生成");
    Serial.println("[DBG] 按 q 恢复界面刷新");
}

static void drawBorderOnly() {
    TFT_eSPI& t = display.tft();
    t.fillScreen(TFT_BLACK);
    t.drawRect(0, 0, SCR_W, SCR_H, TFT_WHITE);
    t.drawRect(1, 1, SCR_W - 2, SCR_H - 2, TFT_WHITE);
    ui.freeze(true);
    Serial.println("[DBG] 只画白框. 若有缺边/断线 → SPI 频率太高或接线过长, "
                   "把 platformio.ini 的 SPI_FREQUENCY 从 40M 降到 27M 再试");
    Serial.println("[DBG] 按 q 恢复界面刷新");
}

// ---------------- 背光扫 ----------------
static void backlightSweep() {
    Serial.println("[DBG] 背光: 100% → 50% → 20% → 0% → 100%");
    display.backlight(255); delay(700);
    display.backlight(128); delay(700);
    display.backlight(51);  delay(700);
    display.backlight(0);   delay(700);
    display.backlight(BL_BRIGHT_DEFAULT);
    // 重置静置计时, 否则 _updateIdleDim() 会立刻把刚恢复的亮度又调暗
    app.poke();
    Serial.println("[DBG] 背光扫完. 若完全无变化 → 查 PIN_LCD_BL(15) 和 LED 脚接线");
}

static void imuDump() {
    Serial.printf("[IMU] face=%d stable=%d  ", (int)imu.face(), (int)imu.stableFace());
    imu.dump();
}

static void imuCalibGuide() {
    Serial.println("[DBG] === IMU 朝向映射标定 ===");
    Serial.println("[DBG] 以「正常立放」为 0 度, 每逆时针转 90 度停 1 秒, 记下 face:");
    Serial.println("[DBG]   正常立放  (0 度)     → 期望 face=2 (FACE_DOWN)    5 分钟");
    Serial.println("[DBG]   逆时针 90 度          → 期望 face=3 (FACE_LEFT)   10 分钟");
    Serial.println("[DBG]   逆时针 180 度 (倒放)   → 期望 face=1 (FACE_UP)     60 分钟");
    Serial.println("[DBG]   逆时针 270 度         → 期望 face=4 (FACE_RIGHT)  30 分钟");
    Serial.println("[DBG] 若面序不对: 改 include/config.h 的 FACE_MINUTES[];");
    Serial.println("[DBG] 若是某个姿势恒为 UNKNOWN: 改 imu.cpp:_computeFace() 的轴判定;");
    Serial.println("[DBG] 若某方向永远 UNKNOWN, 说明该轴不在 ±X/±Y, 需要换轴。");
    Serial.println("[DBG] 当前映射由 FACE_MINUTES[] 决定 (config.h)");
    Serial.printf ("[DBG] FACE_MINUTES = {0, %d, %d, %d, %d}  (UP,DOWN,LEFT,RIGHT)\n",
                   FACE_MINUTES[1], FACE_MINUTES[2], FACE_MINUTES[3], FACE_MINUTES[4]);
}

static void touchRawStream(bool on) {
    s_touchStream = on;
    Serial.printf("[DBG] 触摸原始值打印 %s\n", on ? "开" : "关");
    if (on) {
        Serial.printf("[DBG] 当前校准: maxX=%u maxY=%u swap=%d mx=%d my=%d\n",
                      touch.rawMaxX(), touch.rawMaxY(),
                      (int)TP_SWAP_XY, (int)TP_MIRROR_X, (int)TP_MIRROR_Y);
        Serial.println("[DBG] 请点屏幕四角, 看 raw 范围:");
        Serial.println("[DBG]   点左上 → raw 应 ≈ (0,0)");
        Serial.println("[DBG]   点右下 → raw 应 ≈ (maxX, maxY)");
        Serial.println("[DBG] 若点左上得到 (0,maxY) 之类 → 需要换 swap/mirror");
        Serial.println("[DBG] 调法: 改 config.h 的 TP_SWAP_XY / TP_MIRROR_X / TP_MIRROR_Y,");
        Serial.println("[DBG]       或串口敲 'x' 用 setCalib 现场试");
    }
}

// ---------------- 命令分发 ----------------
static void help() {
    Serial.println();
    Serial.println("========== 调试命令 ==========");
    Serial.println("  b  8 色条 (查颜色/接线)");
    Serial.println("  g  20px 网格 (查分辨率/裁剪)");
    Serial.println("  c  居中文字 (查坐标系)");
    Serial.println("  e  只画边框 (查 SPI 稳定性)");
    Serial.println("  q  退出测试图样, 恢复界面刷新");
    Serial.println("  l  背光扫 (查背光 PWM)");
    Serial.println("  i  IMU 打一行");
    Serial.println("  I  IMU 连续打印 开/关");
    Serial.println("  m  IMU 朝向标定指引");
    Serial.println("  t  触摸原始值 开/关");
    Serial.println("  T  触摸校准复位到 config.h 默认值");
    Serial.println("  z  铃声6_机械闹铃 一遍 2.0s (功放)");
    Serial.println("  Z  闹铃 5s (功放, 试响度)");
    Serial.println("  a  功放测试音 1kHz 500ms");
    Serial.println("  A  功放扫频 100Hz→4kHz 2s (测频响)");
    Serial.println("  v  麦克风电平 1s (首次会自动初始化 I2S1)");
    Serial.println("  n  NTP 立即校时 (会连 WiFi)");
    Serial.println("  w  天气立即拉一次 (会连 WiFi)");
    Serial.println("  s  打印当前系统时间");
    Serial.println("  W  开/关 WiFi 设置页 (等同屏上长按)");
    Serial.println("  k  开/关 触摸校准页 (触摸点不准时用这个)");
    Serial.println("  1  切功能① 时钟");
    Serial.println("  2  切功能② 翻转定时");
    Serial.println("  3  切功能③ 自定义定时");
    Serial.println("  f  打印 Flash/PSRAM/堆信息");
    Serial.println("  j  电量状态 (INA219 实测 / 未接时模型估算)");
    Serial.println("  J  电量按'刚充满'重置 (充满电池后按, 作为 100% 基准)");
    Serial.println("  K  容量标定: 把当前已用 mWh 记为实际满容量 (跑空自动关机后用)");
    Serial.println("  r  重启");
    Serial.println("  h  本帮助");
    Serial.println("---- 整行命令 (需回车换行结尾) ----");
    Serial.println("  @名称,密码   保存/更新 WiFi 凭据并置为优先(存 NVS, 自动记住多个网络)");
    Serial.println("  @名称        只改名称(密码沿用该网络已保存的, 没有则沿用当前密码)");
    Serial.println("  \\?           查看已保存的网络列表/连接状态");
    Serial.println("  \\clear       清除全部已保存的 WiFi 网络 (不会回落到 secrets.h 默认值)");
    Serial.println("---- # 系列 (免手测功能②③) ----");
    Serial.println("  #f1 ~ #f4    模拟 IMU 朝向 1=UP 2=DOWN 3=LEFT 4=RIGHT");
    Serial.println("  #f0          关闭朝向模拟 (接上 IMU 后用)");
    Serial.println("  #t<秒>       功能③ 立即开始 N 秒倒计时");
    Serial.println("  #s           功能③ 停止");
    Serial.println("  #p           模拟点圆环内圈: 功能② 暂停/继续");
    Serial.println("  #v<N>        功能② 时长压缩 N 倍 (N=1 正常, #v100 → 5分钟变3秒)");
    Serial.println("  #?           打印当前状态 (给脚本断言用)");
    Serial.println("  |            用当前凭据立刻重连");
    Serial.println("==============================");
    Serial.println();
}

static void cmd(char c) {
    switch (c) {
    case 'b': drawColorBars();    break;
    case 'g': drawGrid();         break;
    case 'c': drawCenterText();   break;
    case 'e': drawBorderOnly();   break;
    case 'l': backlightSweep();   break;
    case 'q':
        ui.freeze(false);
        ui.wakeFull();
        Serial.println("[DBG] 已恢复界面刷新");
        break;

    case 'i': imuDump();          break;
    case 'I':
        s_imuStream = !s_imuStream;
        Serial.printf("[DBG] IMU 连续打印 %s\n", s_imuStream ? "开" : "关");
        break;
    case 'm': imuCalibGuide();    break;

    case 't': touchRawStream(!s_touchStream); break;
    case 'T':
        touch.setCalib(TP_RAW_MAX_X, TP_RAW_MAX_Y,
                       TP_SWAP_XY, TP_MIRROR_X, TP_MIRROR_Y);
        // 四点校准也要一起清掉, 否则 _map() 优先走 _quadValid 那套,
        // 上面这行 setCalib 等于白设, 用户会觉得"复位命令没用"。
        touch.clearCalibQuad();
        touch.saveCalib();
        Serial.printf("[DBG] 触摸校准已复位并保存: maxX=%u maxY=%u swap=%d mx=%d my=%d (四点校准已清除)\n",
                      TP_RAW_MAX_X, TP_RAW_MAX_Y,
                      (int)TP_SWAP_XY, (int)TP_MIRROR_X, (int)TP_MIRROR_Y);
        break;

    case 'z':
        Audio::alarmOn(2000);        // 铃声6 一遍 (2.00s), 自动停
        Serial.println("[DBG] 铃声6_机械闹铃 一遍 (2.00s)");
        break;
    case 'Z':
        Audio::alarmOn(5000);        // 5 秒后自动停
        Serial.println("[DBG] 闹铃 5s (功放), 再敲 z 可提前停");
        break;

    case 'a':
        if (!Audio::isReady()) { Serial.println("[DBG] 功放未就绪"); break; }
        Serial.printf("[DBG] 功放 1kHz 500ms, 音量 %u%%\n", (unsigned)Audio::volume());
        Audio::playTone(1000, 500);
        Serial.println("[DBG] 放音结束");
        break;
    case 'A':
        if (!Audio::isReady()) { Serial.println("[DBG] 功放未就绪"); break; }
        Serial.println("[DBG] 扫频 100Hz→4kHz 2s ...");
        Audio::sweep(100, 4000, 2000);
        Serial.println("[DBG] 扫频结束");
        break;
    case 'v': {
        if (!Audio::micReady() && !Audio::micBegin()) {
            Serial.println("[DBG] 麦克风 I2S1 初始化失败");
            break;
        }
        int l = Audio::micRms(500, 0);
        int r = Audio::micRms(500, 1);
        Serial.printf("[DBG] 麦克风电平: 左=%d 右=%d (0-100, 静音≈0, 说话≈10-40)\n", l, r);
        if (l < 3 && r < 3) Serial.println("[DBG]   都接近 0 → 检查 SCK/WS/SD 接线、VDD 是否 3V3");
        else if (l < r)     Serial.println("[DBG]   右声道更强 → 敲 'v' 前改 micSetChannel(1) 或查 L/R 引脚");
        break;
    }

    case 'n': {
        Serial.println("[DBG] 连 WiFi 校时...");
        if (clk.wifiOn()) {
            bool ok = clk.syncNow();
            clk.wifiOff();
            Serial.printf("[DBG] 校时 %s\n", ok ? "成功" : "失败");
        } else {
            Serial.println("[DBG] WiFi 连不上, 检查 include/secrets.h 的 SSID/密码");
        }
        break;
    }
    case 'w': {
        if (clk.wifiOn()) {
            weather.fetch();
            clk.wifiOff();
            Serial.printf("[DBG] 天气: 有效=%d 温度=%.1f 代码=%d\n",
                          (int)weather.data().valid, weather.data().tempC,
                          (int)weather.data().code);
        } else {
            Serial.println("[DBG] WiFi 连不上");
        }
        break;
    }
    case 's': {
        DateTime dt = clk.now();
        Serial.printf("[DBG] %04u-%02u-%02u %02u:%02u:%02u %s  synced=%d\n",
                      dt.year, dt.month, dt.day, dt.hour, dt.minute, dt.second,
                      Clock::weekdayName(dt.weekday), (int)clk.synced());
        break;
    }

    // 切功能前先解冻: 否则按 1/2/3 后界面不刷新, 看起来像死机
    case '1': ui.freeze(false); app.setMode(MODE_CLOCK);  Serial.println("[DBG] → 功能①"); break;
    case '2': ui.freeze(false); app.setMode(MODE_FLIP);   Serial.println("[DBG] → 功能②"); break;
    case '3': ui.freeze(false); app.setMode(MODE_CUSTOM); Serial.println("[DBG] → 功能③"); break;

    case 'f':
        Serial.printf("[DBG] Flash=%uKB  PSRAM=%uKB  FreeHeap=%uKB  MinFreeHeap=%uKB\n",
                      ESP.getFlashChipSize() / 1024,
                      ESP.getPsramSize() / 1024,
                      ESP.getFreeHeap() / 1024,
                      ESP.getMinFreeHeap() / 1024);
        break;

    case 'W':
        // 串口开/关 WiFi 设置页 —— 自动化测试用: 脚本里没法长按屏幕,
        // 但长按走的是同一个 WifiCfg::open(), 功能等价。
        if (WifiCfg::active()) {
            WifiCfg::close();
            Serial.println("[DBG] 关闭 WiFi 设置页");
        } else {
            WifiCfg::open();
            Serial.println("[DBG] 打开 WiFi 设置页 (屏上长按也可)");
        }
        ui.wakeFull();
        break;

    case 'k':
        // 串口进/出触摸校准页 —— 这是触摸本身不准时的唯一救命入口:
        // 触摸彻底歪了的话, 屏幕上的按钮你根本点不中, 也就没法"长按进校准"。
        // 串口不受触摸影响, 所以要留这条路。
        if (TouchCal::active()) {
            TouchCal::close();
            Serial.println("[DBG] 关闭触摸校准页");
        } else {
            TouchCal::open();
            Serial.println("[DBG] 打开触摸校准页 (屏上长按底部条也可)");
        }
        ui.wakeFull();
        break;

    case 'x': {
        // 触摸寄存器全量转储。触摸"完全没反应"时先看这个:
        //   能读到 0xA3=0x64 → I2C 通着, 问题在坐标/状态位
        //   全读 0x00 或全部失败 → I2C 没通(接线/上拉/地址)
        //   0x02 恒为 0 而 0x03..0x06 有变化 → TD_STATUS 位置不对
        Serial.println("[DBG] 触摸寄存器转储 (0x00-0x0A, 0xA3, 0xA5):");
        for (uint8_t r = 0x00; r <= 0x0A; r++) {
            uint8_t v = 0xFF;
            bool ok = touch.readReg(r, &v);
            Serial.printf("  0x%02X = %s0x%02X\n", r, ok ? "" : "读取失败 ", v);
        }
        for (uint8_t r = 0xA3; r <= 0xA5; r++) {
            uint8_t v = 0xFF;
            bool ok = touch.readReg(r, &v);
            Serial.printf("  0x%02X = %s0x%02X\n", r, ok ? "" : "读取失败 ", v);
        }
        Serial.printf("[DBG] INT 脚电平 = %d (空闲应=1, 有触摸=0)\n",
                      digitalRead(PIN_CTP_INT));
        break;
    }

    case 'y': {
        // 固件内高速轮询触摸芯片 10 秒。
        // 为什么不用 'x' 一遍遍发命令: 'x' 走串口往返, 一次要几百毫秒,
        // 手指按下的瞬间很容易被漏掉, 于是"明明在按却一直读到 0"。
        // 这里在 MCU 内部以 ~100Hz 直接读寄存器, 同时监视 INT 脚的跳变。
        //   INT 有跳变但 TD_STATUS=0  → 芯片检测到了, 但数据不在 0x02
        //   INT 也没跳变              → 面板/排线/供电问题, 芯片根本没感知
        pinMode(PIN_CTP_INT, INPUT_PULLUP);
        Serial.println("[DBG] 触摸监视 10 秒, 请现在按住屏幕...");
        uint32_t t0      = millis();
        uint8_t  lastTd  = 0xFF;
        int      lastInt = -1;
        uint16_t hits    = 0;
        uint16_t edges   = 0;
        uint16_t samples = 0;
        while (millis() - t0 < 10000) {
            uint8_t buf[5] = {0};
            samples++;
            int lvl = digitalRead(PIN_CTP_INT);
            if (lastInt >= 0 && lvl != lastInt) edges++;
            lastInt = lvl;

            if (touch.readReg(0x02, buf)) {
                if (buf[0] != lastTd) {
                    // 有按压时顺便把坐标一起打出来 —— 判断 swap/mirror 就靠它
                    if (buf[0] > 0) {
                        uint8_t raw[4] = {0};
                        if (touch.readReg(0x03, raw)) {           // P1_XH 起 4 字节
                            uint16_t rx = ((uint16_t)(raw[0] & 0x0F) << 8) | raw[1];
                            uint16_t ry = ((uint16_t)(raw[2] & 0x0F) << 8) | raw[3];
                            Serial.printf("[DBG] t=%4lums TD=0x%02X raw=(%u,%u)"
                                          " screen=(%u,%u)\n",
                                          (unsigned long)(millis() - t0), buf[0],
                                          rx, ry, touch.point().x, touch.point().y);
                        } else {
                            Serial.printf("[DBG] t=%4lums TD=0x%02X (坐标读取失败)\n",
                                          (unsigned long)(millis() - t0), buf[0]);
                        }
                    } else {
                        Serial.printf("[DBG] t=%4lums TD=0x%02X 抬起\n",
                                      (unsigned long)(millis() - t0), buf[0]);
                    }
                    lastTd = buf[0];
                }
                if (buf[0] > 0) hits++;
            }
            delay(5);
        }
        Serial.printf("[DBG] 采样 %u 次: TD_STATUS>0 = %u, INT 跳变 = %u\n",
                      samples, hits, edges);
        if (hits == 0 && edges == 0) {
            Serial.println("[DBG] ⚠️ 芯片既没数据也没 INT 跳变 —— 它根本没感知到触摸");
            Serial.println("[DBG]    三种可能, 按可能性排序:");
            Serial.println("[DBG]      1) CTP_INT / CTP_RST 没真正接到 ESP32");
            Serial.println("[DBG]      2) 芯片还在休眠: 需要写 0xA5=0x00 唤醒(已做)");
            Serial.println("[DBG]        但复位时序可能不足, 试 CTP_RST 拉低 100ms");
            Serial.println("[DBG]      3) 屏模块触摸排线(FPC)松脱 —— 硬件问题");
        } else if (hits == 0 && edges > 0) {
            Serial.println("[DBG] ⚠️ INT 在跳变(芯片感知到了), 但 TD_STATUS 读 0");
            Serial.println("[DBG]    → 寄存器布局与 FT6336G 不一致, 需要换地址读");
        }
        break;
    }

    case 'p': {
        Serial.printf("[DBG] I2C 扫描 SDA=%d SCL=%d @%d kHz\n",
                      PIN_I2C_SDA, PIN_I2C_SCL, (int)(I2C_FREQ / 1000));
        for (uint8_t a = 1; a < 127; a++) {
            Wire.beginTransmission(a);
            if (Wire.endTransmission() == 0) Serial.printf("  设备 0x%02X\n", a);
        }
        // INA219 在第二路 I2C1 上，一并扫一下方便接线排查
        Serial.printf("[DBG] I2C1 扫描 SDA=%d SCL=%d @400 kHz\n",
                      BAT_I2C_SDA, BAT_I2C_SCL);
        for (uint8_t a = 1; a < 127; a++) {
            Wire1.beginTransmission(a);
            if (Wire1.endTransmission() == 0) Serial.printf("  I2C1 设备 0x%02X\n", a);
        }
        break;
    }

    case 'r': Serial.println("[DBG] 重启..."); delay(100); ESP.restart(); break;

    case 'h': help(); break;

    case 'j': {
        if (Battery::hasSensor()) {
            const char* dir = Battery::charging() ? "充电中"
                            : (fabsf(Battery::amps()) > BAT_CURRENT_DEADBAND_A ? "放电中" : "待机/无负载");
            Serial.printf("[BATT] 实测 %.2fV %.3fA %.2fW (%s) | 已用 %lu/%lu mWh | %u%% | 剩余约 %lu 分钟\n",
                          Battery::volts(), Battery::amps(), fabsf(Battery::watts()), dir,
                          (unsigned long)Battery::usedMWh(),
                          (unsigned long)Battery::capacityMWh(),
                          Battery::percent(),
                          (unsigned long)Battery::remainMin());
        } else {
            Serial.printf("[BATT] 估算 %u%%  已用 %lu/%lu mWh  剩余约 %lu 分钟 (未接 INA219)\n",
                          Battery::percent(), (unsigned long)Battery::usedMWh(),
                          (unsigned long)Battery::capacityMWh(),
                          (unsigned long)Battery::remainMin());
        }
        break;
    }
    case 'J':
        Battery::markFull();
        ui.invalidate();
        Serial.println("[DBG] 电量已按\"刚充满\"重置");
        break;
    case 'K': {
        uint32_t used = Battery::usedMWh();
        if (used < 1000) {
            Serial.printf("[DBG] 容量标定失败: 当前已用仅 %lu mWh. 需先跑一次完整放电到自动关机\n",
                          (unsigned long)used);
            break;
        }
        Battery::setCapacityMWh(used);
        ui.invalidate();
        Serial.printf("[DBG] 容量标定完成: 实际满容量 = %lu mWh (已存 NVS). 下次充满电后按 J 归零\n",
                      (unsigned long)Battery::capacityMWh());
        break;
    }

    case '\r': case '\n': break;   // 忽略空行
    default:
        Serial.printf("[DBG] 未知命令 '%c', 按 h 看帮助\n", c);
        break;
    }
}

// ---- 整行命令缓冲 ----
// 单字符命令传不了参数, 而 WiFi 名称/密码必须在串口上能精确改写:
// 软键盘上多打一个字符, 屏上根本看不出来(实测 "Gearline" 存成
// "Gearlinev", WiFi 一直报 NO_AP_FOUND)。所以开一条整行通道。
static char s_line[100];
static int  s_lineLen = 0;

static void lineCmd(const char* line) {
    // 语法:  @名称,密码        → 保存/更新 WiFi 凭据, 置为优先(列表头部)并存在 NVS
    //        @名称             → 只改名称, 密码沿用该网络已保存的 (没有则沿用当前密码)
    //        \\?               → 打印已保存的网络列表(密码只给长度, 不打印明文,
    //                            免得串口日志被截图外传)
    //        \\clear           → 清除全部已保存网络
    if (line[0] == '\\') {
        if (line[1] == '?') {
            uint8_t n = WifiCfg::savedCount();
            Serial.printf("[DBG] 已保存 %u 个 WiFi 网络 (下标 0 = 最近保存/优先; 连接时按信号强度挑在场的):\n",
                          (unsigned)n);
            for (uint8_t i = 0; i < n; i++) {
                Serial.printf("  [%u] SSID='%s' (%u 字符)  密码长度=%u\n", (unsigned)i,
                              WifiCfg::savedSsid(i),
                              (unsigned)strlen(WifiCfg::savedSsid(i)),
                              (unsigned)strlen(WifiCfg::savedPassword(i)));
            }
            Serial.printf("[DBG] 连接状态=%d  已校时=%d\n",
                          (int)WiFi.status(), (int)clk.synced());
        } else if (strncmp(line, "\\clear", 6) == 0) {
            WifiCfg::forgetAll();
            ui.invalidate();
        } else {
            Serial.println("[DBG] 行命令: \\? 查看已保存 WiFi | \\clear 清除全部已保存 WiFi");
        }
        return;
    }

    if (line[0] == '|') {
        // 立刻用当前凭据重连一次, 用于改完凭据后马上验证
        Serial.println("[DBG] 用当前凭据重连...");
        if (clk.wifiOn()) {
            clk.syncNow();
            weather.fetch();
            clk.wifiOff();
        } else {
            Serial.println("[DBG] 连不上, 看上面 WiFi 报的错误码");
        }
        ui.wakeFull();
        return;
    }

    // ---- # 系列: 功能② / 功能③ 的免手测命令 ----
    // IMU 没接线时, 功能② 的状态机(开跑→翻面重开→响铃→等超时退出)
    // 完全没法验证。用 "喂朝向" 的办法可以直接把整条链路跑一遍,
    // 而 App::_updateFlip() 一行都不用改。
    if (line[0] == '#') {
        char sub = line[1];
        int  arg = atoi(line + 2);
        if (sub == 'f') {
            if (arg <= 0) {
                imu.clearFake();
                Serial.println("[DBG] 关闭 IMU 朝向模拟");
            } else if (arg < FACE_COUNT) {
                // 先切到功能②, 否则喂了朝向也看不到界面变化
                ui.freeze(false);
                app.setMode(MODE_FLIP);
                imu.setFakeFace((FaceDir)arg);
            } else {
                Serial.println("[DBG] 朝向取值 1=UP 2=DOWN 3=LEFT 4=RIGHT");
            }
        } else if (sub == 't') {
            ui.freeze(false);
            app.setMode(MODE_CUSTOM);
            app.customSetSeconds((uint32_t)(arg < 10 ? 10 : arg));
            app.customStart();
            Serial.printf("[DBG] 功能③ 开始 %d 秒\n", arg);
        } else if (sub == 's') {
            app.customStop();
            Serial.println("[DBG] 功能③ 已停止");
        } else if (sub == 'p') {
            // 模拟"点圆环内圈": 走和真触摸完全相同的 handleTap 路径
            ui.freeze(false);
            if (app.mode() != MODE_FLIP) app.setMode(MODE_FLIP);
            app.handleTap(RING_CX, RING_CY);
            Serial.println("[DBG] 模拟内圈点击 (暂停/继续)");
        } else if (sub == 'l') {
            // 模拟"屏幕朝上/朝下平放": 保持当前模拟面不变
            ui.freeze(false);
            imu.setFakeFlat(arg != 0);
            Serial.printf("[DBG] 模拟平放 %s\n", arg ? "开始" : "结束");
        } else if (sub == '?') {
            app.dumpState();
        } else if (sub == 'v') {
            // 倍率用整数分子表达: #v1 = 正常, #v100 = 压缩 100 倍
            // (#v0.01 这种小数在 atoi 下会读成 0, 干脆只收整数分母)
            float m = 1.0f;
            if (arg > 1) m = 1.0f / (float)arg;
            app.setTestSpeed(m);
            Serial.printf("[DBG] 功能② 5/10/30/60 分钟将按 1/%d 压缩, 即 %.1f/%.1f/%.0f/%.0f 秒\n",
                          arg, 300.0f * m, 600.0f * m, 1800.0f * m, 3600.0f * m);
        } else {
            Serial.println("[DBG] #f<1-4> 朝向 | #f0 关闭 | #l<0/1> 平放模拟 | #t<秒> 功能③ | #s 停止 | #p 内圈点击 | #v<N> 压缩");
        }
        return;
    }

    if (line[0] != '@') {
        Serial.println("[DBG] 未知行命令, 支持: @名称,密码 | \\? | | | #...");
        return;
    }

    // 拆 "名称,密码"
    char buf[100];
    strncpy(buf, line + 1, sizeof(buf) - 1);
    buf[sizeof(buf) - 1] = 0;
    char* comma = strchr(buf, ',');
    if (comma) *comma = 0;

    if (comma) {
        WifiCfg::setCredentials(buf, comma + 1);
        Serial.printf("[DBG] 已写入 SSID='%s' 密码长度=%u\n",
                      buf, (unsigned)strlen(comma + 1));
    } else {
        WifiCfg::setCredentials(buf, nullptr);   // 已保存过的沿用旧密码, 否则沿用当前密码
        Serial.printf("[DBG] 已写入 SSID='%s' (密码未改)\n", buf);
    }
    Serial.println("[DBG] 按 '|' 立刻重连验证");
}

void begin() {
    Serial.println();
    Serial.println("[DBG] 调试台就绪, 按 h 看命令");
    help();
}

void update() {
    // 收串口 (非阻塞)
    while (Serial.available()) {
        int c = Serial.read();
        if (c <= 0) continue;

        // ---- 行模式: '@' 开头的整行命令 ----
        // 单字符命令没法传参数(SSID/密码), 而软键盘上打错一个字符在屏上
        // 根本看不出来 —— 实测出现过 "Gearline" 存成 "Gearlinev", 结果
        // WiFi 一直 NO_AP_FOUND, 但从界面上完全看不出错在哪。
        // 所以留一条串口整行通道:  @名称,密码
        if (s_lineLen > 0 || c == '@' || c == '\\' || c == '|' || c == '#') {
            if (c == '\r' || c == '\n') {
                s_line[s_lineLen] = 0;
                if (s_lineLen > 0) lineCmd(s_line);
                s_lineLen = 0;
                continue;
            }
            if (s_lineLen < (int)sizeof(s_line) - 1) s_line[s_lineLen++] = (char)c;
            else s_lineLen = 0;   // 太长, 丢弃
            continue;
        }

        if (c != '\r' && c != '\n') cmd((char)c);
    }

    // 连续打印限速 200ms, 别把串口刷爆
    uint32_t now = millis();
    if (now - s_streamAt < 200) return;
    s_streamAt = now;

    if (s_imuStream)   imuDump();
    if (s_touchStream && touch.point().pressed) {
        Serial.printf("[TP] raw→screen=(%u,%u)  justPressed=%d justReleased=%d\n",
                      touch.point().x, touch.point().y,
                      (int)touch.justPressed(), (int)touch.justReleased());
    }
}

} // namespace Dbg
