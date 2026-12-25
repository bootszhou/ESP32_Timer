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
#include "ringtone_data.h"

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
// 铃声 = "铃声小样/铃声6_机械闹铃.wav" 的原始采样 (src/ringtone_data.h,
// 44.1kHz 单声道 16bit, 峰值归一化到 32000, 共 2.00s)。
// 由 tools/gen_mechanical_alarm.py 环形合成: 第 N 个采样的尾音已累加进循环开头,
// 循环点本身连续 (x[0] 与 x[N-1] 平滑相接), 所以循环点不能做淡入淡出,
// 否则每 2s 会出现一次 20ms 的断音。
// 直接按采样播放, 板上听到的和在电脑上试听的完全是同一个声音。
enum : uint8_t { VOICE_PLUCK = 0, VOICE_BELL, VOICE_SOFT, VOICE_COUNT };

struct Note  { uint16_t hz; uint16_t ms; uint8_t voice; };   // hz=0 = 静音间隔
struct Voice { float h2, h3, tauRatio; uint8_t attMs; };

// 试听 WAV 的原始峰值 1.083 (叠加谐波后), 归一化到满幅的系数
static const float kAlarmNorm = 0.9232962f;

static const Voice kVoice[VOICE_COUNT] = {
    //  h2      h3     tau/时长   起音ms
    { 0.40f, 0.18f,   0.28f,       6 },   // PLUCK 弹拨: 清脆、有颗粒
    { 0.30f, 0.12f,   0.42f,       6 },   // BELL  钟声: 亮、尾巴长
    { 0.16f, 0.04f,   0.90f,      20 },   // SOFT  柔和: 闷、起音慢
};


// 单个音符的发声器。
// 用正交振荡器维护当前相位的 sin/cos, 谐波靠三角恒等式推出来:
//     sin2x = 2·sinx·cosx        sin3x = 3·sinx − 4·sin³x
// 这样每个采样只要几次乘法。若直接调 sinf() 三次, 44.1kHz 下太吃 CPU。
struct Osc {
    float   s, c;           // 当前相位的 sin / cos
    float   cosW, sinW;     // 每采样相位增量
    float   env, envDecay;  // 指数衰减包络
    float   h2, h3;         // 2/3 次谐波系数
    int32_t pos, len;       // 已发 / 总采样数
    int32_t att, rel;       // 起音 / 收尾采样数
    bool    soft;           // 前 40% 线性渐强 (SOFT 音色)
};

static void oscStart(Osc& o, const Note& n) {
    const Voice& v = kVoice[n.voice];

    o.pos = 0;
    o.len = (int32_t)((uint64_t)n.ms * AUDIO_TX_RATE / 1000);
    if (o.len < 1) o.len = 1;
    o.s   = 0.0f;
    o.c   = 1.0f;
    o.h2  = v.h2;
    o.h3  = v.h3;
    o.env = 1.0f;
    o.soft = (n.voice == VOICE_SOFT);

    float dur = (float)o.len / (float)AUDIO_TX_RATE;
    float tau = dur * v.tauRatio;
    if (tau < 0.012f) tau = 0.012f;                   // 短音也要有音头
    o.envDecay = expf(-1.0f / (tau * (float)AUDIO_TX_RATE));

    o.att = (int32_t)((float)AUDIO_TX_RATE * v.attMs / 1000.0f);

    float rel = dur * 0.35f;
    if (rel > 0.030f) rel = 0.030f;                   // 收尾最多 30ms
    o.rel = (int32_t)((float)AUDIO_TX_RATE * rel);
    if (o.rel < 1) o.rel = 1;

    float w = 6.28318530718f * (float)n.hz / (float)AUDIO_TX_RATE;
    o.sinW = sinf(w);
    o.cosW = cosf(w);
}

// 取一个采样 (未乘音量), 音符发完返回 0
static inline float oscNext(Osc& o) {
    int32_t i = o.pos;
    float   g = o.env;

    if (i < o.att) g *= (float)i / (float)o.att;
    int32_t tail = o.len - i;
    if (tail <= o.rel) g *= (float)tail / (float)o.rel;
    if (o.soft) {
        int32_t ramp = (int32_t)((float)o.len * 0.40f);
        if (ramp > 0 && i < ramp) g *= 0.45f + 0.55f * ((float)i / (float)ramp);
    }

    float v = o.s + o.h2 * (2.0f * o.s * o.c)
                  + o.h3 * (o.s * (3.0f - 4.0f * o.s * o.s));

    // 相位推进: 旋转矩阵, 幅度不会漂
    float s = o.s * o.cosW + o.c * o.sinW;
    float c = o.c * o.cosW - o.s * o.sinW;
    o.s = s;
    o.c = c;
    o.env *= o.envDecay;
    o.pos++;
    return v * g;
}

enum : uint8_t { RING_IDLE = 0, RING_PCM, RING_BLIP };

static uint8_t  s_ringMode   = RING_IDLE;
static uint32_t s_ringEnd    = 0;      // 0 = 不限时
static uint32_t s_pcmPos     = 0;      // 铃声采样播放位置
static int16_t  s_pcmLast    = 0;      // 淡出用
static bool     s_pcmFirstLoop = true; // 还在第一遍: 开头 5ms 淡入防"噗"声
static Osc      s_osc;                 // 提示音(BLIP)用的发声器
static int16_t  s_lastSample = 0;
static uint8_t  s_alarmVol   = AUDIO_ALARM_VOLUME;

static inline int32_t ampOfPercent(uint8_t pct) {
    return (int32_t)(32767.0f * 0.70f * (pct / 100.0f));
}

// 闹铃响度: 0-100 直接映射到数字满幅, 不再打 0.70 折扣。
// kRingtone[] 峰值已归一化到 32000 (< 32767), 100% 时输出峰值 = 32000,
// 不会削顶; 相比旧版 (75% × 0.70) 峰值 16800 → 32000, 约 +5.6dB。
static inline int32_t alarmAmpOfPercent(uint8_t pct) {
    return (int32_t)(32767.0f * (pct / 100.0f));
}

// 新铃声是连续无缝循环, 只在起播第一遍开头做 5ms 淡入; 循环点不淡入淡出。
// 停播的 10ms 淡出由 alarmOff() 用 s_pcmLast 生成。
static const uint32_t kPcmFadeIn = (uint32_t)(AUDIO_TX_RATE / 200);   // 5ms
static inline float pcmFadeIn(uint32_t pos, bool firstLoop) {
    if (!firstLoop || pos >= kPcmFadeIn) return 1.0f;
    return (float)pos / (float)kPcmFadeIn;
}

// 提示音(BLIP): 逐采样合成, 音符发完返回 0 并自动转 IDLE
static int32_t nextBlipSample() {
    if (s_ringMode != RING_BLIP) return 0;
    if (s_osc.pos >= s_osc.len) { s_ringMode = RING_IDLE; return 0; }

    int32_t v = (int32_t)(oscNext(s_osc) * kAlarmNorm * ampOfPercent(AUDIO_BLIP_VOLUME));
    if (v > 32767)  v = 32767;
    if (v < -32768) v = -32768;
    s_lastSample = (int16_t)v;
    return v;
}

void setAlarmVolume(uint8_t percent) {
    s_alarmVol = (percent > 100) ? 100 : percent;
}

void alarmOn(uint32_t ms) {
    if (!s_txReady) return;
    s_ringMode = RING_PCM;
    s_ringEnd  = (ms == 0) ? 0 : (millis() + ms);
    s_pcmPos   = 0;
    s_pcmLast  = 0;
    s_pcmFirstLoop = true;
}

void blip(uint16_t ms) {
    if (!s_txReady || ms == 0) return;
    Note n = { 1047, ms, VOICE_PLUCK };   // 短促 "嘀" (C6)
    s_ringMode = RING_BLIP;
    s_ringEnd  = 0;
    oscStart(s_osc, n);
    s_osc.env  = 1.0f;
    s_lastSample = 0;
}

bool alarmActive() { return s_ringMode != RING_IDLE; }

void alarmOff() {
    if (!s_txReady) { s_ringMode = RING_IDLE; return; }
    if (s_ringMode == RING_IDLE) return;

    // 10ms 淡出, 免得"啪"一声
    const size_t fade = (size_t)AUDIO_TX_RATE / 100;
    const int16_t last = (s_ringMode == RING_PCM) ? s_pcmLast : s_lastSample;
    for (size_t i = 0; i < (size_t)CHUNK_FRAMES; i++) {
        int16_t v = 0;
        if (i < fade) v = (int16_t)((int32_t)last * (int32_t)(fade - i) / (int32_t)fade);
        s_txBuf[i * 2 + 0] = v;
        s_txBuf[i * 2 + 1] = v;
    }
    writeFrames(s_txBuf, CHUNK_FRAMES);

    s_ringMode   = RING_IDLE;
    s_ringEnd    = 0;
    s_osc.pos    = 0;
    s_osc.len    = 0;
    s_lastSample = 0;
    s_pcmLast    = 0;
}

void update() {
    if (!s_txReady || s_ringMode == RING_IDLE) return;

    // 限时到点: 自动停
    if (s_ringEnd != 0 && (int32_t)(millis() - s_ringEnd) >= 0) {
        alarmOff();
        return;
    }

    // 铃声采样: 每次最多喂 2 块 (≈23ms); DMA 满(written==0)就下次再来
    if (s_ringMode == RING_PCM) {
        const int32_t amp = alarmAmpOfPercent(s_alarmVol);
        for (int k = 0; k < 2; k++) {
            uint32_t pos = s_pcmPos;
            const bool firstPass = s_pcmFirstLoop;
            bool wrapped = false;
            for (size_t i = 0; i < (size_t)CHUNK_FRAMES; i++) {
                int32_t v = (int32_t)((float)kRingtone[pos] * pcmFadeIn(pos, firstPass) *
                                      (float)amp / 32768.0f);
                if (v > 32767)  v = 32767;
                if (v < -32768) v = -32768;
                s_txBuf[i * 2 + 0] = (int16_t)v;
                s_txBuf[i * 2 + 1] = (int16_t)v;
                s_pcmLast = (int16_t)v;
                if (++pos >= kRingtoneLen) { pos = 0; wrapped = true; }
            }
            size_t written = 0;
            esp_err_t err = i2s_write(I2S_NUM_0, s_txBuf,
                                      CHUNK_FRAMES * 2 * sizeof(int16_t),
                                      &written, 0);      // 超时 0 = 不阻塞
            if (err != ESP_OK || written == 0) return;
            s_pcmPos = pos;
            if (wrapped) s_pcmFirstLoop = false;
            if (written < CHUNK_FRAMES * 2 * sizeof(int16_t)) return;
        }
        return;
    }

    // 提示音(BLIP): 逐采样合成
    for (int k = 0; k < 2 && s_ringMode == RING_BLIP; k++) {
        for (size_t i = 0; i < (size_t)CHUNK_FRAMES; i++) {
            int16_t v = (int16_t)nextBlipSample();
            s_txBuf[i * 2 + 0] = v;
            s_txBuf[i * 2 + 1] = v;
        }
        size_t written = 0;
        esp_err_t err = i2s_write(I2S_NUM_0, s_txBuf,
                                  CHUNK_FRAMES * 2 * sizeof(int16_t),
                                  &written, 0);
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
