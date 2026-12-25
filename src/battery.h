/**
 * ============================================================
 *  battery.h — 电池电量 (INA219 实测优先, 无传感器时功耗模型)
 * ============================================================
 *  有 INA219 (ina219.h): 直接测电池侧 V/I, 放电时 usedMWh += V×I×dt,
 *  充电时 (电流反向) usedMWh -= V×I×dt, 电量百分比会随充电回升。
 *  没有 INA219: 按状态功耗模型估算 (旧方案):
 *     usedMWh += (5V功率 / buck效率) × dt
 *  两种模式都基于同一"已用能量"累计 + NVS 掉电保存;
 *  充满电池后可调用 markFull() 归零 (串口 'J')。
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

// 实测接口 (仅 hasSensor() 为 true 时有效)
bool  hasSensor();
float volts();                 // 电池电压 V
float amps();                  // 电池电流 A
float watts();                 // 功率 W
bool  charging();              // 正在给电池充电 (INA219 读到反向电流)

}  // namespace Battery
