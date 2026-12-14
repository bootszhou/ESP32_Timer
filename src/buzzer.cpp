/**
 * ============================================================
 *  buzzer.cpp — 提示音适配层 (蜂鸣器已拆除, 改由 I2S 功放发声)
 * ============================================================
 *  这里只做转发, 保持 app.cpp / touchcal.cpp 原有的调用不变:
 *    on()      → Audio::alarmOn(0)    循环闹铃, 直到 off()
 *    off()     → Audio::alarmOff()
 *    beep(ms)  → Audio::blip(ms)      单音节短提示
 *    update()  → 空操作 (闹铃由 Audio::update() 在主循环推进)
 *
 *  ⚠️ 为什么不在这里调 Audio::update():
 *     主循环里只能有一处"喂 DMA"的地方, 否则两次调用会互相抢通道。
 *     main.cpp 的 loop() 里已经统一调用 Audio::update()。
 * ============================================================
 */
#include "buzzer.h"
#include "audio.h"
#include <Arduino.h>

namespace Buzzer {

void begin() {
    // 功放可能已经在 main.cpp 里初始化过, Audio::begin() 是幂等的
    if (!Audio::begin()) {
        Serial.println("[BUZ] 功放未就绪, 提示音不可用");
    }
}

void on() {
    Audio::alarmOn(0);          // 0 = 一直响
}

void off() {
    Audio::alarmOff();
}

void beep(uint16_t ms) {
    Audio::blip(ms);
}

void update() {
    // 空操作 —— 闹铃推进统一放在 main.cpp 的 loop() 里
}

bool isOn() {
    return Audio::alarmActive();
}

void setVolume(uint8_t percent) {
    Audio::setAlarmVolume(percent);
}

}  // namespace Buzzer
