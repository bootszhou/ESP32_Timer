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
#include "ina219.h"
#include <Arduino.h>
#include <Preferences.h>
#include <math.h>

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
static bool     s_sensor  = false;   // INA219 已就绪 → 走实测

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

    // 先试 INA219; 没有就退回功耗模型
    s_sensor = Ina219::begin();
    if (s_sensor) {
        Ina219::update(millis());
        Serial.printf("[BATT] INA219 实测模式: %.2fV %.3fA  | 已用 %lu/%lu mWh (%u%%)\n",
                      Ina219::volts(), Ina219::amps(),
                      (unsigned long)s_usedMWh, (unsigned long)BAT_CAPACITY_MWH,
                      percent());
    } else {
        Serial.printf("[BATT] 无电流检测, 功耗模型估算: %u%%  (已用 %lu / %lu mWh)\n",
                      percent(), (unsigned long)s_usedMWh,
                      (unsigned long)BAT_CAPACITY_MWH);
    }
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

    // 电池侧功率 (mW): 有传感器用实测 V×I, 否则用 5V 轨模型 / buck 效率
    float mW;
    if (s_sensor) {
        Ina219::update(nowMs);
        // 方向接反时电流为负, 取绝对值继续累计
        mW = fabsf(Ina219::amps()) * Ina219::volts() * 1000.0f;
        if (Ina219::volts() < 1.0f) mW = 0.0f;   // 读不到电压(未接线)不累计
    } else {
        mW = railMAmps() * 5.0f / BAT_BUCK_EFF;
    }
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
    float mW;
    if (s_sensor) {
        mW = fabsf(Ina219::amps()) * Ina219::volts() * 1000.0f;
        if (mW < 1.0f) return 0;    // 电流≈0 时剩余时间无意义
    } else {
        mW = railMAmps() * 5.0f / BAT_BUCK_EFF;
    }
    if (mW <= 0.0f) return 0;
    float minutes = ((float)(BAT_CAPACITY_MWH - s_usedMWh) / mW) * 60.0f;
    return (uint32_t)minutes;
}

void markFull() {
    s_usedMWh = 0;
    save();
}

bool  hasSensor() { return s_sensor; }
float volts()     { return s_sensor ? Ina219::volts() : 0.0f; }
float amps()      { return s_sensor ? Ina219::amps()  : 0.0f; }
float watts()     { return s_sensor ? Ina219::watts() : 0.0f; }

}  // namespace Battery
