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
static float    s_usedMWh = 0.0f;  // 已从电池取走的净能量 mWh (保留小数: 几百 mW 时每秒只有零点几 mWh, 取整会全丢)
static float    s_capacityMWh = (float)BAT_CAPACITY_MWH;  // 满容量 mWh (NVS "cap" 标定值, 没有则用默认)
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
    s_usedMWh = (float)s_prefs.getUInt("used", 0);
    uint32_t cap = s_prefs.getUInt("cap", (uint32_t)BAT_CAPACITY_MWH);
    if (cap < 1000 || cap > 30000) cap = (uint32_t)BAT_CAPACITY_MWH;
    s_capacityMWh = (float)cap;
    if (s_usedMWh > s_capacityMWh) s_usedMWh = s_capacityMWh;

    s_lastMs = millis();
    s_saveMs = s_lastMs;
    s_ready  = true;

    // 先试 INA219; 没有就退回功耗模型
    s_sensor = Ina219::begin();
    if (s_sensor) {
        Ina219::update(millis());
        Serial.printf("[BATT] INA219 实测模式: %.2fV %.3fA  | 已用 %lu/%lu mWh (%u%%)\n",
                      Ina219::volts(), Ina219::amps(),
                      (unsigned long)usedMWh(), (unsigned long)capacityMWh(),
                      percent());
    } else {
        Serial.printf("[BATT] 无电流检测, 功耗模型估算: %u%%  (已用 %lu / %lu mWh)\n",
                      percent(), (unsigned long)usedMWh(),
                      (unsigned long)capacityMWh());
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
    // 阻塞过久 (联网/渲染等) 时不要把整段能量丢掉; 最多补记 1 分钟,
    // 防止首次调用或极端卡顿造成一次巨大的跳变。
    if (dt > 60000) dt = 60000;
    s_lastMs = nowMs;

    // 电池侧功率 (mW), 带符号: 正 = 放电(已用增加), 负 = 充电(已用减少)
    float mW;
    if (s_sensor) {
        Ina219::update(nowMs);
        float v = Ina219::volts();
        float a = Ina219::amps() * BAT_AMPS_SIGN;
        // 读不到电压(未接线)或电流在零点附近时不累计;
        // ⚠️ 以前用 fabsf(), 充电的反向电流会被当成放电, 出现"越充越少"
        if (v < 1.0f || fabsf(a) < BAT_CURRENT_DEADBAND_A) mW = 0.0f;
        else mW = v * a * 1000.0f;
    } else {
        mW = railMAmps() * 5.0f / BAT_BUCK_EFF;
    }
    // 浮点累计, 不再每秒取整 (以前 0.9W 时每秒 0.25mWh, +0.5 取整后恒为 0,
    // 能量全被舍掉, 界面看起来永远 100%)
    s_usedMWh += mW * (dt / 3600000.0f);
    if (s_usedMWh < 0.0f) s_usedMWh = 0.0f;
    if (s_usedMWh > s_capacityMWh) s_usedMWh = s_capacityMWh;

    if (nowMs - s_saveMs >= BAT_SAVE_MS) {
        s_saveMs = nowMs;
        save();
    }
}

void save() {
    s_prefs.putUInt("used", usedMWh());
}

uint8_t percent() {
    if (!s_ready) return 100;
    float used = s_usedMWh;
    if (used < 0.0f) used = 0.0f;
    if (used > s_capacityMWh) used = s_capacityMWh;
    float pct = 100.0f - used * 100.0f / s_capacityMWh;
    if (pct < 0.0f) pct = 0.0f;
    if (pct > 100.0f) pct = 100.0f;
    return (uint8_t)(pct + 0.5f);
}

uint32_t usedMWh() {
    float used = s_usedMWh;
    if (used < 0.0f) used = 0.0f;
    if (used > s_capacityMWh) used = s_capacityMWh;
    return (uint32_t)(used + 0.5f);
}

uint32_t capacityMWh() {
    return (uint32_t)(s_capacityMWh + 0.5f);
}

void setCapacityMWh(uint32_t mwh) {
    if (mwh < 1000) mwh = 1000;
    if (mwh > 30000) mwh = 30000;
    s_capacityMWh = (float)mwh;
    s_prefs.putUInt("cap", mwh);
}

uint32_t remainMin() {
    if (!s_ready || s_usedMWh >= s_capacityMWh) return 0;
    float mW;
    if (s_sensor) {
        float v = Ina219::volts();
        float a = Ina219::amps() * BAT_AMPS_SIGN;
        if (v < 1.0f || a <= BAT_CURRENT_DEADBAND_A) return 0;  // 充电/待机时剩余放电时间无意义
        mW = v * a * 1000.0f;
        if (mW < 1.0f) return 0;
    } else {
        mW = railMAmps() * 5.0f / BAT_BUCK_EFF;
    }
    if (mW <= 0.0f) return 0;
    float minutes = ((s_capacityMWh - s_usedMWh) / mW) * 60.0f;
    return (uint32_t)minutes;
}

void markFull() {
    s_usedMWh = 0.0f;
    save();
}

bool  hasSensor() { return s_sensor; }
float volts()     { return s_sensor ? Ina219::volts() : 0.0f; }
float amps()      { return s_sensor ? Ina219::amps()  : 0.0f; }
float watts()     { return s_sensor ? Ina219::watts() : 0.0f; }
bool  charging()  { return s_sensor && (Ina219::amps() * BAT_AMPS_SIGN) < -BAT_CURRENT_DEADBAND_A; }

}  // namespace Battery
