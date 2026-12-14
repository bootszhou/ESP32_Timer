/**
 * ============================================================
 *  battery.h — 电池电量估算 (软件模型, 无采样硬件)
 * ============================================================
 *  供电链路: 9V 锂电池 → DC2.1 → 扩展板 buck(0.9) → 5V 轨
 *  硬件没有电量检测通道, 所以按"状态功耗模型 + 时间累加"估算:
 *     usedMWh += (5V功率 / buck效率) × dt
 *  负载状态: 背光占空比 (display.backlightDuty())、WiFi 连接、
 *            功放放音 (Audio::alarmActive() + Audio::volume())。
 *  NVS 掉电保存; 无充电检测 → 充满电池后调用 markFull() 归零。
 * ============================================================
 */
#pragma once
#include <stdint.h>

namespace Battery {

void begin();                  // setup(): 读 NVS 累计, 打印当前百分比
void update(uint32_t nowMs);   // loop(): 每帧调用, 内部 1Hz 累计 + 定时存 NVS
void save();                   // 立即写 NVS

uint8_t  percent();            // 0..100
uint32_t usedMWh();            // 已用能量 (mWh)
uint32_t remainMin();          // 按当前功耗估算剩余分钟 (0 = 空/无效)
void markFull();               // 充满后归零 (串口 'J')

// 由主循环告知当前负载
void setLoad(bool wifiOn, bool audioOn, uint8_t backlightDuty, uint8_t volume);

}  // namespace Battery
