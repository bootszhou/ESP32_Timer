/**
 * ============================================================
 *  audio.h — I2S 音频 (MAX98357A 功放 / INMP441 麦克风)
 * ============================================================
 *  硬件:
 *    功放  MAX98357AETE  I2S0  12=DIN 13=BCLK 14=LRC   5V 供电
 *    麦克风 INMP441       I2S1  42=SCK  1=WS   2=SD     3.3V 供电
 *
 *  ⚠️ arduino-esp32 2.0.x 的旧 I2S 驱动不支持"全双工",
 *     所以功放和麦克风必须用两个独立控制器 (I2S0 / I2S1),
 *     BCLK / LRCLK 绝对不能并联共用。
 * ============================================================
 */
#pragma once
#include <Arduino.h>

namespace Audio {

// ---- 初始化 ----
// 会安装 I2S0(TX) 并把时钟跑起来; 之后即使不播放,DMA 也会持续输出静音,
// 保证功放始终拿到有效 BCLK/LRC —— 这是"SD 拉高但没时钟 → 输出直流 → 0.9A"
// 那个坑的根治办法。
bool begin();
bool isReady();                 // 功放通道是否就绪
bool micBegin();                // 麦克风通道 (按需调用, 占 I2S1)
bool micReady();

// ---- 音量 / 输出 ----
void setVolume(uint8_t percent);   // 0-100, 默认 AUDIO_VOLUME_DEFAULT
uint8_t volume();

// 单音 (阻塞), ms 毫秒。hz=0 时输出静音
void playTone(uint16_t hz, uint16_t ms);

// 扫频 (阻塞), 从 hz1 匀速滑到 hz2, 用于验证频响
void sweep(uint16_t hz1, uint16_t hz2, uint16_t ms);

// 写一段单声道 PCM16 (0-32767), 内部复制成双声道
size_t writePcm16(const int16_t* mono, size_t frames);

// 写静音, 保持时钟 (空闲时也可不管, DMA 会自动补零)
void silence(uint16_t ms);

// ---- 闹铃 (替代蜂鸣器) ----
// 播放 "铃声小样/铃声6_机械闹铃.wav" 的原始采样 (src/ringtone_data.h 内嵌,
// 44.1kHz 单声道, 2.00s 一遍, 连续无缝循环: 环形合成, 循环点无淡入淡出)。
// 起播第一遍开头 5ms 淡入; 停播由 alarmOff() 做 10ms 淡出。
// 音量: setAlarmVolume() 0-100, 默认 AUDIO_ALARM_VOLUME=100 (数字满幅, 峰值 32000/32767)。
// 非阻塞: 起响后由 update() 在主循环里一点点喂给 DMA, 不会卡住 UI/触摸。
// ms = 0 表示一直响, 直到 alarmOff()。
void alarmOn(uint32_t ms = 0);
void alarmOff();
bool alarmActive();
void setAlarmVolume(uint8_t percent);
void blip(uint16_t ms);        // 短促提示音(按键反馈), 非阻塞
void update();                 // ⚠️ 主循环里必须每次调用

// ---- 麦克风 ----
// 读一帧 16bit 单声道样本 (内部按 32bit slot 读取并右移)
// channel: 0=左 1=右  INMP441 的 L/R 接 GND 时数据在左声道
size_t micRead(int16_t* out, size_t maxFrames, uint8_t channel = 0);
void   micSetChannel(uint8_t ch);
int    micRms(uint16_t ms = 200, uint8_t channel = 0);   // 粗略电平, 调试用

}  // namespace Audio
