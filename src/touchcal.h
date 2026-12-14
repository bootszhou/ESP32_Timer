/**
 * ============================================================
 *  touchcal.h — 触摸校准页 (屏幕十字线引导, 四点校准)
 * ============================================================
 *  为什么需要:
 *    FT6336G 报的是面板原始坐标, 和屏幕像素不是一回事。不同批次/不同
 *    走线的模块会出现 XY 互换、左右镜像、量程按 320x480 上报、装偏几毫米
 *    这些问题。光靠 config.h 里的 swap/mirror 几个布尔开关, 只能碰运气撞对。
 *
 *  做法:
 *    在屏幕四个角各画一个十字线, 让用户点一下, 记下四个点各自的原始坐标,
 *    然后反算出 "屏幕左边界/右边界/上边界/下边界 分别对应哪个 raw 值",
 *    中间线性插值。这样 swap / mirror / 量程 / 偏移 一次性全部吃掉。
 *
 *  存储:
 *    NVS 命名空间 "tpcal" (与 Touch::saveCalib 共用), 键 qok/qsw/qul/qur/qvt/qvb。
 * ============================================================
 */
#pragma once

#include <stdint.h>

namespace TouchCal {

// 打开/关闭校准页
void open();
void close();
bool active();

// 绘制 (由 Ui::render 转发)
void render(bool force);

// 触摸, 返回 true 表示消费了事件
bool onTap(int16_t x, int16_t y);

}  // namespace TouchCal
