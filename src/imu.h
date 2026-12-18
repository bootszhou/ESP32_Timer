/**
 * ============================================================
 *  imu.h — QMI8658A 六轴 IMU 驱动 + 翻转检测
 * ============================================================
 *  I2C 地址 0x6A (ADO 接 GND)
 *  职责:
 *    1. 原始数据读取 (加速度/陀螺)
 *    2. 朝向判定 (FACE_UP/DOWN/LEFT/RIGHT/UNKNOWN)
 *    3. 翻转事件检测 (三重条件, 见方案书 §6.1)
 * ============================================================
 */
#pragma once

#include <stdint.h>
#include "config.h"

struct ImuData {
    float ax, ay, az;   // g
    float gx, gy, gz;   // deg/s
    float norm;         // 加速度模长 (g)
};

// 翻转事件结果
enum FlipEvent : uint8_t {
    FLIP_NONE = 0,       // 没发生
    FLIP_CONFIRMED,      // 确认发生了有效翻转 (朝向真的变了)
    FLIP_NOISE           // 有动作但朝向没变/抖动, 忽略
};

class Imu {
public:
    bool begin();

    // 采样一次 (建议 50Hz 调用)
    void update();

    const ImuData& data() const { return _d; }

    // 当前判定的朝向
    FaceDir face() const { return _fake ? _fakeFace : _face; }

    // 上一次确认过的稳定朝向
    FaceDir stableFace() const { return _fake ? _fakeFace : _stableFace; }

    // 屏幕朝上/朝下平放(重力落在 ±Z 轴主导)的稳定判定。
    // 不是"四个计时面"之一: 计时中检测到它 → 暂停; 恢复立放 → 继续。
    bool flatStable() const { return _fake ? _fakeFlat : _flatStable; }

    // 本帧是否产生了翻转事件
    FlipEvent pollEvent();

    // 最近的"有人动了"时刻 (拿起/翻转/轻敲都会刷新)
    uint32_t lastMotionMs() const { return _lastMotionAt; }

    // 距离上次运动多少毫秒
    uint32_t sinceMotion() const;

    // 调试: 打印原始数据
    void dump();

    // IMU 是否可用。息屏逻辑要用它判断"还有没有拿起唤醒"。
    bool ready() const { return _ok || _fake; }

    // ---- 调试: 用串口模拟朝向 (IMU 还没接线时测功能② 用) ----
    // 直接喂一个朝向进去, 后面 _updateFlip() 的所有状态跳变
    // (开跑/翻面重开/响铃/超时退出) 都能照常走一遍, 不需要真的翻设备。
    // 接上 IMU 之后在串口敲 'N' 关掉模拟即可, 逻辑代码完全没分叉。
    void setFakeFace(FaceDir f);   // 传 FACE_UNKNOWN 等价于 clearFake()
    // 调试: 模拟/结束"屏幕朝上/朝下平放"。
    // on=true 时保留当前的模拟面不变(平放不是面), 方便验证"恢复同一面 → 继续计时"。
    void setFakeFlat(bool on);
    // ⚠️ 关模拟时必须把判定的朝向也清成 UNKNOWN。
    //    否则 #f2 之后关掉模拟, _stableFace 还残留 2 —— 而功能② 的
    //    FM_WAITING 只要"朝向已知"就自动开跑, 结果 IMU 根本没接,
    //    一进功能② 却开始倒计时数 10 分钟。这种残留状态最难排查。
    void clearFake() { _fake = false; _fakeFace = FACE_UNKNOWN;
                       _face = FACE_UNKNOWN; _stableFace = FACE_UNKNOWN;
                       _candFace = FACE_UNKNOWN; _event = FLIP_NONE;
                       _fakeFlat = false; _candFlat = false; _flatStable = false; }
    bool fakeOn() const { return _fake; }

private:
    ImuData  _d{};
    bool     _ok         = false;
    bool     _fake       = false;   // 串口模拟朝向中
    FaceDir  _fakeFace   = FACE_UNKNOWN;  // begin() 成功置 true
    bool     _fakeFlat   = false;   // 串口模拟平放中
    FaceDir  _face       = FACE_UNKNOWN;
    FaceDir  _stableFace = FACE_UNKNOWN;
    FlipEvent _event     = FLIP_NONE;
    uint32_t  _lastMotionAt = 0;

    // 稳定性判定
    FaceDir  _candFace      = FACE_UNKNOWN;
    uint32_t _candSince     = 0;
    // 平放(±Z 主导)稳定性判定
    bool     _candFlat      = false;
    bool     _flatStable    = false;
    uint32_t _candFlatSince = 0;

    // 动作特征判定
    bool     _sawFreefall   = false;
    uint32_t _freefallAt    = 0;
    uint32_t _lastSample    = 0;

    void     _readRaw();
    FaceDir  _computeFace() const;
    bool     _isFlat() const;
    void     _evalFlip();
};

extern Imu imu;
