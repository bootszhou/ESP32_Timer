/**
 * ============================================================
 *  weather.cpp — Open-Meteo 实现 (UI 重设计版)
 * ============================================================
 *  接口: https://api.open-meteo.com/v1/forecast
 *        ?latitude=..&longitude=..
 *        &current=temperature_2m,relative_humidity_2m,weather_code
 *        &daily=weather_code,temperature_2m_max
 *        &forecast_days=3&timezone=Asia%2FShanghai
 *  免费, 无需 API Key, 无水印
 *
 *  一次请求同时拿到:
 *    - current: 当前温度 / 湿度 / 天气码  -> 时钟页底部两条数据条
 *    - daily  : 今天/明天/后天 天气码+最高温 -> 时钟页顶部三列天气卡
 *  失败时保留上一次的 _d, 界面不至于突然全空。
 * ============================================================
 */
#include "weather.h"
#include "config.h"
#include "clock.h"
#include <Arduino.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>

Weather weather;

bool Weather::fetch() {
    if (!clk.wifiReady()) {
        Serial.println("[WEA] WiFi 未连接, 跳过(调用方需先 clk.wifiOn())");
        return false;
    }

    String url = "http://api.open-meteo.com/v1/forecast?latitude=";
    url += WEATHER_LAT;
    url += "&longitude=";
    url += WEATHER_LON;
    url += "&current=temperature_2m,relative_humidity_2m,weather_code";
    url += "&daily=weather_code,temperature_2m_max";
    url += "&forecast_days=3&timezone=";
    url += WEATHER_TZ;

    HTTPClient http;
    // 8000ms 实测会偶发 read Timeout(日志 error(-11)) —— open-meteo 走
    // HTTPS 握手 + DNS 首次解析就可能吃掉 3-5 秒。放到 20 秒:
    // 这个调用只在 MODE_CLOCK 且静置 >5s 时才发生(见 app.cpp 的 allowNet),
    // 慢一点不会卡住倒计时; 而失败一次就要等 30 分钟下一轮, 宁可多等也要成功。
    http.setTimeout(20000);
    if (!http.begin(url)) {
        Serial.println("[WEA] http.begin 失败");
        return false;
    }
    http.addHeader("User-Agent", "ESP32-Timer/1.0");

    int code = http.GET();
    if (code != HTTP_CODE_OK) {
        Serial.printf("[WEA] HTTP %d\n", code);
        http.end();
        return false;
    }

    String payload = http.getString();
    http.end();

    // current + 3 天 daily 数组, 512 不够了。本地库是 ArduinoJson 6.21.3,
    // 用 v6 的 StaticJsonDocument<N>; 4096 留出余量(实测报文 1~2KB)。
    StaticJsonDocument<4096> doc;
    DeserializationError err = deserializeJson(doc, payload);
    if (err) {
        Serial.printf("[WEA] JSON 解析失败: %s\n", err.c_str());
        return false;
    }

    JsonObject cur = doc["current"];
    if (cur.isNull()) {
        Serial.println("[WEA] 无 current 字段");
        return false;
    }

    _d.tempC     = cur["temperature_2m"]        | 0.0f;
    _d.humidity  = (uint8_t)(cur["relative_humidity_2m"] | 0);
    _d.code      = cur["weather_code"]          | 0;
    _d.valid     = true;
    _d.fetchedAt = millis();

    // daily 三个数组: 下标 0=今天 1=明天 2=后天
    JsonArray dcodes = doc["daily"]["weather_code"];
    JsonArray dtmax  = doc["daily"]["temperature_2m_max"];
    for (uint8_t i = 0; i < 3; i++) {
        if (dcodes.isNull() || dtmax.isNull() || i >= dcodes.size() || i >= dtmax.size()) {
            _d.days[i].valid = false;
            continue;
        }
        _d.days[i].code  = (uint8_t)(dcodes[i] | 0);
        _d.days[i].tMax  = dtmax[i] | 0.0f;
        _d.days[i].valid = true;
    }

    Serial.printf("[WEA] %.1fC, %u%%, code=%u (%s) | 3d:",
                  _d.tempC, _d.humidity, _d.code, label(_d.code));
    for (uint8_t i = 0; i < 3; i++) {
        Serial.printf(" [%u]code=%u/%.0f", i, _d.days[i].code, _d.days[i].tMax);
    }
    Serial.println();
    return true;
}

const char* Weather::label(uint8_t code) {
    // WMO Weather interpretation codes
    if (code == 0)                    return "Clear";
    if (code <= 2)                    return "Partly";
    if (code == 3)                    return "Overcast";
    if (code == 45 || code == 48)     return "Fog";
    if (code >= 51 && code <= 57)     return "Drizzle";
    if (code >= 61 && code <= 67)     return "Rain";
    if (code >= 71 && code <= 77)     return "Snow";
    if (code >= 80 && code <= 82)     return "Showers";
    if (code == 85 || code == 86)     return "Snow Showers";
    if (code >= 95)                   return "Thunder";
    return "N/A";
}
