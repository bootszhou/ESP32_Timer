/**
 * ============================================================
 *  ina219.cpp — INA219 电流/电压检测 (电池侧)
 * ============================================================
 *  INA219 内部:
 *    0x00 配置   → 0x399F: 32V 量程, PGA /8 (±320mV), 12bit,
 *                  分流+总线连续转换
 *    0x01 分流电压 → 10µV/LSB (有符号), I = Vshunt / R
 *    0x02 总线电压 → 4mV/LSB (>>3 后取值)
 *    0x05 校准   → 仅供内部功率寄存器用; I_LSB = 0.1mA 时 Cal=4096 (R=0.1Ω)
 *  本驱动直接用分流电压算电流, 不依赖校准寄存器, 但照常写入。
 * ============================================================
 */
#include "ina219.h"
#include "config.h"
#include <Arduino.h>
#include <Wire.h>
#include <math.h>

namespace Ina219 {

static uint8_t  s_addr  = 0;
static bool     s_ok    = false;
static float    s_v     = 0.0f;
static float    s_a     = 0.0f;
static uint32_t s_lastMs = 0;

static bool write16(uint8_t reg, uint16_t val) {
    Wire.beginTransmission(s_addr);
    Wire.write(reg);
    Wire.write((uint8_t)(val >> 8));
    Wire.write((uint8_t)(val & 0xFF));
    return Wire.endTransmission() == 0;
}

static bool read16(uint8_t reg, uint16_t& out) {
    Wire.beginTransmission(s_addr);
    Wire.write(reg);
    if (Wire.endTransmission(false) != 0) return false;
    if (Wire.requestFrom((int)s_addr, 2) != 2) return false;
    out = (uint16_t)((Wire.read() << 8) | Wire.read());
    return true;
}

bool begin() {
    s_ok = false;
    s_addr = 0;
    for (uint8_t a = 0x40; a <= 0x45; a++) {
        s_addr = a;
        uint16_t id = 0;
        if (read16(0xFE, id) && id == 0x399F) { s_ok = true; break; }
    }
    if (!s_ok) { s_addr = 0; return false; }

    if (!write16(0x00, 0x399F)) { s_ok = false; s_addr = 0; return false; }

    // 校准: Cal = 0.04096 / (I_LSB × R), I_LSB = 0.1mA
    float cal = 0.04096f / (0.0001f * BAT_SHUNT_OHMS);
    if (!write16(0x05, (uint16_t)(cal + 0.5f))) { s_ok = false; s_addr = 0; return false; }

    s_lastMs = millis();
    Serial.printf("[INA219] 找到 @0x%02X, R=%.3fΩ, Cal=%u\n",
                  s_addr, BAT_SHUNT_OHMS, (unsigned)(cal + 0.5f));
    return true;
}

bool present() { return s_ok; }

void update(uint32_t nowMs) {
    if (!s_ok) return;
    if (nowMs - s_lastMs < 500) return;   // 500ms 采一次, 电流变化不敏感
    s_lastMs = nowMs;

    uint16_t raw = 0;
    if (!read16(0x02, raw)) return;       // 总线电压
    float v = (float)(raw >> 3) * 0.004f;

    if (!read16(0x01, raw)) return;       // 分流电压 (有符号)
    float shuntV = (float)(int16_t)raw * 10e-6f;
    float a = shuntV / BAT_SHUNT_OHMS;

    s_v = v;
    s_a = a;
}

float volts() { return s_v; }
float amps()  { return s_a; }
float watts() { return s_v * s_a; }

}  // namespace Ina219
