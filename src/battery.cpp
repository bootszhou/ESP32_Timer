/**
 * ============================================================
 *  battery.cpp — 电池电量估算 (软件模型)
 * ============================================================
 *  模型常量全部在 config.h (BAT_*), 依据:
 *    调试手册 §5 电流表: 全亮无WiFi ~160mA, 息屏 ~45mA, 峰值 350mA
 *    实测: 功放放音 5V 轨 +260~300mA @ 音量 75
 * ============================================================
 */
#include "battery.h"
#include "config.h"
#include <Arduino.h>
#include <Preferences.h>

namespace Battery {

static Preferences s_prefs;
static uint32_t s_usedMWh = 0;     // 已从电池取走多少 mWh
static uint32_t s_lastMs  = 0;
static uint32_t s_saveMs  = 0;
static bool     s_ready   = false;

static bool     s_wifiOn  = false;
static bool     s_audioOn = false;
static uint8_t  s_blDuty  = BL_BRIGHT_DEFAULT;
static uint8_t  s_volume  = 50;

// 5V 轨电流模型 (mA)
static float railMAmps() {
    float ma = BAT_IDLE_MA;
    ma += BAT_BACKLIGHT_MA * ((float)s_blDuty / 255.0f);
    if (s_wifiOn)  ma += BAT_WIFI_MA;
    if (s_audioOn) ma += BAT_AUDIO_MA_PER_VOL * (float)s_volume;
    return ma;
}

void begin() {
    s_prefs.begin("batt", false);
    s_usedMWh = s_prefs.getUInt("used", 0);
    if (s_usedMWh > BAT_CAPACITY_MWH) s_usedMWh = BAT_CAPACITY_MWH;

    s_lastMs = millis();
    s_saveMs = s_lastMs;
    s_ready  = true;

    Serial.printf("[BATT] 电量估算: %u%%  (已用 %lu / %lu mWh)\n",
                  percent(), (unsigned long)s_usedMWh,
                  (unsigned long)BAT_CAPACITY_MWH);
}

void setLoad(bool wifiOn, bool audioOn, uint8_t backlightDuty, uint8_t volume) {
    s_wifiOn  = wifiOn;
    s_audioOn = audioOn;
    s_blDuty  = backlightDuty;
    s_volume  = volume;
}

void update(uint32_t nowMs) {
    if (!s_ready) return;

    uint32_t dt = nowMs - s_lastMs;
    if (dt < 1000) return;                 // 1Hz 累计, 减少浮点累计误差
    if (dt > 10000) {                      // 异常长间隔 (阻塞/暂停): 跳过本次
        s_lastMs = nowMs;
        return;
    }
    s_lastMs = nowMs;

    // 电池侧功率 (mW) = 5V 轨功率 / buck 效率
    float mW = railMAmps() * 5.0f / BAT_BUCK_EFF;
    s_usedMWh += (uint32_t)(mW * (dt / 3600000.0f) + 0.5f);
    if (s_usedMWh > BAT_CAPACITY_MWH) s_usedMWh = BAT_CAPACITY_MWH;

    if (nowMs - s_saveMs >= BAT_SAVE_MS) {
        s_saveMs = nowMs;
        save();
    }
}

void save() {
    s_prefs.putUInt("used", s_usedMWh);
}

uint8_t percent() {
    if (!s_ready) return 100;
    uint32_t used = (s_usedMWh > BAT_CAPACITY_MWH) ? BAT_CAPACITY_MWH : s_usedMWh;
    return (uint8_t)(100UL - (used * 100UL) / BAT_CAPACITY_MWH);
}

uint32_t usedMWh() { return s_usedMWh; }

uint32_t remainMin() {
    if (!s_ready || s_usedMWh >= BAT_CAPACITY_MWH) return 0;
    float mW = railMAmps() * 5.0f / BAT_BUCK_EFF;
    if (mW <= 0.0f) return 0;
    float minutes = ((float)(BAT_CAPACITY_MWH - s_usedMWh) / mW) * 60.0f;
    return (uint32_t)minutes;
}

void markFull() {
    s_usedMWh = 0;
    save();
}

}  // namespace Battery
