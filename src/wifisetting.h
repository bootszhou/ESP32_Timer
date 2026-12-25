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
 *    NVS 命名空间 "wifi" 里存一个"最近保存的 WiFi 列表":
 *      "n"        列表长度 (0..WIFI_MAX_SAVED)
 *      "ssid0..4" / "pwd0..4"  下标 0 = 最近保存(优先), 依次向后
 *    "ssid"/"pwd" 仍同步写成列表第 0 项 (兼容旧固件/串口 \? 显示)。
 *    从来没写过 NVS 时回落 secrets.h 的编译期默认值;
 *    用 forgetAll() 清空后 "n"=0, 重启也不会再回落默认值。
 *    每次联网前 Clock::wifiOn() 会扫描热点, 按信号强度优先挑列表中在场的网络。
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

// ---- 已保存的多个网络 (下标 0 = 最近保存, 优先) ----
uint8_t     savedCount();
const char* savedSsid(uint8_t idx);
const char* savedPassword(uint8_t idx);
// 清除全部已保存网络 (只清 wifi 命名空间, 不影响其它设置)
void forgetAll();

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

// 保存/更新一组凭据: 已存在则更新密码并移到列表最前, 不存在则插到最前,
// 超出 WIFI_MAX_SAVED 时淘汰最后一项; 同时写 NVS 并置 pending。
// pwd == nullptr: 该 SSID 已保存则沿用其旧密码, 否则沿用当前(列表第 0 项)密码。
void setCredentials(const char* ssid, const char* pwd);

}  // namespace WifiCfg
