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

static TwoWire& bus() { return Wire1; }   // INA219 用第二路 I2C, 不和触摸/IMU 抢 5/7

static bool write16(uint8_t reg, uint16_t val) {
    bus().beginTransmission(s_addr);
    bus().write(reg);
    bus().write((uint8_t)(val >> 8));
    bus().write((uint8_t)(val & 0xFF));
    return bus().endTransmission() == 0;
}

static bool read16(uint8_t reg, uint16_t& out) {
    bus().beginTransmission(s_addr);
    bus().write(reg);
    if (bus().endTransmission(false) != 0) return false;
    if (bus().requestFrom((int)s_addr, 2) != 2) return false;
    out = (uint16_t)((bus().read() << 8) | bus().read());
    return true;
}

bool begin() {
    s_ok = false;
    s_addr = 0;
    Wire1.begin(BAT_I2C_SDA, BAT_I2C_SCL, 400000);
    Serial.printf("[INA219] I2C1 SDA=%d SCL=%d @400kHz\n", BAT_I2C_SDA, BAT_I2C_SCL);
    uint8_t foundAddr = 0;
    uint16_t foundId = 0;
    for (uint8_t a = 0x40; a <= 0x4F; a++) {
        s_addr = a;
        uint16_t cfg = 0, idFE = 0, idFF = 0;
        if (!read16(0x00, cfg)) continue;
        read16(0xFE, idFE);
        read16(0xFF, idFF);
        Serial.printf("[INA219] 0x%02X: cfg=0x%04X idFE=0x%04X idFF=0x%04X\n",
                      a, cfg, idFE, idFF);
        if (cfg == 0x399F) { s_ok = true; break; }        // INA219 上电默认配置
        if (!foundId) { foundAddr = a; foundId = (idFE ? idFE : cfg); }
    }
    if (!s_ok) {
        if (foundId == 0x5449) {
            Serial.println("[INA219] 发现 INA226/INA260 系列 (0xFE=0x5449), 本驱动暂不支持 —— 告诉我, 我加");
        } else if (foundId) {
            Serial.printf("[INA219] 0x%02X 有设备但配置/ID=0x%04X, 不认识 (INA219 期望 cfg=0x399F)\n",
                          foundAddr, foundId);
        } else {
            Serial.printf("[INA219] 总线上 0x40~0x4F 没有设备 —— 检查 Vcc(3.3V)/GND/SDA(%d)/SCL(%d)\n",
                          BAT_I2C_SDA, BAT_I2C_SCL);
        }
        s_addr = 0;
        return false;
    }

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
