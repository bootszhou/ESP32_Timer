/**
 * ============================================================
 *  clock.cpp — NTP 校时 + NVS 持久化
 * ============================================================
 */
#include "clock.h"
#include "secrets.h"
#include "weather.h"      // 周期同步时顺路取天气
#include "wifisetting.h"  // 运行时凭据来自 NVS (屏上可改)
#include <Arduino.h>
#include <WiFi.h>
#include <Preferences.h>
#include <esp_sntp.h>

Clock clk;

static Preferences s_prefs;

// SNTP 同步完成回调用的标志。volatile: 回调可能在 lwIP 的 tcpip 线程里跑,
// 和主循环不是同一个上下文。
static volatile bool s_sntpDone = false;

// SNTP 真的收到应答时才会被调用 —— 这是唯一不会被"系统时钟本来就有值"
// 骗到的信号(见 syncNow() 里的说明)。
static void onSntpSync(struct timeval*) {
    s_sntpDone = true;
}

// NVS 键名
static const char* NVS_NS   = "clock";
static const char* NVS_EPOCH = "epoch";   // uint32: Unix 时间戳(秒)

// ==================== 内部工具 ====================

static bool epochToDateTime(time_t t, DateTime& dt) {
    if (t < 1600000000) return false;      // 明显不合理(早于2020)
    struct tm tmv;
    localtime_r(&t, &tmv);
    dt.year    = tmv.tm_year + 1900;
    dt.month   = tmv.tm_mon + 1;
    dt.day     = tmv.tm_mday;
    dt.hour    = tmv.tm_hour;
    dt.minute  = tmv.tm_min;
    dt.second  = tmv.tm_sec;
    dt.weekday = tmv.tm_wday;
    return true;
}

// ==================== Clock ====================

void Clock::begin() {
    setenv("TZ", TZ_STRING, 1);
    tzset();

    s_prefs.begin(NVS_NS, false);
    _loadFromNvs();

    // ⚠️ 把两个"上次时刻"置为当前, 否则上电第一圈 loop() 就会立刻
    //    再触发一次同步(NVS 写也会立刻发生), 和 main.cpp 的启动校时重复。
    _lastSyncAt = millis();
    _lastSaveAt = millis();

    Serial.printf("[CLK] 上电时间: %s\n", synced() ? "已校准" : "NVS 恢复");
}

void Clock::_loadFromNvs() {
    uint32_t saved = s_prefs.getUInt(NVS_EPOCH, 0);
    if (saved < 1600000000UL) {
        Serial.println("[CLK] NVS 无有效时间, 等待 NTP");
        return;
    }

    // 上次保存时刻 = saved。从那时到现在过了多久? 不知道, 只能假设
    // 若保存后是正常掉电重启, 用 saved 直接当"重启时刻"是对的近似;
    // 但如果断电放了一整天, 会偏。所以这里只作为兜底显示,NTP 一到就覆盖。
    struct timeval tv;
    tv.tv_sec  = saved;
    tv.tv_usec = 0;
    settimeofday(&tv, nullptr);

    struct tm tmv;
    localtime_r((time_t*)&tv.tv_sec, &tmv);
    Serial.printf("[CLK] 从 NVS 恢复: %04d-%02d-%02d %02d:%02d:%02d\n",
                  tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday,
                  tmv.tm_hour, tmv.tm_min, tmv.tm_sec);
    _lastSavedMin = tmv.tm_hour * 60 + tmv.tm_min;
}

void Clock::_saveToNvs(const DateTime& dt) {
    time_t t = time(nullptr);
    s_prefs.putUInt(NVS_EPOCH, (uint32_t)t);
    _lastSavedMin = dt.hour * 60 + dt.minute;
}

DateTime Clock::now() const {
    DateTime dt{};
    time_t t = time(nullptr);
    if (!epochToDateTime(t, dt)) {
        // 完全没时间: 返回 2026-01-01 00:00:00 占位, UI 上应显示 "--:--"
        dt.year = 2026; dt.month = 1; dt.day = 1;
        dt.hour = 0; dt.minute = 0; dt.second = 0; dt.weekday = 4;
    }
    return dt;
}

// 占位凭据检测: secrets.h 里还是 "YOUR_WIFI_SSID" 这种模板值时,
// 凭据不再写死: NVS 里存过就用 NVS 的, 没有才用 secrets.h 的默认值。
// 占位账号(没填)时不要去连 —— 否则每 30 分钟阻塞 15 秒, 屏幕会肉眼可见
// 地卡一下, 而且日志里会刷一串看不懂的 WiFi 错误。
static bool credsPlaceholder() {
    static bool warned = false;
    if (!WifiCfg::have()) {
        if (!warned) {
            warned = true;
            Serial.println("[CLK] ⚠️ 还没有可用的 WiFi 账号, 本次不联网");
            Serial.println("[CLK]    在功能① 长按屏幕可打开 WiFi 设置页");
        }
        return true;
    }
    return false;
}

bool Clock::wifiOn(uint32_t timeout_ms) {
    if (credsPlaceholder()) return false;
    if (WiFi.status() == WL_CONNECTED) return true;

    WiFi.mode(WIFI_STA);
    WiFi.begin(WifiCfg::ssid(), WifiCfg::password());

    uint32_t t0 = millis();
    while (WiFi.status() != WL_CONNECTED && (millis() - t0) < timeout_ms) {
        delay(100);
    }
    return WiFi.status() == WL_CONNECTED;
}

void Clock::wifiOff() {
    WiFi.disconnect(true);
    WiFi.mode(WIFI_OFF);
    delay(50);
}

bool Clock::wifiReady() const {
    return WiFi.status() == WL_CONNECTED;
}

bool Clock::syncNow() {
    Serial.println("[CLK] 开始 NTP 同步...");

    if (!wifiOn()) {
        Serial.println("[CLK] WiFi 连接失败, 跳过同步");
        wifiOff();
        return false;
    }
    Serial.printf("[CLK] WiFi 已连接, IP=%s\n", WiFi.localIP().toString().c_str());

    // ⚠️ 这里必须用 configTzTime, 不能用 configTime(0,0,...)。
    //    框架的实现(cores/esp32/esp32-hal-time.c):
    //        configTime():   sntp_init(); setTimeZone(-gmtOffset_sec, daylight);
    //        而 setTimeZone() 最后是 setenv("TZ", tz, 1); tzset();
    //    —— 它会用 "UTC0" 把 TZ 环境变量整个覆盖掉, 之前 setenv("TZ","CST-8")
    //    白设一场, 结果时间永远比北京时间慢 8 小时。
    //    configTzTime 才是"传 TZ 字符串 + 启动 SNTP"的那个版本。
    configTzTime(TZ_STRING, NTP_SERVER1, NTP_SERVER2);

    // ⚠️ 这里原来用 `time(nullptr) > 1600000000` 判断同步成功 —— 那是错的。
    //    NVS 里存着上次的时间, 上电时 settimeofday() 已经把它灌进系统时钟,
    //    所以 time() 从第一毫秒就"看起来有效", 循环立刻 break, 打印
    //    "[CLK] 同步成功" 并把**旧时间**又存回 NVS。表现为: NTP 明明通了,
    //    时间却永远停在几天前, 而且每重启一次就往未来错一次。
    //
    //    改成问 SNTP 自己的状态机也不行(试过 sntp_get_sync_status(),
    //    上电那一刻照样读到 COMPLETED), 最后改用官方的"同步回调":
    //    只有 SNTP 真的收到应答并调用回调, 才算成功。这是唯一不会被
    //    "系统时间本来就有值"骗到的信号。
    s_sntpDone = false;
    sntp_set_time_sync_notification_cb(onSntpSync);

    uint32_t t0 = millis();
    bool ok = false;
    while (millis() - t0 < 10000) {
        if (s_sntpDone) { ok = true; break; }
        delay(50);
    }

    if (ok) {
        _synced = true;
        DateTime dt = now();
        _saveToNvs(dt);
        Serial.printf("[CLK] 同步成功: %04d-%02d-%02d %02d:%02d:%02d\n",
                      dt.year, dt.month, dt.day, dt.hour, dt.minute, dt.second);
    } else {
        Serial.println("[CLK] NTP 超时");
    }
    return ok;    // 不在这里关 WiFi, 由调用方决定
}

void Clock::update(bool allowNetwork) {
    uint32_t now_ms = millis();

    // ---- 周期同步 (一次 WiFi 会话: 校时 + 天气, 然后立刻关) ----
    if (allowNetwork && (now_ms - _lastSyncAt >= NTP_SYNC_PERIOD_MS)) {
        _lastSyncAt = now_ms;

        if (wifiOn()) {
            syncNow();
            weather.fetch();     // 顺路取天气, 别为它单独再开一次 WiFi
            wifiOff();
        }
    }

    // ---- 周期写 NVS ----
    if (now_ms - _lastSaveAt >= NVS_SAVE_PERIOD_MS) {
        _lastSaveAt = now_ms;
        DateTime dt = now();
        if (dt.year > 2020) _saveToNvs(dt);
    }
}

// ==================== 格式化 ====================
void Clock::fmtHM(const DateTime& dt, char* out) {
    sprintf(out, "%02u:%02u", dt.hour, dt.minute);
}

void Clock::fmtHMS(const DateTime& dt, char* out) {
    sprintf(out, "%02u:%02u:%02u", dt.hour, dt.minute, dt.second);
}

const char* Clock::weekdayName(uint8_t wd) {
    static const char* names[] = {"周日", "周一", "周二", "周三", "周四", "周五", "周六"};
    return (wd < 7) ? names[wd] : "???";
}
