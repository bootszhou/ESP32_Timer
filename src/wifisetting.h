/**
 * ============================================================
 *  wifisetting.h — 屏上输入 WiFi 名称/密码
 * ============================================================
 *  为什么需要这个:
 *    原来 WiFi 账号写死在 include/secrets.h 里, 改一次就得重新编译+烧录,
 *    设备一旦装进外壳(或者不在电脑边上)就彻底没法改密码了。
 *    本项目屏幕带电容触摸, 所以直接做了个屏上软键盘。
 *
 *  存储:
 *    NVS 命名空间 "wifi", 键 "ssid" / "pwd"。
 *    有 NVS 值就优先用它, 没有才回落到 secrets.h 的编译期默认值。
 * ============================================================
 */
#pragma once

#include <stdint.h>

namespace WifiCfg {

// 上电调用一次: 从 NVS 读, 读不到则用 secrets.h 的默认值
void begin();

// 当前生效的凭据
const char* ssid();
const char* password();

// 是否已经有一组"看起来能用"的凭据 (非空且不是占位符)
bool have();

// 打开/关闭设置页
void open();
void close();

// 设置页是否处于打开状态
bool active();

// 绘制设置页 (由 Ui::render 转发)
void render(bool force);

// 触摸处理, 返回 true 表示消费了事件
bool onTap(int16_t x, int16_t y);

// ---- 给 App 用 ----
// 用户在设置页按了"保存": 已经写进 NVS, 需要上层重新连一次网
bool takePendingSync();

// 手工设置(调试台/串口用)
void setCredentials(const char* ssid, const char* pwd);

}  // namespace WifiCfg
