/**
 * ============================================================
 *  audio.cpp — I2S 音频实现 (arduino-esp32 2.0.x / IDF 4.4 旧驱动)
 * ============================================================
 *  设计要点:
 *   1) 功放 (I2S0 TX) 一上电就装上驱动并持续输出, 不让 BCLK/LRC 停摆。
 *      MAX98357A 在 SD=高 但拿不到时钟时, 输出级可能卡在固定电平,
 *      BTL 两端产生直流 → 4Ω 喇叭上就是 ~0.9A 的异常电流。
 *   2) 单声道样本复制成 L/R 双声道写出:
 *      SD=高 选左声道 / SD=1.4V 选右声道 / 都能出声, 不必纠结。
 *   3) 麦克风 (I2S1 RX) 用 32bit slot 读, INMP441 的 24bit 数据左对齐,
 *      右移 16 位就是 16bit PCM。
 * ============================================================
 */
#include "audio.h"
#include "config.h"

#include <Arduino.h>
#include <driver/i2s.h>
#include <math.h>

namespace Audio {

// ---------------- 内部状态 ----------------
static bool     s_txReady = false;
static bool     s_rxReady = false;
static uint8_t  s_volume  = AUDIO_VOLUME_DEFAULT;
static uint8_t  s_micCh   = 0;          // 0=左 1=右

static const int CHUNK_FRAMES = 512;    // 每次 DMA 写入的帧数

// 双声道写缓冲 (512 帧 × 2 声道)
static int16_t  s_txBuf[CHUNK_FRAMES * 2];

// 麦克风读缓冲 (256 帧 × 2 声道, 32bit)
static int32_t  s_rxBuf[256 * 2];

// ---------------- 工具 ----------------
static inline int32_t gainFromVolume() {
    // 满幅 32767 的 70%, 给功放留点余量, 避免 5V 供电时削顶
    return (int32_t)(32767.0f * 0.70f * (s_volume / 100.0f));
}

static bool writeFrames(const int16_t* stereo, size_t frames) {
    if (!s_txReady) return false;
    size_t off = 0;
    while (off < frames) {
        size_t written = 0;
        esp_err_t err = i2s_write(I2S_NUM_0,
                                  stereo + off * 2,
                                  (frames - off) * 2 * sizeof(int16_t),
                                  &written,
                                  pdMS_TO_TICKS(500));
        if (err != ESP_OK) {
            Serial.printf("[AUD] i2s_write 失败: %d\n", (int)err);
            return false;
        }
        if (written == 0) return false;
        off += written / (2 * sizeof(int16_t));
    }
    return true;
}

// ---------------- 初始化 ----------------
bool begin() {
    if (s_txReady) return true;

    i2s_config_t cfg = {};
    cfg.mode                 = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_TX);
    cfg.sample_rate          = AUDIO_TX_RATE;
    cfg.bits_per_sample      = I2S_BITS_PER_SAMPLE_16BIT;
    cfg.channel_format       = I2S_CHANNEL_FMT_RIGHT_LEFT;   // 立体声, 两声道都填
    cfg.communication_format = (i2s_comm_format_t)(I2S_COMM_FORMAT_I2S |
                                                   I2S_COMM_FORMAT_I2S_MSB);
    cfg.intr_alloc_flags     = ESP_INTR_FLAG_LEVEL1;
    cfg.dma_buf_count        = 8;
    cfg.dma_buf_len          = 256;
    cfg.use_apll             = false;
    cfg.tx_desc_auto_clear   = true;    // 欠载时自动补 0 → 不会重复旧样本
    cfg.fixed_mclk           = 0;
    cfg.mclk_multiple        = I2S_MCLK_MULTIPLE_DEFAULT;

    esp_err_t err = i2s_driver_install(I2S_NUM_0, &cfg, 0, nullptr);
    if (err != ESP_OK) {
        Serial.printf("[AUD] I2S0 安装失败: %d\n", (int)err);
        return false;
    }

    i2s_pin_config_t pins = {};
    pins.mck_io_num   = I2S_PIN_NO_CHANGE;
    pins.bck_io_num   = PIN_I2S_OUT_BCLK;
    pins.ws_io_num    = PIN_I2S_OUT_LRC;
    pins.data_out_num = PIN_I2S_OUT_DIN;
    pins.data_in_num  = I2S_PIN_NO_CHANGE;

    err = i2s_set_pin(I2S_NUM_0, &pins);
    if (err != ESP_OK) {
        Serial.printf("[AUD] I2S0 引脚设置失败: %d\n", (int)err);
        i2s_driver_uninstall(I2S_NUM_0);
        return false;
    }

    i2s_zero_dma_buffer(I2S_NUM_0);
    s_txReady = true;
    Serial.printf("[AUD] I2S0 TX 就绪: DIN=%d BCLK=%d LRC=%d @%dHz vol=%u%%\n",
                  PIN_I2S_OUT_DIN, PIN_I2S_OUT_BCLK, PIN_I2S_OUT_LRC,
                  AUDIO_TX_RATE, (unsigned)s_volume);
    return true;
}

bool isReady() { return s_txReady; }

bool micBegin() {
    if (s_rxReady) return true;

    i2s_config_t cfg = {};
    cfg.mode                 = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_RX);
    cfg.sample_rate          = AUDIO_RX_RATE;
    cfg.bits_per_sample      = I2S_BITS_PER_SAMPLE_32BIT;    // INMP441 = 24bit 左对齐
    cfg.channel_format       = I2S_CHANNEL_FMT_RIGHT_LEFT;
    cfg.communication_format = (i2s_comm_format_t)(I2S_COMM_FORMAT_I2S |
                                                   I2S_COMM_FORMAT_I2S_MSB);
    cfg.intr_alloc_flags     = ESP_INTR_FLAG_LEVEL1;
    cfg.dma_buf_count        = 8;
    cfg.dma_buf_len          = 256;
    cfg.use_apll             = false;
    cfg.tx_desc_auto_clear   = false;
    cfg.fixed_mclk           = 0;
    cfg.mclk_multiple        = I2S_MCLK_MULTIPLE_DEFAULT;

    esp_err_t err = i2s_driver_install(I2S_NUM_1, &cfg, 0, nullptr);
    if (err != ESP_OK) {
        Serial.printf("[AUD] I2S1 安装失败: %d\n", (int)err);
        return false;
    }

    i2s_pin_config_t pins = {};
    pins.mck_io_num   = I2S_PIN_NO_CHANGE;
    pins.bck_io_num   = PIN_I2S_IN_SCK;
    pins.ws_io_num    = PIN_I2S_IN_WS;
    pins.data_out_num = I2S_PIN_NO_CHANGE;
    pins.data_in_num  = PIN_I2S_IN_SD;

    err = i2s_set_pin(I2S_NUM_1, &pins);
    if (err != ESP_OK) {
        Serial.printf("[AUD] I2S1 引脚设置失败: %d\n", (int)err);
        i2s_driver_uninstall(I2S_NUM_1);
        return false;
    }

    i2s_zero_dma_buffer(I2S_NUM_1);
    s_rxReady = true;
    Serial.printf("[AUD] I2S1 RX 就绪: SCK=%d WS=%d SD=%d @%dHz\n",
                  PIN_I2S_IN_SCK, PIN_I2S_IN_WS, PIN_I2S_IN_SD, AUDIO_RX_RATE);
    return true;
}

bool micReady() { return s_rxReady; }

// ---------------- 音量 ----------------
void setVolume(uint8_t percent) {
    s_volume = (percent > 100) ? 100 : percent;
}

uint8_t volume() { return s_volume; }

// ---------------- 单音 ----------------
void playTone(uint16_t hz, uint16_t ms) {
    if (!s_txReady) return;

    int32_t amp = gainFromVolume();
    const float twoPi = 6.28318530718f;
    float step = (hz > 0) ? (twoPi * (float)hz / (float)AUDIO_TX_RATE) : 0.0f;
    float phase = 0.0f;

    size_t total = (size_t)ms * AUDIO_TX_RATE / 1000;
    size_t fade  = (size_t)AUDIO_TX_RATE * 8 / 1000;   // 8ms 淡入淡出, 防爆音
    size_t done  = 0;

    while (done < total) {
        size_t n = total - done;
        if (n > (size_t)CHUNK_FRAMES) n = CHUNK_FRAMES;

        for (size_t i = 0; i < n; i++) {
            float g = 1.0f;
            size_t idx = done + i;
            if (idx < fade)               g = (float)idx / (float)fade;
            else if (idx + fade > total)  g = (float)(total - idx) / (float)fade;

            int16_t v = 0;
            if (hz > 0) {
                v = (int16_t)(amp * g * sinf(phase));
                phase += step;
                if (phase >= twoPi) phase -= twoPi;
            }
            s_txBuf[i * 2 + 0] = v;   // L
            s_txBuf[i * 2 + 1] = v;   // R
        }

        if (!writeFrames(s_txBuf, n)) break;
        done += n;
    }

    // 尾巴补一小段静音, 避免下一次播放接在残响上
    silence(10);
}

void sweep(uint16_t hz1, uint16_t hz2, uint16_t ms) {
    if (!s_txReady || hz1 == 0 || hz2 == 0) return;

    int32_t amp = gainFromVolume();
    const float twoPi = 6.28318530718f;
    size_t total = (size_t)ms * AUDIO_TX_RATE / 1000;
    size_t fade  = (size_t)AUDIO_TX_RATE * 8 / 1000;
    size_t done  = 0;
    float phase  = 0.0f;

    while (done < total) {
        size_t n = total - done;
        if (n > (size_t)CHUNK_FRAMES) n = CHUNK_FRAMES;

        for (size_t i = 0; i < n; i++) {
            size_t idx = done + i;
            float t = (total > 1) ? (float)idx / (float)(total - 1) : 0.0f;
            float hz = (float)hz1 + ((float)hz2 - (float)hz1) * t;

            float g = 1.0f;
            if (idx < fade)               g = (float)idx / (float)fade;
            else if (idx + fade > total)  g = (float)(total - idx) / (float)fade;

            int16_t v = (int16_t)(amp * g * sinf(phase));
            phase += twoPi * hz / (float)AUDIO_TX_RATE;
            if (phase >= twoPi) phase -= twoPi;

            s_txBuf[i * 2 + 0] = v;
            s_txBuf[i * 2 + 1] = v;
        }

        if (!writeFrames(s_txBuf, n)) break;
        done += n;
    }
    silence(10);
}

// ---------------- PCM ----------------
size_t writePcm16(const int16_t* mono, size_t frames) {
    if (!s_txReady || mono == nullptr) return 0;

    size_t done = 0;
    while (done < frames) {
        size_t n = frames - done;
        if (n > (size_t)CHUNK_FRAMES) n = CHUNK_FRAMES;
        for (size_t i = 0; i < n; i++) {
            s_txBuf[i * 2 + 0] = mono[done + i];
            s_txBuf[i * 2 + 1] = mono[done + i];
        }
        if (!writeFrames(s_txBuf, n)) break;
        done += n;
    }
    return done;
}

void silence(uint16_t ms) {
    if (!s_txReady) return;

    memset(s_txBuf, 0, sizeof(s_txBuf));
    size_t total = (size_t)ms * AUDIO_TX_RATE / 1000;
    size_t done  = 0;
    while (done < total) {
        size_t n = total - done;
        if (n > (size_t)CHUNK_FRAMES) n = CHUNK_FRAMES;
        if (!writeFrames(s_txBuf, n)) break;
        done += n;
    }
}

// ---------------- 闹铃 ----------------
// 一段上升三音 (C6-E6-G6), 每遍约 1.16s, 循环。
// 想换铃声只改这两张表, 时长单位 ms, hz=0 表示静音间隔。
static const uint16_t kAlarmHz[] = { 1047, 0, 1319, 0, 1568, 0 };
static const uint16_t kAlarmMs[] = {  140, 90,  140, 90,  180, 520 };
static const int      kAlarmSteps = (int)(sizeof(kAlarmHz) / sizeof(kAlarmHz[0]));

enum : uint8_t { RING_IDLE = 0, RING_MELODY, RING_ONESHOT };

static uint8_t  s_ringMode   = RING_IDLE;
static uint32_t s_ringEnd    = 0;      // 0 = 不限时
static int      s_step       = 0;
static int32_t  s_stepLeft   = 0;      // 当前步还剩多少帧
static float    s_phase      = 0.0f;
static int32_t  s_ringAmp    = 0;
static int16_t  s_lastSample = 0;
static uint8_t  s_alarmVol   = AUDIO_ALARM_VOLUME;

static inline int32_t framesOfMs(uint32_t ms) {
    return (int32_t)((uint64_t)ms * AUDIO_TX_RATE / 1000);
}

static inline int32_t ampOfPercent(uint8_t pct) {
    return (int32_t)(32767.0f * 0.70f * (pct / 100.0f));
}

// 逐帧产一个样本; 步进/循环都在这里, 不阻塞
static int32_t nextRingSample() {
    const float twoPi = 6.28318530718f;

    while (s_stepLeft <= 0) {
        if (s_ringMode == RING_ONESHOT) { s_ringMode = RING_IDLE; return 0; }
        s_step     = (s_step + 1) % kAlarmSteps;
        s_stepLeft = framesOfMs(kAlarmMs[s_step]);
        s_phase    = 0.0f;
    }
    s_stepLeft--;

    uint16_t hz = kAlarmHz[s_step];
    if (hz == 0) { s_lastSample = 0; return 0; }

    int32_t v = (int32_t)(s_ringAmp * sinf(s_phase));
    s_phase += twoPi * (float)hz / (float)AUDIO_TX_RATE;
    if (s_phase >= twoPi) s_phase -= twoPi;
    if (v > 32767)  v = 32767;
    if (v < -32768) v = -32768;
    s_lastSample = (int16_t)v;
    return v;
}

void setAlarmVolume(uint8_t percent) {
    s_alarmVol = (percent > 100) ? 100 : percent;
    if (s_ringMode != RING_IDLE) s_ringAmp = ampOfPercent(s_alarmVol);
}

void alarmOn(uint32_t ms) {
    if (!s_txReady) return;
    s_ringMode = RING_MELODY;
    s_ringEnd  = (ms == 0) ? 0 : (millis() + ms);
    s_step     = kAlarmSteps - 1;     // 下一次 nextRingSample 从第 0 步开始
    s_stepLeft = 0;
    s_phase    = 0.0f;
    s_ringAmp  = ampOfPercent(s_alarmVol);
}

void blip(uint16_t ms) {
    if (!s_txReady || ms == 0) return;
    s_ringMode = RING_ONESHOT;
    s_ringEnd  = 0;
    s_step     = 0;
    s_stepLeft = framesOfMs(ms);
    s_phase    = 0.0f;
    s_ringAmp  = ampOfPercent(AUDIO_BLIP_VOLUME);
}

bool alarmActive() { return s_ringMode != RING_IDLE; }

void alarmOff() {
    if (!s_txReady) { s_ringMode = RING_IDLE; return; }
    if (s_ringMode == RING_IDLE) return;

    // 10ms 淡出, 免得"啪"一声
    const size_t fade = (size_t)AUDIO_TX_RATE / 100;
    for (size_t i = 0; i < (size_t)CHUNK_FRAMES; i++) {
        int16_t v = 0;
        if (i < fade) v = (int16_t)((int32_t)s_lastSample * (int32_t)(fade - i) / (int32_t)fade);
        s_txBuf[i * 2 + 0] = v;
        s_txBuf[i * 2 + 1] = v;
    }
    writeFrames(s_txBuf, CHUNK_FRAMES);

    s_ringMode   = RING_IDLE;
    s_ringEnd    = 0;
    s_step       = 0;
    s_stepLeft   = 0;
    s_phase      = 0.0f;
    s_lastSample = 0;
}

void update() {
    if (!s_txReady || s_ringMode == RING_IDLE) return;

    // 限时到点: 自动停
    if (s_ringEnd != 0 && (int32_t)(millis() - s_ringEnd) >= 0) {
        alarmOff();
        return;
    }

    // 每次最多喂 2 块 (≈23ms), 写满就返回 —— 绝不阻塞主循环
    for (int k = 0; k < 2 && s_ringMode != RING_IDLE; k++) {
        for (size_t i = 0; i < (size_t)CHUNK_FRAMES; i++) {
            int16_t v = (int16_t)nextRingSample();
            s_txBuf[i * 2 + 0] = v;
            s_txBuf[i * 2 + 1] = v;
        }
        size_t written = 0;
        esp_err_t err = i2s_write(I2S_NUM_0, s_txBuf,
                                  CHUNK_FRAMES * 2 * sizeof(int16_t),
                                  &written, 0);          // 超时 0 = 不阻塞
        if (err != ESP_OK || written == 0) break;
    }
}

// ---------------- 麦克风 ----------------
void micSetChannel(uint8_t ch) { s_micCh = (ch > 1) ? 1 : ch; }

size_t micRead(int16_t* out, size_t maxFrames, uint8_t channel) {
    if (!s_rxReady || out == nullptr || maxFrames == 0) return 0;

    if (channel > 1) channel = s_micCh;

    size_t want = maxFrames;
    if (want > 256) want = 256;              // s_rxBuf 只放得下 256 帧

    size_t bytes = 0;
    esp_err_t err = i2s_read(I2S_NUM_1, s_rxBuf, want * 2 * sizeof(int32_t),
                             &bytes, pdMS_TO_TICKS(200));
    if (err != ESP_OK) return 0;

    size_t frames = bytes / (2 * sizeof(int32_t));
    for (size_t i = 0; i < frames; i++) {
        // 24bit 左对齐在 32bit slot 的高位 → 右移 16 位取 16bit PCM
        int32_t raw = s_rxBuf[i * 2 + channel];
        int32_t v   = raw >> 16;
        if (v > 32767)  v = 32767;
        if (v < -32768) v = -32768;
        out[i] = (int16_t)v;
    }
    return frames;
}

int micRms(uint16_t ms, uint8_t channel) {
    if (!s_rxReady) return 0;

    int16_t buf[256];
    size_t want = (size_t)ms * AUDIO_RX_RATE / 1000;
    size_t got  = 0;
    double acc  = 0.0;

    while (got < want) {
        size_t n = micRead(buf, 256, channel);
        if (n == 0) break;
        for (size_t i = 0; i < n; i++) acc += (double)buf[i] * (double)buf[i];
        got += n;
    }
    if (got == 0) return 0;

    double rms = sqrt(acc / (double)got);
    return (int)(rms * 100.0 / 32768.0);     // 0-100 的相对电平
}

}  // namespace Audio
