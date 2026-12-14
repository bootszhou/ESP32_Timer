/**
 * ============================================================
 *  weather.h — Open-Meteo 天气 (免 API Key)
 * ============================================================
 *  UI 重设计后需要的数据:
 *    - 当前: 温度 / 湿度 / 天气码 (底部两条数据条 + 图标)
 *    - 三天预报: 今天/明天/后天 的天气码 + 最高温 (顶部三列)
 * ============================================================
 */
#pragma once

#include <stdint.h>

struct DayForecast {
    uint8_t code      = 0;      // WMO weather code
    float   tMax      = 0;      // 当天最高温 °C
    bool    valid     = false;
};

struct WeatherData {
    bool   valid       = false;
    float  tempC       = 0;      // 当前温度
    uint8_t humidity   = 0;      // 当前相对湿度 0..100
    uint8_t code       = 0;      // 当前 WMO weather code
    uint32_t fetchedAt = 0;      // millis, 给 UI 做脏区比对用
    DayForecast days[3];         // [0]今天 [1]明天 [2]后天
};

class Weather {
public:
    // 阻塞式拉取一次 (约 2-6 秒), 失败保留旧数据
    bool fetch();

    const WeatherData& data() const { return _d; }

    // WMO code -> 简短英文标签 (仅用于串口日志; 屏上用中文 + 矢量图标)
    static const char* label(uint8_t code);

private:
    WeatherData _d;
};

extern Weather weather;
