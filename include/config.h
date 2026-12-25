/**
 * ============================================================
 *  config.h — 全局配置: 引脚 / 阈值 / 常量
 *  ESP32-S3 N16R8 + MSP2834 2.8"IPS + QMI8658A
 * ============================================================
 *  ⚠️ 所有引脚已避开:
 *     GPIO 26-32  内部Flash
 *     GPIO 33-37  Octal PSRAM
 *     GPIO 0/3/45/46  strapping
 *     GPIO 19/20  USB D-/D+
 *     GPIO 48     板载 WS2812
 * ============================================================
 */
#pragma once

#include <stdint.h>

// ============================================================
// 接线表 —— 严格按开发板【左列排针从上到下】的物理顺序排列
// ------------------------------------------------------------
// 左列物理顺序(丝印从上到下):
//   3V3 3V3 RST 4 5 6 7 15 16 17 18 8 3 46 9 10 11 12 13 14 5V GND
//                                    ↑↑↑
//                              GPIO3 / GPIO46 = strapping 脚, 必须跳过
//
// MSP2834 模块排针顺序:
//   SD_CS CTP_INT CTP_SDA CTP_RST CTP_SCL SDO(MISO)
//   LED SCK SDI(MOSI) LCD_RS LCD_RST LCD_CS
//
//   模块丝印       → 左列第几针  GPIO   代码宏
//   ------------------------------------------------------
//   VCC            →  5V 排针(第21针) —  ⚠️ 必须接 5V, 不能接 3V3
//   GND            →  末针 GND    —      共地
//   SD_CS          →  (不接)      —      不用 SD 卡
//   CTP_INT        →   第 4 针     4     PIN_CTP_INT
//   CTP_SDA        →   第 5 针     5     PIN_I2C_SDA
//   CTP_RST        →   第 6 针     6     PIN_CTP_RST
//   CTP_SCL        →   第 7 针     7     PIN_I2C_SCL
//   SDO(MISO)      →  (不接)      —      只写不读
//   LED  (背光)    →   第 8 针    15     PIN_LCD_BL
//   SCK            →   第 9 针    16     PIN_LCD_SCK
//   SDI(MOSI)      →   第10 针    17     PIN_LCD_MOSI
//   LCD_RS (=DC)   →   第11 针    18     PIN_LCD_DC
//   LCD_RST        →   第12 针     8     PIN_LCD_RST
//   ┈┈┈ GPIO3 / GPIO46 两针空着跳过 ┈┈┈
//   LCD_CS         →   第15 针     9     PIN_LCD_CS
//   IMU INT1       →   第16 针    10     PIN_IMU_INT1
//   蜂鸣器 I/O     →   第17 针    11     PIN_BUZZER
//
//   ✓ 从上往下一根都不用回头, 只有 GPIO3/GPIO46 两个孔空着(strapping)
//   ✓ 剩余空闲: 12 13 14(左列尾部) | 右列 1 2 21 38 39 40 41 42 47
//   ✗ 绝不能用的: 0/3/45/46(strapping) 19/20(USB) 26-32(Flash)
//                 33-37(PSRAM) 48(板载RGB)
// ============================================================
#define PIN_LCD_SCK   16
#define PIN_LCD_MOSI  17
#define PIN_LCD_CS     9
#define PIN_LCD_DC    18
#define PIN_LCD_RST    8
#define PIN_LCD_BL    15

#define LCD_WIDTH     240
#define LCD_HEIGHT    320

// ---------- 屏幕整体朝向 ----------
// 整机按"功能② 立放(5 分钟)"摆好之后, 如果界面看起来是倒的, 把这里改成 1:
//   显示旋转 180°, 同时触摸坐标也做 180° 镜像 (两者必须一起转, 否则点哪都不对)。
// 校准数据不需要重做 —— Touch::_map() 的 180° 是在拟合结果之后做的,
// 重新做四点校准时也会在"面板原生坐标"里拟合, 不会转两遍。
#define UI_ROTATE_180  1

// 背光 PWM (LEDC)
#define BL_LEDC_CH    0
#define BL_LEDC_FREQ  5000
#define BL_LEDC_BITS  8
#define BL_BRIGHT_DEFAULT  150   // 0-255, 默认约 59% —— 省电 + 不刺眼
#define BL_BRIGHT_DIM      50    // L1 半暗 20% (30s 无操作)
#define BL_BRIGHT_NIGHT    13    // L2 最暗 5%  (60s 无操作)

// ==================== 触摸 FT6336G (I2C) ====================
// 左列第 4~7 针, 与模块排针顺序一致 (见文件顶部接线表)
#define PIN_I2C_SDA    5
#define PIN_I2C_SCL    7
#define PIN_CTP_RST    6
#define PIN_CTP_INT    4

#define CTP_I2C_ADDR  0x38
#define IMU_I2C_ADDR  0x6A   // QMI8658A 默认地址(SA0 接 GND); 模块 SA0 接高则为 0x6B,
                             // 驱动里会自动把 0x6A/0x6B 都探一遍, 这里填哪个都行

// ---- 触摸坐标校准 (默认值; 实测不对时改这里, 或调用 setCalib() 存 NVS) ----
// lcdwiki MSP2834 的 FT6336G 通常按面板原生 240x320 上报, 若你的屏是
// 320x240 朝向(横屏)或出现 XY 互换, 把下面几个开关改掉即可。
#define TP_RAW_MAX_X  240
#define TP_RAW_MAX_Y  320
#define TP_SWAP_XY    false
#define TP_MIRROR_X   false
#define TP_MIRROR_Y   false

#define I2C_FREQ      400000

// ==================== IMU QMI8658A ====================
// INT1 接左列第 16 针 GPIO10, 紧接着屏的 LCD_CS(9)
#define PIN_IMU_INT1  10

// ==================== 蜂鸣器 ====================
// 蜂鸣器不在屏模块上, 接左列第 17 针 GPIO11, 顺路接完
#define PIN_BUZZER    11
// ⚠️ 蜂鸣器必须放在 CH2, 不能放 CH1。
//    Arduino-ESP32 的 ledcSetup() 里定时器是按 `timer = (chan/2) % 4` 分配的:
//        CH0,CH1 → timer0    CH2,CH3 → timer1
//        CH4,CH5 → timer2    CH6,CH7 → timer3
//    背光占了 CH0(timer0, 8bit/5kHz)。若蜂鸣器用 CH1, 它也在 timer0 上,
//    Buzzer::begin() 的 ledcSetup(CH1, 2730Hz, 10bit) 会把 timer0 重配,
//    后果有两个, 都很隐蔽:
//      1) 背光分辨率从 8bit 变 10bit, 而 display.cpp 仍按 0~255 写 duty
//         → 255/1023 ≈ 25%, 屏幕永远只有 1/4 亮度, 怎么调都调不亮;
//      2) 蜂鸣结束时 ledcWriteTone 又把 timer0 改一次, 背光跟着闪。
//    换成 CH2(timer1) 后两者彻底解耦。
#define BUZZER_LEDC_CH   2
#define BUZZER_FREQ      2730   // Hz, 无源蜂鸣器谐振点附近
#define BEEPER_RING_MS   5000   // 到点响 5 秒

// ==================== 音频: 功放 + 麦克风 ====================
// ⚠️ 两路 I2S 必须分开用两个控制器:
//    arduino-esp32 2.0.x (IDF 4.4) 的旧 I2S 驱动不支持全双工,
//    若把 BCLK / LRCLK 并联共用, 功放和麦克风会互相打架(杂音/收不到数据)。
//
//  功放 MAX98357AETE (I2S0, 5V 供电)  左列最后三个空闲针
#define PIN_I2S_OUT_DIN   12      // 左列第 18 针, 模块 DIN
#define PIN_I2S_OUT_BCLK  13      // 左列第 19 针, 模块 BCLK
#define PIN_I2S_OUT_LRC   14      // 左列第 20 针, 模块 LRC
//
//  麦克风 INMP441 (I2S1, 3.3V 供电)   右列最上面几个针
#define PIN_I2S_IN_SCK    42      // 右列第 6 针, 模块 SCK
//  ⚠️ GPIO42 = JTAG 的 MTMS, 占用后 USB-JTAG 调试不可用(UART 烧录/串口照常)。
//     想保留调试就换成 GPIO21, 并同步改这里的引脚表。
#define PIN_I2S_IN_WS      1      // 右列第 4 针, 模块 WS
#define PIN_I2S_IN_SD      2      // 右列第 5 针, 模块 SD

#define AUDIO_TX_RATE          44100   // 功放采样率
#define AUDIO_RX_RATE          16000   // 麦克风采样率 (语音够用, 省 RAM/CPU)
#define AUDIO_VOLUME_DEFAULT      50   // 0-100, 功放音量(软件衰减)
#define AUDIO_ALARM_VOLUME       100   // 闹铃响度 0-100: 100 = 数字满幅 (kRingtone 峰值 32000 < 32767, 不削顶)
#define AUDIO_BLIP_VOLUME         40   // 按键反馈短音
#define AUDIO_BOOT_CHIME           0   // 1 = 开机播放 80ms 提示音(便于确认功放活着)

// ==================== 预留按键(当前未使用) ====================
#define PIN_KEY1      38
#define PIN_KEY2      39
#define PIN_KEY3      40

// ==================== 翻转检测阈值 (需实机调参!) ====================
// 朝向判定: 归一化重力在主轴上的分量超过此值才算确定朝向
#define FLIP_AXIS_THRESHOLD      0.70f
// 稳定性: 同一朝向连续保持多久才承认 (ms)
#define FLIP_STABLE_MS           300
// 动作特征: 失重阈值 (g), 低于此值认为"被拿起/翻转中"
#define FLIP_FREEFALL_G          0.60f
// 动作特征: 过冲阈值 (g), 高于此值认为"落下/磕到"
#define FLIP_IMPACT_G            1.30f
// 失重→过冲的最大时间窗 (ms), 超时则不算一次翻转动作
#define FLIP_ACTION_WINDOW_MS    600
// IMU 采样周期 (ms), 50Hz
#define IMU_SAMPLE_MS            20

// ==================== 计时/超时 ====================
#define RING_MS              5000   // 响铃时长
#define EXIT_WAIT_MS         10000  // 响完后等待多久无操作则退出 (归零后共 15s)
#define IDLE_DIM_MS          60000  // 无操作降背光: 30s→BL_BRIGHT_DIM, 60s→BL_BRIGHT_NIGHT
#define IDLE_SLEEP_MS        300000 // 5 分钟无操作背光全灭(靠 IMU/触摸唤醒)

// 长按判定: 按住超过这个时长算"长按"(功能① 上用来打开 WiFi 设置页),
// 否则算普通点击。600ms 是常见手机手感 —— 太短会误触, 太长像卡住。
#define LONGPRESS_MS         600

// ==================== 电池电量 (INA219 实测优先, 无则软件模型) ====================
// 2026-12 加装 INA219 电流检测模块, 串在电池输出上 (VIN+ 电池正极, VIN- 扩展板
// DC 正极), 直接测电池侧电压/电流 → 功率按时间累加, 比功耗模型准得多,
// 且 USB 供电时电池电流≈0, 不会像纯模型那样把"用 USB 调试"也算成耗电。
//
// 没有 INA219 时的回退模型 (兼容旧硬件):
//   5V 轨电流(mA) = 底(45) + 背光(0~115, 按亮度) + WiFi(70) + 放音(4/级音量)
//   电池侧功率(mW) = 5V 功率 / buck 效率(0.9), 按时间累加, NVS 掉电保存。
// 电池: 9V 锂电池 7200mWh (≈973mAh @ 7.4V)。
// ⚠️ 电池包自带充电管理, 充电电流不走 INA219, 固件无法自动判断"充满";
//    每次充满后按串口 'J' 把累计归零(作为 100% 基准) — 两种模式都需要。
//    若想更准: 充满按 J → 正常用到自动关机 → 重启后按 'K' 把实测已用能量
//    记为实际满容量 (存 NVS "cap"), 之后都用这个容量算百分比。
#define BAT_CAPACITY_MWH     7200UL  // 默认电池总能量 (mWh); 'K' 标定后以 NVS 为准
#define BAT_BUCK_EFF         0.90f   // 扩展板 buck 效率
#define BAT_IDLE_MA          45.0f   // 5V 轨: 息屏待机
#define BAT_BACKLIGHT_MA     115.0f  // 5V 轨: 背光 0→255 额外电流
#define BAT_WIFI_MA          70.0f   // 5V 轨: WiFi 连接平均
#define BAT_AUDIO_MA_PER_VOL 4.0f    // 5V 轨: 功放每级音量
#define BAT_SAVE_MS          60000UL // NVS 持久化周期

// ---- INA219 (电池侧实测) ----
#define BAT_SHUNT_OHMS       0.1f    // 模块 R100 = 0.1Ω; 0.02Ω 版改成 0.02
// 电流方向符号: 按 VIN+ 接电池正极、VIN- 接扩展板 DC 正极的接线, 放电时电流为正。
// 若实测发现方向相反 (放电时 j 显示负电流), 把这里改成 -1.0f 即可。
#define BAT_AMPS_SIGN        1.0f
// |电流| 小于此值视为 0: 抑制 INA219 零漂, 避免 USB 供电时被当成放电/充电累计。
#define BAT_CURRENT_DEADBAND_A 0.010f

// INA219 单独挂第二路 I2C (Wire1): 主总线 GPIO5/7 已被触摸+IMU 占满
// 注意避开音频/SD/按键/触摸等已用脚, 11/21 在 S3 上均为普通 GPIO
#define BAT_I2C_SDA          11
#define BAT_I2C_SCL          21

// ==================== 时钟 ====================
#define NTP_SERVER1     "ntp.aliyun.com"
#define NTP_SERVER2     "ntp1.aliyun.com"
#define TZ_STRING       "CST-8"
#define NTP_SYNC_PERIOD_MS   (30UL * 60UL * 1000UL)  // 30 分钟校一次
#define NVS_SAVE_PERIOD_MS   (10UL * 60UL * 1000UL)  // 10 分钟存一次

// ==================== WiFi ====================
#define WIFI_CONNECT_TIMEOUT_MS  15000
// 记住最近保存的多个 WiFi (NVS 列表), 每次联网前扫描并挑在场且信号最强的先连
#define WIFI_MAX_SAVED           5      // 最多保存几个网络 (超出淘汰最久未保存的)
#define WIFI_CONNECT_PER_NET_MS  5000   // 选中一个候选网络后, 最多等它连上的时间

// ==================== 位置(天气用) ====================
// 默认上海, 后续可做成触摸设置
#define WEATHER_LAT   "31.23"
#define WEATHER_LON   "121.47"
#define WEATHER_TZ    "Asia%2FShanghai"

// ==================== 功能② 翻面时间映射 ====================
// 需求(m00394): 立放 = 5; 逆时针 90° = 10; 再 90° = 60; 再 90° = 30。
//
// 实测(2026-12-14, 本机贴装方向, 串口 'i' 读数):
//   立放 (0°, 5 分钟)   g=(0,+1,0) → face=2 (FACE_DOWN)
//   逆时针 90°  (10 分) g=(-1,0,0) → face=3 (FACE_LEFT)
//   逆时针 180° (60 分) g=(0,-1,0) → face=1 (FACE_UP)
//   逆时针 270° (30 分) g=(+1,0,0) → face=4 (FACE_RIGHT)
// 注意: 重力沿 +Y 时, face 名字叫 DOWN, 但物理上正是"正常立放"。
//      名字是相对器件坐标系起的, 别被字面意思带偏。
// ⚠️ IMU 贴装方向不同的板子, 面序会不同; 只改这张表, 枚举本身别动。
enum FaceDir : uint8_t {
    FACE_UNKNOWN = 0,
    FACE_UP,      // 逆时针 180°  g=(0,-1,0)  60 分钟
    FACE_DOWN,    // 立放 0°      g=(0,+1,0)   5 分钟
    FACE_LEFT,    // 逆时针 90°   g=(-1,0,0)  10 分钟
    FACE_RIGHT,   // 逆时针 270°  g=(+1,0,0)  30 分钟
    FACE_COUNT
};

static const uint16_t FACE_MINUTES[FACE_COUNT] = {
    0,    // UNKNOWN
    60,   // UP
    5,    // DOWN
    10,   // LEFT
    30    // RIGHT
};

// ==================== 功能③ 快捷预设(分钟) ====================
static const uint8_t CUSTOM_PRESETS[] = {1, 3, 5, 10, 15, 25, 45};
#define CUSTOM_PRESET_COUNT (sizeof(CUSTOM_PRESETS)/sizeof(CUSTOM_PRESETS[0]))
#define CUSTOM_MAX_SECONDS   (99UL * 60UL + 59UL)   // 上限 99:59

// ==================== 应用模式 ====================
enum AppMode : uint8_t {
    MODE_CLOCK = 0,   // 功能①默认: 时间 + 天气
    MODE_FLIP,        // 功能②重力定时(翻面 5/10/30/60 分钟)
    MODE_CUSTOM,      // 功能③自定义定时
    MODE_COUNT
};
