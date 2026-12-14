/**
 * ============================================================
 *  touch.cpp — FT6336G 触摸实现
 * ============================================================
 */
#include "touch.h"
#include "ui_theme.h"      // SCR_W / SCR_H
#include <Wire.h>
#include <Arduino.h>
#include <math.h>   // lroundf
#include <Preferences.h>

// FT6336G 寄存器表 (FocalTech 通用):
//   0x00 DEVICE_MODE   0x01 GEST_ID   0x02 TD_STATUS
//   0x03 P1_XH  0x04 P1_XL  0x05 P1_YH  0x06 P1_YL
//   0xA3 CHIP_ID (=0x64)      0xA5 DEVICE_MODE 写入口
// ⚠️ 这里曾经把 TD_STATUS 写成 0x00, 后果是**触摸完全没反应**:
//    0x00 是 DEVICE_MODE(正常工作模式下恒为 0), 于是 points 永远读到 0,
//    驱动一直认为"没有手指按下", 串口里连一行 [TP] raw 都不会打出来 ——
//    看起来很像是接线/硬件坏了, 实际只是寄存器偏了 2 个位置。
static constexpr uint8_t REG_TD_STATUS = 0x02;
static constexpr uint8_t REG_P1_XH     = 0x03;
static constexpr uint8_t REG_CHIP_ID   = 0xA3;
static constexpr uint8_t FT6336G_ID    = 0x64;
static constexpr uint32_t POLL_MS      = 20;   // 50Hz

Touch touch;

bool Touch::_read(uint8_t reg, uint8_t* buf, uint8_t len) {
    Wire.beginTransmission(CTP_I2C_ADDR);
    Wire.write(reg);
    if (Wire.endTransmission(false) != 0) return false;
    if (Wire.requestFrom((uint8_t)CTP_I2C_ADDR, (uint8_t)len) != len) return false;
    for (size_t i = 0; i < len; i++) buf[i] = Wire.read();
    return true;
}

bool Touch::_write(uint8_t reg, uint8_t val) {
    Wire.beginTransmission(CTP_I2C_ADDR);
    Wire.write(reg);
    Wire.write(val);
    return Wire.endTransmission() == 0;
}

bool Touch::begin() {
    loadCalib();        // 先载入 NVS 里的校准值(若有)

    // 硬件复位
    pinMode(PIN_CTP_RST, OUTPUT);
    digitalWrite(PIN_CTP_RST, LOW);
    delay(10);
    digitalWrite(PIN_CTP_RST, HIGH);
    delay(300);     // FT6336G 复位后需要较长稳定时间

    pinMode(PIN_CTP_INT, INPUT_PULLUP);

    // 读芯片 ID 确认通信
    uint8_t id = 0;
    if (!_read(REG_CHIP_ID, &id, 1)) {
        Serial.println("[TP] I2C 无应答, 检查接线");
        return false;
    }
    if (id != FT6336G_ID) {
        Serial.printf("[TP] CHIP_ID=0x%02X, 期望 0x64 (FT6336G)\n", id);
        // 不 return false —— 有些批次 ID 不同但协议兼容, 继续试
    } else {
        Serial.println("[TP] FT6336G 就绪");
    }

    // 设为正常工作模式
    _write(0xA5, 0x00);   // DEVICE_MODE: 0 = normal
    delay(20);
    _ok = true;
    return true;
}

void Touch::update() {
    // ⚠️ 没初始化成功就别再轮询了。
    //    触摸没接时 I2C 上拉悬空, 每次 requestFrom 都会失败并在串口打一行
    //    `[E][Wire.cpp:499] i2cWriteReadNonStop returned Error -1`, 50Hz 轮询
    //    就是每秒 50 行, 串口直接被刷爆, 真正的日志全被冲走。
    if (!_ok) return;

    uint32_t now = millis();
    if (now - _lastPoll < POLL_MS) return;
    _lastPoll = now;

    _justPressed  = false;
    _justReleased = false;

    uint8_t buf[5] = {0};
    if (!_read(REG_TD_STATUS, buf, sizeof(buf))) {
        // ⚠️ I2C 偶尔读失败。若失败时直接 return, 而恰好上一帧是"手指按下",
        //    _pt.pressed 就会一直停在 true, justReleased 永远不发,
        //    界面以为你一直按着 —— 功能③会一直处于"暂停"状态出不来。
        //    这里连续失败 3 次(60ms)才认作松手, 避免单次抖动误判。
        if (++_failCnt >= 3) {
            _pt.pressed = false;
            if (_lastPressed) _justReleased = true;
            _lastPressed = false;
            _failCnt = 0;
        }
        return;
    }
    _failCnt = 0;

    uint8_t points = buf[0] & 0x0F;
    bool pressed = (points > 0);

    if (pressed) {
        uint16_t rawX = ((uint16_t)(buf[1] & 0x0F) << 8) | buf[2];
        uint16_t rawY = ((uint16_t)(buf[3] & 0x0F) << 8) | buf[4];

        _rawX = rawX;
        _rawY = rawY;
        // 刚按下那一帧的坐标单独存一份, 校准用
        if (!_lastPressed) {
            _pressRawX = rawX;
            _pressRawY = rawY;
        }

        // 调试: 第一次触摸时把原始值打出来, 方便判断要不要校准
        if (!_lastPressed) {
            Serial.printf("[TP] raw=(%u,%u)  calib: maxX=%u maxY=%u swap=%d mx=%d my=%d\n",
                          rawX, rawY, _rawMaxX, _rawMaxY,
                          (int)_swapXY, (int)_mirrorX, (int)_mirrorY);
        }

        uint16_t mx, my;
        _map(rawX, rawY, mx, my);
        _pt.x = mx;
        _pt.y = my;
        _lastTouchAt = now;
    }
    _pt.pressed = pressed;

    if (pressed && !_lastPressed) _justPressed  = true;
    if (!pressed && _lastPressed) _justReleased = true;
    _lastPressed = pressed;
}

uint32_t Touch::sinceLastTouch() const {
    return millis() - _lastTouchAt;
}

// ============================================================
//  坐标映射
// ============================================================
void Touch::_map(uint16_t rawX, uint16_t rawY,
                 uint16_t& outX, uint16_t& outY) const {
    // ---- 优先走四点校准 ----
    // 四点校准直接量出"左上角那个 raw"和"右下角那个 raw", 中间线性插值,
    // 所以它能同时吃掉 XY 互换、镜像、量程不对、甚至装偏几毫米这几种误差 ——
    // 这些情况靠 config.h 里那几个布尔开关是拼不出来的。
    if (_quadValid) {
        float u = (float)(_quadSwap ? rawY : rawX);
        float v = (float)(_quadSwap ? rawX : rawY);

        int32_t mx = (int32_t)lroundf(_linAX * u + _linBX);
        int32_t my = (int32_t)lroundf(_linAY * v + _linBY);

        // 屏幕整体转 180°(UI_ROTATE_180)时, 拟合结果还是"面板原生坐标",
        // 在这里统一转一次, 转完再夹边界。
        if (UI_ROTATE_180) {
            mx = SCR_W - 1 - mx;
            my = SCR_H - 1 - my;
        }

        if (mx < 0) mx = 0;
        if (mx > SCR_W - 1) mx = SCR_W - 1;
        if (my < 0) my = 0;
        if (my > SCR_H - 1) my = SCR_H - 1;

        outX = (uint16_t)mx;
        outY = (uint16_t)my;
        return;
    }

    uint16_t rx = rawX;
    uint16_t ry = rawY;

    if (_swapXY) { uint16_t t = rx; rx = ry; ry = t; }

    // 归一化: raw 量程 → 屏幕像素
    // 用 int32 避免 rx * SCR_W 溢出 (4095*240 = 982800, 超 uint16)
    int32_t xMax = _swapXY ? _rawMaxY : _rawMaxX;
    int32_t yMax = _swapXY ? _rawMaxX : _rawMaxY;
    if (xMax <= 0) xMax = 1;
    if (yMax <= 0) yMax = 1;

    int32_t mx = (int32_t)rx * SCR_W / xMax;
    int32_t my = (int32_t)ry * SCR_H / yMax;

    if (_mirrorX) mx = SCR_W - 1 - mx;
    if (_mirrorY) my = SCR_H - 1 - my;

    // 同四点校准分支: 面板竖装 180° 时整体转一次
    if (UI_ROTATE_180) {
        mx = SCR_W - 1 - mx;
        my = SCR_H - 1 - my;
    }

    if (mx < 0)      mx = 0;
    if (mx > SCR_W - 1) mx = SCR_W - 1;
    if (my < 0)      my = 0;
    if (my > SCR_H - 1) my = SCR_H - 1;

    outX = (uint16_t)mx;
    outY = (uint16_t)my;
}

void Touch::setCalib(uint16_t rawMaxX, uint16_t rawMaxY,
                     bool swapXY, bool mirrorX, bool mirrorY) {
    _rawMaxX = rawMaxX ? rawMaxX : 1;
    _rawMaxY = rawMaxY ? rawMaxY : 1;
    _swapXY  = swapXY;
    _mirrorX = mirrorX;
    _mirrorY = mirrorY;
    Serial.printf("[TP] 校准: maxX=%u maxY=%u swap=%d mx=%d my=%d\n",
                  _rawMaxX, _rawMaxY, (int)_swapXY, (int)_mirrorX, (int)_mirrorY);
}

void Touch::setCalibLinear(float ax, float bx, float ay, float by, bool swap) {
    _linAX = ax;  _linBX = bx;
    _linAY = ay;  _linBY = by;
    _quadSwap  = swap;
    _quadValid = true;
    Serial.printf("[TP] 四点拟合: x=%.4f*u%+.2f  y=%.4f*v%+.2f  swap=%d\n",
                  _linAX, _linBX, _linAY, _linBY, (int)_quadSwap);
}

void Touch::saveCalib() {
    Preferences p;
    p.begin("tpcal", false);
    p.putUShort("maxX", _rawMaxX);
    p.putUShort("maxY", _rawMaxY);
    p.putBool("swap",   _swapXY);
    p.putBool("mx",     _mirrorX);
    p.putBool("my",     _mirrorY);
    // 四点校准也一起存, 否则重上电就退回默认映射, 用户会发现
    // "刚才明明校准过, 怎么又点不准了"。
    p.putBool("qok",  _quadValid);
    p.putBool("qsw",  _quadSwap);
    p.putFloat("qax", _linAX);
    p.putFloat("qbx", _linBX);
    p.putFloat("qay", _linAY);
    p.putFloat("qby", _linBY);
    p.end();
    Serial.println("[TP] 校准参数已存 NVS");
}

void Touch::loadCalib() {
    Preferences p;
    // ⚠️ 这里必须用 false(读写) 打开。用 true(只读) 打开一个还不存在的命名空间时,
    //    NVS 会打一行红色的 `nvs_open failed: NOT_FOUND`, 首次上电必现,
    //    看着像出错了, 其实只是"从没存过校准值"。读写打开会自动建命名空间。
    p.begin("tpcal", false);
    if (!p.isKey("maxX")) { p.end(); return; }   // 没存过, 用 config.h 默认
    _rawMaxX = p.getUShort("maxX", TP_RAW_MAX_X);
    _rawMaxY = p.getUShort("maxY", TP_RAW_MAX_Y);
    _swapXY  = p.getBool("swap",   TP_SWAP_XY);
    _mirrorX = p.getBool("mx",     TP_MIRROR_X);
    _mirrorY = p.getBool("my",     TP_MIRROR_Y);
    _quadValid = p.getBool("qok", false);
    // 老固件存的是 qul/qur/qvt/qvb(把采样点当边界那套, 有系统性偏移),
    // 现在换成 qax/qbx/qay/qby 拟合系数。读到旧格式就当没校准过,
    // 免得用一套错误的参数继续算 —— 那种"校准过了但还是不准"最难查。
    if (_quadValid && !p.isKey("qax")) {
        Serial.println("[TP] NVS 里是旧版四点校准(当边界用的那套), 已忽略, 请重新校准");
        _quadValid = false;
    }
    if (_quadValid) {
        _quadSwap = p.getBool("qsw",  false);
        _linAX    = p.getFloat("qax", 1.0f);
        _linBX    = p.getFloat("qbx", 0.0f);
        _linAY    = p.getFloat("qay", 1.0f);
        _linBY    = p.getFloat("qby", 0.0f);
    }
    p.end();
    Serial.printf("[TP] 从 NVS 恢复校准: maxX=%u maxY=%u swap=%d mx=%d my=%d quad=%d\n",
                  _rawMaxX, _rawMaxY, (int)_swapXY, (int)_mirrorX, (int)_mirrorY,
                  (int)_quadValid);
}
