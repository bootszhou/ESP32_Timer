/**
 * ============================================================
 *  clock.h — 时间管理 (NTP + NVS 持久化)
 * ============================================================
 *  设计要点:
 *    - 无需 RTC 芯片, 用 ESP32 内部 RTC + NTP 校时
 *    - 断电前把时间写 NVS, 上电先恢复(误差可接受), 再等 WiFi 校准
 *    - WiFi 用完立刻关掉, 省电
 * ============================================================
 */
#pragma once

#include <stdint.h>
#include <time.h>
#include "config.h"

struct DateTime {
    uint16_t year;     // 2026
    uint8_t  month;    // 1-12
    uint8_t  day;      // 1-31
    uint8_t  hour;     // 0-23
    uint8_t  minute;   // 0-59
    uint8_t  second;   // 0-59
    uint8_t  weekday;  // 0=周日 ... 6=周六
};

class Clock {
public:
    void begin();

    // 主循环调用: 处理 NTP 同步周期、NVS 保存周期
    // ⚠️ 网络同步是**阻塞**的 (连 WiFi 最长 15s + 等 NTP 10s + 天气 HTTP 数秒)。
    //    allowNetwork=false 时只做 NVS 落盘, 跳过网络 —— 倒计时/响铃期间
    //    绝不能卡在这里, 否则界面冻结、蜂鸣器停不下来。
    void update(bool allowNetwork = true);

    // 获取当前时间 (总是返回有效结构, 未校时则从 NVS 恢复值推算)
    DateTime now() const;

    // 时间是否已经由 NTP 校准过
    bool synced() const { return _synced; }

    // 手动触发一次同步 (会阻塞, 最长 WIFI_CONNECT_TIMEOUT + 10s)
    bool syncNow();

    // ---- WiFi 会话管理 (给天气模块复用, 避免重复连) ----
    // 需要 WiFi 的模块先 wifiOn(), 用完必须 wifiOff() —— 这是省电铁律
    bool wifiOn(uint32_t timeout_ms = WIFI_CONNECT_TIMEOUT_MS);
    void wifiOff();
    bool wifiReady() const;

    // 格式化 "HH:MM" / "HH:MM:SS"
    static void fmtHM(const DateTime& dt, char* out);
    static void fmtHMS(const DateTime& dt, char* out);
    static const char* weekdayName(uint8_t wd);

private:
    bool     _synced       = false;
    uint32_t _lastSyncAt   = 0;     // millis
    uint32_t _lastSaveAt   = 0;
    bool     _wifiInited   = false;
    int32_t  _lastSavedMin = -1;    // 上次存 NVS 时的分钟数(避免重复写)

    void _loadFromNvs();
    void _saveToNvs(const DateTime& dt);
};

extern Clock clk;
