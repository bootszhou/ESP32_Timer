/**
 * ============================================================
 *  imu.cpp — QMI8658A 驱动 + 翻转检测实现
 * ============================================================
 *  寄存器表来自 QMI8658A Datasheet Rev 1.1 + SensorLib 实现
 * ============================================================
 */
#include "imu.h"
#include <Wire.h>
#include <Arduino.h>

// ---------------- 寄存器定义 ----------------
static constexpr uint8_t REG_WHOAMI      = 0x00;
static constexpr uint8_t REG_CTRL1       = 0x02;
static constexpr uint8_t REG_CTRL2       = 0x03;
static constexpr uint8_t REG_CTRL3       = 0x04;
static constexpr uint8_t REG_CTRL5       = 0x06;
static constexpr uint8_t REG_CTRL7       = 0x08;
static constexpr uint8_t REG_CTRL8       = 0x09;
static constexpr uint8_t REG_RESET       = 0x60;
static constexpr uint8_t REG_RST_RESULT  = 0x4D;
static constexpr uint8_t REG_AX_L        = 0x35;   // 从这里起 12 字节: axL,axH,ayL,ayH,azL,azH,gxL,gxH,gyL,gyH,gzL,gzH

static constexpr uint8_t WHOAMI_VALUE    = 0x05;
static constexpr uint8_t RST_RESULT_OK   = 0x80;
static constexpr uint8_t RESET_CMD       = 0xB0;

// CTRL1: bit6 = ADDR_AI (地址自增)
static constexpr uint8_t CTRL1_ADDR_AI   = 0x40;
// CTRL2: bit6:4 = aFS(量程), bit3:0 = aODR
//   aFS: 0=±2g 1=±4g 2=±8g 3=±16g
//   aODR: 3=1000Hz 4=500Hz 5=250Hz 6=125Hz 7=62.5Hz 8=31.25Hz
static constexpr uint8_t ACC_RANGE_4G    = 1;
static constexpr uint8_t ACC_ODR_125HZ   = 6;
// CTRL3: bit6:4 = gFS, bit3:0 = gODR
//   gFS: 0=±16dps ... 5=±512dps ... 7=±1024dps
//   gODR: 0=7174Hz ... 6=112.1Hz, 7=56.05Hz, 8=28.025Hz
static constexpr uint8_t GYR_RANGE_512DPS = 5;
static constexpr uint8_t GYR_ODR_112HZ     = 6;
// CTRL7: bit0 = aEN, bit1 = gEN
static constexpr uint8_t CTRL7_AEN = 0x01;
static constexpr uint8_t CTRL7_GEN = 0x02;

// 灵敏度 (LSB -> 物理量)
static constexpr float ACC_LSB_TO_G    = 4.0f   / 32768.0f;   // ±4g
static constexpr float GYR_LSB_TO_DPS  = 512.0f / 32768.0f;   // ±512dps

Imu imu;

// 模块 SA0 接高/接低决定 7 位地址是 0x6B/0x6A, 市面上两种板子都有。
// 开机时两个都探一遍, 探到 WHO_AM_I=0x05 的就用它, 省得用户自己改宏。
static uint8_t s_addr = IMU_I2C_ADDR;

// ---------------- 底层 I2C ----------------
static bool wr(uint8_t reg, uint8_t val) {
    Wire.beginTransmission(s_addr);
    Wire.write(reg);
    Wire.write(val);
    return Wire.endTransmission() == 0;
}

static bool rd(uint8_t reg, uint8_t* buf, size_t len) {
    Wire.beginTransmission(s_addr);
    Wire.write(reg);
    if (Wire.endTransmission(false) != 0) return false;
    if (Wire.requestFrom((uint8_t)s_addr, (uint8_t)len) != len) return false;
    for (size_t i = 0; i < len; i++) buf[i] = Wire.read();
    return true;
}

bool Imu::begin() {
    // 1. 基础通信检查: 自动识别 0x6A / 0x6B
    static const uint8_t cand[] = {IMU_I2C_ADDR, 0x6B};
    uint8_t id = 0;
    bool  found = false;
    for (uint8_t a : cand) {
        s_addr = a;
        id = 0xFF;
        if (rd(REG_WHOAMI, &id, 1) && id == WHOAMI_VALUE) { found = true; break; }
        Serial.printf("[IMU] 地址 0x%02X 无应答或 ID 不符 (读回 0x%02X)\n", a, id);
    }
    if (!found) {
        s_addr = IMU_I2C_ADDR;
        Serial.println("[IMU] I2C 无应答, 检查接线/地址(0x6A/0x6B)");
        return false;
    }
    Serial.printf("[IMU] 找到 QMI8658A @0x%02X (WHO_AM_I=0x05)\n", s_addr);

    // 2. 软复位
    wr(REG_RESET, RESET_CMD);
    delay(20);   // 复位期间芯片 NACK, 必须等

    uint8_t rst = 0;
    bool ok = false;
    for (int i = 0; i < 10; i++) {
        if (rd(REG_RST_RESULT, &rst, 1) && rst == RST_RESULT_OK) { ok = true; break; }
        delay(10);
    }
    if (!ok) {
        Serial.println("[IMU] 复位超时");
        return false;
    }

    // 3. 地址自增 + CTRL9 握手位
    wr(REG_CTRL1, CTRL1_ADDR_AI);
    wr(REG_CTRL8, 0x80);

    // 4. 加速度计: ±4g, 125Hz
    wr(REG_CTRL2, (ACC_RANGE_4G << 4) | ACC_ODR_125HZ);
    // 5. 陀螺仪: ±512dps, 112.1Hz
    wr(REG_CTRL3, (GYR_RANGE_512DPS << 4) | GYR_ODR_112HZ);
    // 6. 关闭低通滤波(保持响应快, 翻转检测需要)
    wr(REG_CTRL5, 0x00);
    // 7. 使能两个传感器
    wr(REG_CTRL7, CTRL7_AEN | CTRL7_GEN);

    delay(50);
    _ok = true;
    Serial.println("[IMU] QMI8658A 初始化完成 (±4g / ±512dps)");
    return true;
}

void Imu::_readRaw() {
    uint8_t b[12];
    if (!rd(REG_AX_L, b, sizeof(b))) return;   // 读失败就保留上一帧

    int16_t ax = (int16_t)((b[1] << 8) | b[0]);
    int16_t ay = (int16_t)((b[3] << 8) | b[2]);
    int16_t az = (int16_t)((b[5] << 8) | b[4]);
    int16_t gx = (int16_t)((b[7] << 8) | b[6]);
    int16_t gy = (int16_t)((b[9] << 8) | b[8]);
    int16_t gz = (int16_t)((b[11] << 8) | b[10]);

    _d.ax = ax * ACC_LSB_TO_G;
    _d.ay = ay * ACC_LSB_TO_G;
    _d.az = az * ACC_LSB_TO_G;
    _d.gx = gx * GYR_LSB_TO_DPS;
    _d.gy = gy * GYR_LSB_TO_DPS;
    _d.gz = gz * GYR_LSB_TO_DPS;
    _d.norm = sqrtf(_d.ax*_d.ax + _d.ay*_d.ay + _d.az*_d.az);
}

FaceDir Imu::_computeFace() const {
    // 归一化后看哪个轴的分量最大且超过阈值
    // ⚠️ 这里只认 4 个方向 (±X, ±Y), ±Z 返回 UNKNOWN ——
    //    因为设备是立着用的, 屏幕朝前/朝后不是"四个面"里的一个。
    //    如果实测发现贴装方向不同, 改这里即可, 不用动其它代码。
    if (_d.norm < 0.1f) return FACE_UNKNOWN;   // 失重/自由落体, 无朝向

    float nx = _d.ax / _d.norm;
    float ny = _d.ay / _d.norm;
    float nz = _d.az / _d.norm;

    float ax_abs = fabsf(nx), ay_abs = fabsf(ny), az_abs = fabsf(nz);

    // 每个分量必须绝对主导(避开 45° 斜面), 否则算不明确
    if (ay_abs > FLIP_AXIS_THRESHOLD && ay_abs >= ax_abs && ay_abs >= az_abs)
        return (ny < 0) ? FACE_UP : FACE_DOWN;    // 重力指向 -Y = 正常立放

    if (ax_abs > FLIP_AXIS_THRESHOLD && ax_abs >= ay_abs && ax_abs >= az_abs)
        return (nx < 0) ? FACE_LEFT : FACE_RIGHT;

    // ±Z 主导: 平放/仰面, 不属于四个计时面
    return FACE_UNKNOWN;
}

bool Imu::_isFlat() const {
    if (_d.norm < 0.1f) return false;   // 失重/自由落体
    float nx = _d.ax / _d.norm;
    float ny = _d.ay / _d.norm;
    float nz = _d.az / _d.norm;
    float ax = fabsf(nx), ay = fabsf(ny), az = fabsf(nz);
    // 屏幕朝上 / 朝下都是 Z 轴绝对主导。朝上朝下是 ±z 的符号差别,
    // 两者都要暂停计时, 所以这里只判绝对值, 不区分符号。
    return az > FLIP_AXIS_THRESHOLD && az >= ax && az >= ay;
}

void Imu::_evalFlip() {
    uint32_t now = millis();

    // ---------- 1. 通用运动检测 (用于"拿起即亮屏") ----------
    // 判据: 加速度模长明显偏离 1g, 或角速度明显不为零
    float gmag = sqrtf(_d.gx*_d.gx + _d.gy*_d.gy + _d.gz*_d.gz);
    bool moving = (fabsf(_d.norm - 1.0f) > 0.12f) || (gmag > 25.0f);
    if (moving) {
        _lastMotionAt = now;
        _sawFreefall  = true;      // 记录动过, 供调试观察
    }

    // ---------- 2. 稳定性: 朝向连续保持 FLIP_STABLE_MS 才承认 ----------
    // 这一条本身就能滤掉桌面震动/斜面滑动 —— 振动不可能让某个轴
    // 连续 300ms 占绝对主导。
    FaceDir f = _computeFace();
    if (f != _candFace) {
        _candFace  = f;
        _candSince = now;
    } else if (f != FACE_UNKNOWN && (now - _candSince) >= FLIP_STABLE_MS) {
        if (_face != f) {
            _face = f;
            // ---------- 3. 稳定朝向真的变了 → 这就是一次翻转 ----------
            // ⚠️ 这里故意**不要求**失重/过冲: 在桌面上缓慢翻转不会产生
            //    自由落体, 若强制要求会漏判。漏判比误判更伤害体验。
            //    FLIP_FREEFALL_G / FLIP_IMPACT_G 保留给"拿起"检测和
            //    后期若误判严重时的加强条件。
            if (_stableFace != FACE_UNKNOWN && f != _stableFace) {
                _stableFace = f;
                _event      = FLIP_CONFIRMED;
            } else if (_stableFace == FACE_UNKNOWN) {
                _stableFace = f;      // 首次确定朝向, 不算翻转
            }
        }
    }
    // 注意: 朝向变 UNKNOWN 不立即清 _face, 避免翻转过程中闪烁

    // ---------- 2b. 平放/扣放(屏幕朝上/朝下) 的稳定判定 ----------
    // 与面朝向同一套 300ms 稳定窗口, 滤掉翻转过程中短暂经过水平面的抖动。
    bool flatNow = _isFlat();
    if (flatNow != _candFlat) {
        _candFlat      = flatNow;
        _candFlatSince = now;
    } else if ((now - _candFlatSince) >= FLIP_STABLE_MS) {
        _flatStable = _candFlat;
    }

    (void)_freefallAt;
    (void)_sawFreefall;
}

uint32_t Imu::sinceMotion() const {
    return millis() - _lastMotionAt;
}


void Imu::setFakeFace(FaceDir f) {
    if (f == FACE_UNKNOWN || f >= FACE_COUNT) {
        clearFake();
        Serial.println("[IMU] 关闭朝向模拟, 朝向已清成 UNKNOWN");
        return;
    }
    _fake         = true;
    _fakeFace     = f;
    _face         = f;
    _stableFace   = f;
    _fakeFlat     = false;
    // 顺手标一个"刚动过": 功能③ 响铃后的"拿起重开"和息屏唤醒都靠它
    _lastMotionAt = millis();
    Serial.printf("[IMU] 朝向模拟 face=%d (%u 分钟)\n", (int)f, FACE_MINUTES[f]);
}

void Imu::setFakeFlat(bool on) {
    _fakeFlat = on;
    if (on) {
        _fake         = true;   // 模拟期间不碰 I2C
        _lastMotionAt = millis();
        Serial.printf("[IMU] 朝向模拟: 平放(屏幕朝上/朝下), face 保持 %d\n",
                      (int)_fakeFace);
    } else {
        Serial.println("[IMU] 模拟平放结束");
    }
}

void Imu::update() {
    // 模拟模式下不碰 I2C —— 否则没接线时每 20ms 一行红字
    if (_fake) return;
    // 同 Touch::update(): 没初始化成功就不轮询, 否则 50Hz 刷屏 I2C 错误
    if (!_ok) return;

    uint32_t now = millis();
    if (now - _lastSample < IMU_SAMPLE_MS) return;
    _lastSample = now;

    _readRaw();
    _evalFlip();
}

FlipEvent Imu::pollEvent() {
    FlipEvent e = _event;
    _event = FLIP_NONE;
    return e;
}

void Imu::dump() {
    Serial.printf("[IMU] a=(%+.2f,%+.2f,%+.2f)g |a|=%.2fg  g=(%+.0f,%+.0f,%+.0f)dps  face=%d stable=%d flat=%d\n",
                  _d.ax, _d.ay, _d.az, _d.norm,
                  _d.gx, _d.gy, _d.gz,
                  (int)_face, (int)_stableFace, (int)flatStable());
}
