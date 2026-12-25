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
 *  注: 电池包自带充电管理, 充电电流不经过 INA219 分流电阻,
 *      所以"充满"只能人工确认后按 J 归零, 固件无法自动检测。
 *      百分比 = 100 - 已用/满容量; 满容量默认 BAT_CAPACITY_MWH,
 *      可用串口 'K' 按一次完整放电实测值标定 (写 NVS 的 "cap")。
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
uint32_t capacityMWh();        // 用于百分比的满容量 (mWh): 标定值或 BAT_CAPACITY_MWH
uint32_t remainMin();          // 按当前功耗估算剩余分钟 (0 = 空/无效)
void markFull();               // 充满后归零 (串口 'J')
void setCapacityMWh(uint32_t mwh);  // 写入实测满容量 (串口 'K' 用, 存 NVS)

// 由主循环告知当前负载
void setLoad(bool wifiOn, bool audioOn, uint8_t backlightDuty, uint8_t volume);

// 实测接口 (仅 hasSensor() 为 true 时有效)
bool  hasSensor();
float volts();                 // 电池电压 V
float amps();                  // 电池电流 A
float watts();                 // 功率 W
bool  charging();              // 正在给电池充电 (INA219 读到反向电流)

}  // namespace Battery
