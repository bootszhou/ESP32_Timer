/**
 * ============================================================
 *  buzzer.h — 提示音接口 (签名不变, 实现已改走 I2S 功放)
 * ============================================================
 *  历史: 原来驱动 GPIO11 上的无源蜂鸣器 (LEDC 方波, 2.73kHz)。
 *  现在蜂鸣器已拆除, 这层的所有调用都转给 MAX98357A 功放播放,
 *  所以 app.cpp / touchcal.cpp 一行都不用改。
 *
 *  音色: 上升三音 C6-E6-G6 循环 (见 audio.cpp 的 kAlarmHz/kAlarmMs),
 *        按键反馈是 40ms 的短促音节。
 *
 *  用法 (与原来完全一致):
 *    Buzzer::begin()        初始化 (内部调 Audio::begin)
 *    Buzzer::on()           开始响, 一直响到 off()
 *    Buzzer::off()          立刻停
 *    Buzzer::beep(80)       短促一声 (按键反馈)
 *    Buzzer::update()       ⚠️ 已废弃为空操作, 闹铃由 Audio::update() 推进
 *    Buzzer::setVolume(0-100)
 * ============================================================
 */
#pragma once

#include <stdint.h>
#include "config.h"

namespace Buzzer {

void begin();

// 持续鸣响 (用 on/off 包住一段自己的逻辑)
void on();
void off();

// 打开一个定时自动关闭的短响
void beep(uint16_t ms);

// 兼容保留: 现在什么都不做 (闹铃在 Audio::update() 里推进)
void update();

bool isOn();

// 响度 0-100 (功放音量)
void setVolume(uint8_t percent);

}  // namespace Buzzer
