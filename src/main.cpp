/**
 * ============================================================
 *  main.cpp — 入口
 * ============================================================
 *  ESP32-S3 三合一翻转定时闹钟
 *
 *  硬件:
 *    MCU  ESP32-S3 N16R8 (16MB Flash + 8MB Octal PSRAM)
 *    屏   lcdwiki MSP2834 2.8" IPS 240x320, ILI9341, SPI, 带 FT6336G 触摸
 *    IMU  QMI8658A (I2C 0x6A)
 *    蜂鸣器 无源, LEDC 驱动
 *
 *  构建: pio run -e esp32s3
 *  烧录: pio run -e esp32s3 -t upload
 *  串口: pio device monitor -b 115200
 * ============================================================
 */
#include <Arduino.h>
#include <Wire.h>
#include "config.h"
#include "display.h"
#include "touch.h"
#include "imu.h"
#include "clock.h"
#include "weather.h"
#include "buzzer.h"
#include "audio.h"
#include <WiFi.h>
#include "battery.h"
#include "ui.h"
#include "app.h"
#include "debug.h"
#include "wifisetting.h"

// 启动自检: 开了能第一时间看到哪一步挂了
static void selfTest() {
    Serial.println();
    Serial.println("========================================");
    Serial.println("  ESP32-S3 三合一翻转定时闹钟");
    Serial.println("========================================");
    Serial.printf("  Flash: %u MB  PSRAM: %u MB\n",
                  ESP.getFlashChipSize() / (1024 * 1024),
                  ESP.getPsramSize() / (1024 * 1024));
    Serial.printf("  可用堆: %u KB\n", ESP.getFreeHeap() / 1024);
}

void setup() {
    Serial.begin(115200);
    delay(300);       // 等 USB CDC 枚举完, 否则前几行日志会丢

    selfTest();

    // ---- I2C 总线 (触摸 + IMU 共用) ----
    Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL, I2C_FREQ);
    Serial.printf("[I2C] SDA=%d SCL=%d @%uHz\n", PIN_I2C_SDA, PIN_I2C_SCL, I2C_FREQ);

    // ---- 蜂鸣器 (最先初始化, 万一别处挂了能报警) ----
    Buzzer::begin();

    // ---- 音频功放 (I2S0) ----
    // 尽早启动: 驱动一装上就开始输出 BCLK/LRC, 功放才不会处于
    // "SD 拉高但没时钟" 的直流状态 (那种状态 4Ω 喇叭上会跑到 0.9A)。
    if (!Audio::begin()) {
        Serial.println("[WARN] I2S 功放未就绪, 声音功能不可用");
    }
#if AUDIO_BOOT_CHIME
    Audio::playTone(1000, 80);
#endif

    // ---- 屏幕 ----
    if (!display.begin()) {
        Serial.println("[FATAL] 屏幕初始化失败");
    }
    // ⚠️ 这里必须用 backlight() 直接给亮度, 不能用 backlightFadeTo()。
    //    渐变是靠主循环里的 display.update() 一帧帧推进的, 而 setup() 是
    //    阻塞的、loop() 还没开始跑 —— 用了 fade 的话 _duty 会一直停在 0,
    //    后面那次 WiFi 会话最长 33 秒黑屏, 用户以为板子没启动。
    display.backlight(BL_BRIGHT_DEFAULT);

    // ---- UI ----
    ui.begin();

    // ---- 触摸 ----
    if (!touch.begin()) {
        Serial.println("[WARN] 触摸未就绪, 继续运行(仅显示)");
    }

    // ---- IMU ----
    if (!imu.begin()) {
        Serial.println("[WARN] IMU 未就绪, 功能② 不可用");
    }

    // ---- 时钟 (会尝试连 WiFi 校时, 阻塞几秒) ----
    WifiCfg::begin();     // 先读凭据(NVS 优先, 没有才用 secrets.h), clk 要用
    clk.begin();

    // ---- 应用状态机 ----
    app.begin();

    // 先把第一帧画出来再联网。
    // ⚠️ 下面那次 WiFi 会话最坏要 15s(连 AP) + 10s(等 NTP) + 8s(天气) ≈ 33 秒,
    //    期间 setup() 是阻塞的, 主循环还没跑起来。若不留这一行,
    //    用户上电后会看到一块"亮着但全黑"的屏, 以为板子死了。
    ui.render(true);

    // ---- 首次校时 + 天气 ----
    // 一次 WiFi 会话里干完两件事, 然后立刻关掉 (省电铁律)
    if (clk.wifiOn()) {
        clk.syncNow();
        weather.fetch();
        clk.wifiOff();
    } else {
        Serial.println("[BOOT] WiFi 未连上, 本次不校时/不取天气 (先用 NVS 里的旧时间)");
    }

    Serial.println("========================================");
    Serial.println("  启动完成");
    Serial.println("========================================");
    Serial.println();

    // 联网期间屏幕可能因为"用户没碰"以外的原因被 _updateIdleDim 之外的东西
    // 动过, 这里统一恢复一次并整屏重画。
    display.backlight(BL_BRIGHT_DEFAULT);
    ui.wakeFull();
    app.poke();          // 别让开机这段时间马上被算作"静置 30 秒"

    // ---- 调试台 (实机调试期必开, 量产可注释掉这一行) ----
    Dbg::begin();

    // ---- 电量估算 (读 NVS 累计, 打印当前百分比) ----
    Battery::begin();
}

void loop() {
    // 所有逻辑都在 App 里, 这里只做转发
    app.update();

    // 闹铃喂数据 (非阻塞, 每次只补到 DMA 满为止)
    Audio::update();

    // 电量估算: 喂当前负载, 内部 1Hz 累计 + 分钟级存 NVS
    Battery::setLoad(WiFi.status() == WL_CONNECTED, Audio::alarmActive(),
                     display.backlightDuty(), Audio::volume());
    Battery::update(millis());

    // 串口调试台 (非阻塞)
    Dbg::update();

    // 给看门狗一点喘息
    delay(1);
}
