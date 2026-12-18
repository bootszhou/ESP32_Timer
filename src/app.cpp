/**
 * ============================================================
 *  app.cpp — 应用状态机实现
 * ============================================================
 */
#include "app.h"
#include "imu.h"
#include "touch.h"
#include "display.h"
#include "buzzer.h"
#include "ui.h"
#include "ui_theme.h"     // SCR_W / SCR_H
#include "clock.h"
#include "weather.h"
#include "wifisetting.h"
#include "touchcal.h"
#include <Arduino.h>
#include <math.h>       // atan2f: 功能③ 圆环表盘的角度换算

App app;

// ============================================================
//  初始化
// ============================================================
void App::begin() {
    _lastActivity = millis();
    _mode         = MODE_CLOCK;
    _flipMode     = FM_WAITING;
    _customSetSec = 300;
}

void App::poke() {
    _lastActivity = millis();
}

void App::setMode(AppMode m) {
    if (m == _mode) return;

    // 离开功能②/③ 时清理计时状态
    if (_mode == MODE_FLIP) {
        Buzzer::off();
        _flipMode = FM_WAITING;
        _flipRemain = 0;
        // _flipDurMs 也要清: 它是"上一次开跑锁定的时长", 不清的话
        // 重新进功能② 时虽然显示 WAITING, #? 里却还挂着上一轮的 600000ms。
        _flipDurMs = 0;
        _flipHold = false;      // 重新进入功能② 时恢复正常自动开跑
        _flipPausedByFlat = false;
    }
    if (_mode == MODE_CUSTOM) {
        Buzzer::off();
        _customRunning  = false;
        _customRinging  = false;
        _customDoneWait = false;
        _customFlatPaused = false;
        _customPauseRemainMs = 0;
    }

    _mode = m;
    ui.setMode(m);
    poke();
    Serial.printf("[APP] 切换到功能 %d\n", (int)m);
}

// ============================================================
//  功能② 时长
// ============================================================
void App::dumpState() {
    const char* mn[3] = { "CLOCK", "FLIP", "CUSTOM" };
    const char* fn[5] = { "WAITING", "RUNNING", "PAUSED", "RINGING", "EXIT_WAIT" };
    Serial.printf("[ST] mode=%s", mn[(int)_mode]);
    Serial.printf(" flip=%s frem=%lums fdur=%lums face=%d hold=%d",
                  fn[(int)_flipMode], (unsigned long)_flipRemain,
                  (unsigned long)_flipDurMs, (int)imu.stableFace(),
                  (int)_flipHold);
    // 键名要唯一, 否则脚本按 'remain=' 抓会抓到最后一个(功能③那个)。
    Serial.printf(" crun=%d cring=%d cwait=%d cpause=%d cset=%lus cremain=%lums",
                  (int)_customRunning, (int)_customRinging, (int)_customDoneWait,
                  (int)_customFlatPaused,
                  (unsigned long)_customSetSec, (unsigned long)customRemainMs());
    Serial.printf(" flat=%d fpause=%d",
                  (int)imu.flatStable(), (int)_flipPausedByFlat);
    Serial.printf(" speed=%.4f imu=%d fake=%d idle=%lums\n",
                  (double)_testSpeed, (int)imu.ready(), (int)imu.fakeOn(),
                  (unsigned long)idleMs());
}

void App::setTestSpeed(float m) {
    if (m <= 0.0f) m = 1.0f;
    _testSpeed = m;
    Serial.printf("[APP] 功能② 时长倍率 = %.4f\n", (double)_testSpeed);
}

// 某一面应得的计时长度(毫秒), 已乘上调试倍率。
// 把"倍率"收敛到这一个函数里, 免得 4 处开跑逻辑各写一遍再忘掉某处。
uint32_t App::_faceDurMs(FaceDir f) const {
    if (f == FACE_UNKNOWN || f >= FACE_COUNT) return 0;
    float ms = (float)FACE_MINUTES[f] * 60000.0f * _testSpeed;
    if (ms < 300.0f) ms = 300.0f;    // 再快也要看得见进度条动一下
    return (uint32_t)ms;
}

uint32_t App::flipDurationMs() const {
    // 计时一旦开始, 总时长就以开跑时锁定的 _flipDurMs 为准。
    // 不能每次去问 imu.stableFace(): 计时途中屏幕被碰歪、朝向瞬时变成
    // FACE_UNKNOWN 时, 分母会在两套值之间跳, 进度条会抽搐。
    if (_flipMode != FM_WAITING) return _flipDurMs;

    // 还没开跑: 用当前朝向预告"翻到这面会是多少分钟"
    return _faceDurMs(imu.stableFace());
}

// ============================================================
//  功能③ 设置
// ============================================================
void App::customAddSeconds(int16_t delta) {
    int32_t v = (int32_t)_customSetSec + delta;
    if (v < 10)                          v = 10;
    if (v > (int32_t)CUSTOM_MAX_SECONDS) v = CUSTOM_MAX_SECONDS;
    _customSetSec = (uint32_t)v;
    ui.invalidate();
    poke();
}

void App::customSetSeconds(uint32_t s) {
    if (s < 10) s = 10;
    if (s > CUSTOM_MAX_SECONDS) s = CUSTOM_MAX_SECONDS;
    _customSetSec = s;
    ui.invalidate();
    poke();
}

void App::customStart() {
    if (_customRunning) return;
    _customDurMs    = _customSetSec * 1000UL;
    _customStartAt  = millis();
    _customRunning  = true;
    _customRinging  = false;
    _customDoneWait = false;
    _customFlatPaused = false;
    _customPauseRemainMs = 0;
    // 设置页静置久了会自动变暗/熄屏, 按"开始"必须把屏幕点亮
    if (!display.isAwake()) {
        display.backlightFadeTo(BL_BRIGHT_DEFAULT, 250);
        ui.wakeFull();
    }
    ui.countdownChanged();
    poke();
    Serial.printf("[CUSTOM] 开始 %u 秒\n", _customSetSec);
}

void App::customPause() {
    if (!_customRunning) return;
    uint32_t left;
    if (_customFlatPaused) {
        left = _customPauseRemainMs;
    } else {
        uint32_t passed = millis() - _customStartAt;
        left = (passed >= _customDurMs) ? 0 : (_customDurMs - passed);
    }
    // ⚠️ 必须夹到 10 秒下限。响铃中暂停时 left 是 0, 如果原样存进
    //    _customSetSec, 设置页会显示 00:00, 再点开始就立刻又响一次。
    uint32_t sec = (left + 999) / 1000;
    if (sec < 10) sec = 10;
    _customSetSec  = sec;
    _customRunning = false;
    _customFlatPaused = false;
    _customPauseRemainMs = 0;
    Buzzer::off();
    ui.countdownChanged();
    poke();
}

void App::customStop() {
    _customRunning  = false;
    _customRinging  = false;
    _customDoneWait = false;
    _customFlatPaused = false;
    _customPauseRemainMs = 0;
    Buzzer::off();
    _customSetSec = 300;
    ui.countdownChanged();
    poke();
}

// 响铃后 10 秒内检测到"状态变化"(触摸/拿起) → 按原时长重新开始
void App::customRestart() {
    _customDurMs    = _customSetSec * 1000UL;
    _customStartAt  = millis();
    _customRunning  = true;
    _customRinging  = false;
    _customDoneWait = false;
    _customFlatPaused = false;
    _customPauseRemainMs = 0;
    Buzzer::off();
    ui.countdownChanged();
    poke();
    Serial.printf("[CUSTOM] 重开 %u 秒\n", _customSetSec);
}

uint32_t App::customRemainMs() const {
    if (!_customRunning) return 0;
    if (_customFlatPaused) return _customPauseRemainMs;
    uint32_t passed = millis() - _customStartAt;
    return (passed >= _customDurMs) ? 0 : (_customDurMs - passed);
}

// ============================================================
//  主循环
// ============================================================
void App::update() {
    // ---- 触摸 ----
    touch.update();

    // 按下: 记时刻和位置。真正"点击还是长按"要等抬起才知道, 所以这里
    // 不发任何动作, 只负责唤醒 —— 免得夜里碰一下就把功能切走了。
    if (touch.justPressed()) {
        poke();
        if (_isDimmed()) {
            display.backlightFadeTo(BL_BRIGHT_DEFAULT, 250);
            ui.wakeFull();          // 暗屏期间没渲染, 亮屏必须整屏重画
            _pressActive = false;   // 这一下只用于唤醒, 抬手也不算点击
        } else {
            _pressActive = true;
            _longFired   = false;
            _pressAt     = millis();
            _pressX      = touch.point().x;
            _pressY      = touch.point().y;
        }
    }

    // 按住不放: 还没到 600ms 就先跑长按动作, 不等抬手。
    // 为什么不等抬手再判: 长按开设置页这种操作, 用户手指按在屏幕上
    // 盯着等反应, 等到抬手才弹窗会很别扭; 而且抬手时的位置可能已经漂移。
    if (_pressActive && !_longFired &&
        (millis() - _pressAt) >= LONGPRESS_MS) {
        _longFired = true;
        handleLongPress(_pressX, _pressY);
    }

    // 抬起: 没触发过长按就是一次普通点击
    if (touch.justReleased() && _pressActive) {
        _pressActive = false;
        if (!_longFired) {
            int16_t x = touch.point().x;
            int16_t y = touch.point().y;
            if (!ui.onTap(x, y)) handleTap(x, y);
        }
        _longFired = false;
    }

    // ---- IMU ----
    imu.update();
    imu.pollEvent();      // 清事件队列; 逻辑走 stableFace()

    // 暗屏/息屏状态下任何运动 → 亮屏 ("拿起即亮")
    if (imu.sinceMotion() < 120 &&
        imu.lastMotionMs() != 0) {
        poke();
        if (_isDimmed()) {
            display.backlightFadeTo(BL_BRIGHT_DEFAULT, 250);
            ui.wakeFull();
        }
    }

    // ---- 分派 ----
    // 触摸校准页 / WiFi 设置页都是全屏独占界面: 打开期间不跑功能①②③的
    // 任何计时逻辑, 也不做自动降亮度 —— 用户正在操作, 屏幕黑掉会很难受。
    if (TouchCal::active() || WifiCfg::active()) {
        Buzzer::update();
        display.update();
        ui.render();
        return;
    }

    // 用户在设置页按了"保存" → 立刻用新凭据连一次网, 校时 + 取天气。
    // 不这样的话, 用户改完密码还要干等 30 分钟才看到时间变对。
    if (WifiCfg::takePendingSync()) {
        Serial.println("[APP] WiFi 凭据已更新, 立即重连校时");
        if (clk.wifiOn()) {
            clk.syncNow();
            weather.fetch();
            clk.wifiOff();
        }
        ui.wakeFull();
        poke();
    }

    switch (_mode) {
    case MODE_CLOCK:  break;
    case MODE_FLIP:   _updateFlip();   break;
    case MODE_CUSTOM: _updateCustom(); break;
    default: break;
    }

    // ---- 时钟: 周期 NTP 校时 + 天气 + NVS 落盘 ----
    // ⚠️ 这一行曾经漏掉过, 后果是: 开机校一次时之后再也不校正,
    //    天气永远停在开机那一次, NVS 也永不写入。必须放在主循环里。
    //
    // ⚠️ 网络同步是阻塞的(连WiFi最长15s + 等NTP 10s + HTTP数秒)。只在
    //    "功能① + 用户已经静置"时才做, 否则:
    //      - 倒计时/响铃会冻结十几秒, 蜂鸣器停不下来
    //      - 正看着屏幕时突然卡住, 体验很差
    bool allowNet = (_mode == MODE_CLOCK) && (idleMs() > 5000);
    clk.update(allowNet);

    _updateIdleDim();

    Buzzer::update();
    display.update();
    ui.render();
}

// ------------------------------------------------------------
//  长按
// ------------------------------------------------------------
void App::handleLongPress(int16_t x, int16_t y) {
    // 全屏独占页打开时长按没有意义, 且很危险: 校准页里按住目标点
    // 超过 600ms 会再触发一次 TouchCal::open(), 把已经点过的三个点清空,
    // 用户会觉得"我明明点了, 怎么又从头开始"。
    if (TouchCal::active() || WifiCfg::active()) return;

    // 两个长按入口, 靠"按在哪儿"区分:
    //   底部功能条(三个圆点那一行)  → 触摸校准
    //   其它任意位置(功能①)         → WiFi 设置
    // 校准放在底部条是因为它属于"调整设备自身"的操作, 而且这个位置
    // 不会和任何功能按钮重叠, 不会误伤。
    // (触摸本身不准时, 底部条也可能点不中 —— 所以调试台还有个 'k' 命令,
    //  串口敲一下就能进校准页, 不依赖触摸。)
    if (y >= BOTTOM_Y) {
        TouchCal::open();
        ui.wakeFull();
        Buzzer::beep(40);
        Serial.println("[APP] 长按底部 → 打开触摸校准");
        return;
    }

    // 目前只定义了一个长按动作: 在功能① 任意位置长按 → 打开 WiFi 设置页。
    // 之所以放在功能①: 那是设备的"默认"界面, 用户找不到设置时最先回这里。
    if (_mode == MODE_CLOCK) {
        WifiCfg::open();
        ui.wakeFull();
        Buzzer::beep(40);       // 给一点触觉反馈(听觉), 确认长按被识别了
        Serial.println("[APP] 长按 → 打开 WiFi 设置");
    }
}

// ------------------------------------------------------------
//  应用层触摸
// ------------------------------------------------------------
// 用户点屏取消后调用: 记住"当前这个面", 之后要等真翻到别的面才恢复自动开跑
void App::_holdFlipAtCurrentFace() {
    // ⚠️ 只在朝向明确时才更新基准面。
    //    手指点屏幕时设备会轻微晃动, stableFace() 这一帧很可能返回
    //    FACE_UNKNOWN。若把 UNKNOWN 写进 _flipFace, 下一帧朝向恢复成
    //    原来的面就会被判成"变过了", hold 立刻解除 —— 取消等于没取消。
    //    已知面时用 imu 的实时值, 未知时沿用计时时记录的 _flipFace,
    //    两者都是有效的旧基准。
    FaceDir f = imu.stableFace();
    if (f != FACE_UNKNOWN) _flipFace = f;
    _flipHold = true;
    _flipPausedByFlat = false;
}

void App::handleTap(int16_t x, int16_t y) {
    if (_mode == MODE_CUSTOM) {
        if (_customRunning) {
            customPause();
            return;
        }
        if (_customDoneWait) {
            // 需求: "定时到达后 10 秒没有状态变化则自动退出"
            // → 有触摸就是"状态变化", 应当按原时长重开, 而不是停止退出。
            customRestart();
            return;
        }

        // 设置态: 60 分钟圆环表盘 (几何与 ui.cpp 的 DIAL_* / RING_* 同一套)
        //
        // 环心"开始定时"
        if (_inRect(x, y, (SCR_W - DIAL_BTN_W) / 2, DIAL_BTN_Y,
                    DIAL_BTN_W, DIAL_BTN_H)) {
            customStart();
            return;
        }

        // 圆环带: 内外各留一点容错 (环带本身只有 18px 宽, 手指按不了那么准)
        int32_t dx = (int32_t)x - RING_CX;
        int32_t dy = (int32_t)y - RING_CY;
        int32_t d2 = dx * dx + dy * dy;
        const int32_t rIn  = RING_R_IN  - 18;   // 66
        const int32_t rOut = RING_R_OUT + 36;   // 138
        if (d2 >= rIn * rIn && d2 <= rOut * rOut) {
            // atan2(dx, -dy): 0° = 12 点方向, 顺时针为正
            float ang = atan2f((float)dx, (float)-dy) * 57.2957795f;
            if (ang < 0) ang += 360.0f;
            int mins = (int)((ang + 3.0f) / 6.0f);   // 6°/分钟, 四舍五入到整分
            if (mins < 1)  mins = 60;                // 12 点整 = 60 分钟
            if (mins > 60) mins = 60;
            customSetSeconds((uint32_t)mins * 60UL);
            return;
        }
    }
    else if (_mode == MODE_FLIP) {
        // 只有点圆环内圈才响应 (防止误触整屏取消): r <= RING_R_IN-8
        int32_t dx = (int32_t)x - RING_CX;
        int32_t dy = (int32_t)y - RING_CY;
        int32_t rr = (int32_t)(RING_R_IN - 8);
        if (dx * dx + dy * dy > rr * rr) return;

        FaceDir faceNow = imu.stableFace();
        if (_flipMode == FM_RUNNING) {
            // 暂停: 冻结剩余时间, 再点一次内圈接着跑 (不重置)
            _flipMode = FM_PAUSED;
            _flipPausedByFlat = false;
            Buzzer::off();
            ui.countdownChanged();
            Serial.printf("[FLIP] 暂停, 剩余 %u ms\n", (unsigned)_flipRemain);
        } else if (_flipMode == FM_PAUSED) {
            // 平放自动暂停期间, 点内圈不改变状态: 只有恢复立放/翻面才继续
            if (_flipPausedByFlat) return;
            if (faceNow != FACE_UNKNOWN && faceNow != _flipFace) {
                // 暂停期间翻到了别的面 → 按新面重新开始
                _flipFace    = faceNow;
                _flipDurMs   = _faceDurMs(faceNow);
                _flipStartAt = millis();
                _flipRemain  = _flipDurMs;
                _flipMode    = FM_RUNNING;
                Serial.printf("[FLIP] 暂停后换面重开 %u 分钟\n",
                              FACE_MINUTES[faceNow]);
            } else {
                // 朝向没变 → 从暂停点接着跑
                _flipStartAt = millis() - (_flipDurMs - _flipRemain);
                _flipMode    = FM_RUNNING;
                Serial.println("[FLIP] 继续计时");
            }
            ui.countdownChanged();
        } else if (_flipMode == FM_RINGING || _flipMode == FM_EXIT_WAIT) {
            Buzzer::off();
            _flipMode   = FM_WAITING;
            _flipRemain = 0;
            // ⚠️ 只改回 FM_WAITING 不够: 它会"看到已知朝向就开跑", 必须记下
            //    当前面并 hold, 直到真翻到别的面才恢复自动开跑。
            _holdFlipAtCurrentFace();
            ui.countdownChanged();
            Serial.println("[FLIP] 取消, 回待命");
        }
    }
}

bool App::_inRect(int16_t px, int16_t py,
                  int16_t x, int16_t y, int16_t w, int16_t h) {
    return px >= x && px < x + w && py >= y && py < y + h;
}

// ============================================================
//  功能② 逻辑
// ============================================================
void App::_updateFlip() {
    FaceDir  face = imu.stableFace();
    uint32_t now  = millis();

    switch (_flipMode) {

    case FM_WAITING: {
        uint32_t dur = flipDurationMs();
        // 手动取消后, 要等到朝向真的变一次才重新自动开跑
        if (_flipHold) {
            // 只有"确认为另一个面"才解除 hold。
            // 不能顺手把 FACE_UNKNOWN 也算成变化 —— 人手扶着设备时朝向
            // 会频繁在 UNKNOWN 和一个已知面之间跳, 那样等于没 hold 住。
            if (face != FACE_UNKNOWN && face != _flipFace) _flipHold = false;
            break;
        }
        if (face != FACE_UNKNOWN && dur > 0 && !imu.flatStable()) {
            _flipFace    = face;
            _flipStartAt = now;
            _flipDurMs   = dur;
            _flipRemain  = dur;
            _flipMode    = FM_RUNNING;
            _flipPausedByFlat = false;
            // 等待态可能已经自动降亮度/熄屏(见 _updateIdleDim), 开跑必须点亮:
            // 否则用户翻了个面, 屏幕一片黑, 以为没反应。
            if (!display.isAwake()) {
                display.backlightFadeTo(BL_BRIGHT_DEFAULT, 250);
                ui.wakeFull();
            }
            ui.countdownChanged();
            Serial.printf("[FLIP] 开始 %u 分钟 (face=%d)\n",
                          FACE_MINUTES[face], (int)face);
        }
        break;
    }

    case FM_RUNNING: {
        // 0) 屏幕朝上/朝下平放 → 暂停; 恢复立(或其它已知面) → 继续/按新面重开
        if (imu.flatStable()) {
            uint32_t passed = now - _flipStartAt;
            _flipRemain = (passed >= _flipDurMs) ? 0 : (_flipDurMs - passed);
            _flipPausedByFlat = true;
            _flipMode = FM_PAUSED;
            Buzzer::off();
            ui.countdownChanged();
            Serial.printf("[FLIP] 屏幕朝上/朝下, 暂停, 剩余 %u ms\n", (unsigned)_flipRemain);
            break;
        }
        // 1) 翻面 → 按新朝向重开
        if (face != FACE_UNKNOWN && face != _flipFace) {
            uint32_t dur = _faceDurMs(face);
            _flipFace    = face;
            _flipStartAt = now;
            _flipDurMs   = dur;
            _flipRemain  = dur;
            Buzzer::off();
            ui.countdownChanged();
            Serial.printf("[FLIP] 翻面重开 %u 分钟 (face=%d)\n",
                          FACE_MINUTES[face], (int)face);
            break;
        }

        // 2) 倒计时
        uint32_t passed = now - _flipStartAt;
        _flipRemain = (passed >= _flipDurMs) ? 0 : (_flipDurMs - passed);

        if (_flipRemain == 0) {
            _flipMode   = FM_RINGING;
            _flipRingAt = now;
            Buzzer::on();
            display.backlightFadeTo(255, 150);
            poke();          // 响铃算"有事发生", 重置静置计时
            ui.countdownChanged();
            Serial.printf("[FLIP] 到时, 响铃 %u ms\n", (unsigned)RING_MS);
        }
        break;
    }

    case FM_PAUSED: {
        if (_flipPausedByFlat) {
            // 平放暂停: 仍平放着就继续等; 一旦恢复成非平放的已知面:
            //   同一面 → 从冻结的剩余时间继续
            //   换了别的面 → 按新面重新开始(与手动暂停期间翻面的规则一致)
            if (imu.flatStable()) break;
            if (face == FACE_UNKNOWN) break;
            _flipPausedByFlat = false;
            if (face != _flipFace) {
                uint32_t dur = _faceDurMs(face);
                _flipFace    = face;
                _flipStartAt = now;
                _flipDurMs   = dur;
                _flipRemain  = dur;
                Serial.printf("[FLIP] 平放恢复后换面, 重开 %u 分钟 (face=%d)\n",
                              FACE_MINUTES[face], (int)face);
            } else {
                _flipStartAt = now - (_flipDurMs - _flipRemain);
                Serial.printf("[FLIP] 平放恢复, 继续计时, 剩余 %u ms\n",
                              (unsigned)_flipRemain);
            }
            _flipMode = FM_RUNNING;
            ui.countdownChanged();
            break;
        }
        // 暂停时翻到别的面 → 直接按新面重新开始
        if (face != FACE_UNKNOWN && face != _flipFace) {
            uint32_t dur = _faceDurMs(face);
            _flipFace    = face;
            _flipStartAt = now;
            _flipDurMs   = dur;
            _flipRemain  = dur;
            _flipMode    = FM_RUNNING;
            ui.countdownChanged();
            Serial.printf("[FLIP] 暂停中翻面, 重开 %u 分钟 (face=%d)\n",
                          FACE_MINUTES[face], (int)face);
        }
        break;
    }

    case FM_RINGING: {
        // 响铃中平放不算暂停: 响铃必须响完, 否则会漏掉闹铃
        // 响铃中翻面 → 立即开始新计时
        if (face != FACE_UNKNOWN && face != _flipFace) {
            Buzzer::off();
            uint32_t dur = _faceDurMs(face);
            _flipFace    = face;
            _flipStartAt = now;
            _flipDurMs   = dur;
            _flipRemain  = dur;
            _flipMode    = FM_RUNNING;
            ui.countdownChanged();
            Serial.printf("[FLIP] 响铃中翻面, 重开 %u 分钟 (face=%d)\n",
                          FACE_MINUTES[face], (int)face);
            break;
        }
        if (now - _flipRingAt >= RING_MS) {
            Buzzer::off();
            _flipMode   = FM_EXIT_WAIT;
            _flipExitAt = now;
            ui.countdownChanged();
            Serial.printf("[FLIP] 响铃结束, 等 %u ms 看有没有翻面\n",
                          (unsigned)EXIT_WAIT_MS);
        }
        break;
    }

    case FM_EXIT_WAIT: {
        // 翻转 → 立刻开始新计时
        if (face != FACE_UNKNOWN && face != _flipFace) {
            uint32_t dur = _faceDurMs(face);
            _flipFace    = face;
            _flipStartAt = now;
            _flipDurMs   = dur;
            _flipRemain  = dur;
            _flipMode    = FM_RUNNING;
            ui.countdownChanged();
            Serial.printf("[FLIP] 等待期翻面, 重开 %u 分钟 (face=%d)\n",
                          FACE_MINUTES[face], (int)face);
            break;
        }
        // 超时 → 回功能①
        if (now - _flipExitAt >= EXIT_WAIT_MS) {
            Serial.println("[FLIP] 超时无翻面, 退出回功能①");
            setMode(MODE_CLOCK);
        }
        break;
    }
    }
}

// ============================================================
//  功能③ 逻辑
// ============================================================
void App::_updateCustom() {
    if (!_customRunning && !_customDoneWait) return;

    uint32_t now = millis();

    if (_customRunning && !_customRinging) {
        // 屏幕朝上/朝下平放 → 暂停(冻结剩余时间); 恢复立放 → 继续
        if (_customFlatPaused) {
            if (!imu.flatStable()) {
                _customStartAt = now - (_customDurMs - _customPauseRemainMs);
                _customFlatPaused = false;
                _customPauseRemainMs = 0;
                ui.countdownChanged();
                Serial.printf("[CUSTOM] 平放恢复, 继续计时, 剩余 %u ms\n",
                              (unsigned)(_customDurMs - (now - _customStartAt)));
            }
            return;
        }
        if (imu.flatStable()) {
            uint32_t passed = now - _customStartAt;
            _customPauseRemainMs = (passed >= _customDurMs) ? 0 : (_customDurMs - passed);
            _customFlatPaused = true;
            ui.countdownChanged();
            Serial.printf("[CUSTOM] 屏幕朝上/朝下, 暂停, 剩余 %u ms\n",
                          (unsigned)_customPauseRemainMs);
            return;
        }
        if (now - _customStartAt >= _customDurMs) {
            _customRinging = true;
            _customRingAt  = now;
            Buzzer::on();
            display.backlightFadeTo(255, 150);
            poke();          // 响铃算"有事发生", 否则静置久了会黑屏看不到"时间到"
            ui.countdownChanged();
            Serial.printf("[CUSTOM] 到时, 响铃 %u ms\n", (unsigned)RING_MS);
        }
        return;
    }

    if (_customRinging) {
        if (now - _customRingAt >= RING_MS) {
            Buzzer::off();
            _customRinging  = false;
            _customRunning  = false;
            _customDoneWait = true;
            _customExitAt   = now;
            ui.countdownChanged();
            Serial.printf("[CUSTOM] 响铃结束, 等 %u ms 看有没有状态变化\n",
                          (unsigned)EXIT_WAIT_MS);
        }
        return;
    }

    if (_customDoneWait) {
        // 需求原文: "定时到达后 10 秒没有状态变化则自动退出"
        // → "状态变化"不只是触摸, 把设备拿起来也算。
        //   (人听到响后下意识去拿, 但可能没点到屏幕, 那就该重开。)
        if (imu.lastMotionMs() != 0 &&
            (int32_t)(imu.lastMotionMs() - _customExitAt) > 0) {
            customRestart();
            return;
        }
        if (now - _customExitAt >= EXIT_WAIT_MS) {
            Serial.println("[CUSTOM] 超时无操作, 退出回功能①");
            customStop();
            setMode(MODE_CLOCK);
        }
    }
}

// ============================================================
//  静置息屏
// ============================================================
void App::_updateIdleDim() {
    // 只有"没有计时在跑"的时候才允许降亮度。
    // ⚠️ 原来这里写的是 `_mode != MODE_CLOCK` 就直接 return, 后果是:
    //    用户停在功能②「等待翻面」或功能③设置页去睡觉, 背光会一直全亮,
    //    几个小时就把电池吃干 —— 这两个界面同样是不需要常亮的静态页。
    bool counting = (_mode == MODE_FLIP &&
                     (_flipMode == FM_RUNNING || _flipMode == FM_RINGING));
    if (_mode == MODE_CUSTOM && (_customRunning || _customDoneWait)) counting = true;
    if (counting) return;

    uint32_t idle = millis() - _lastActivity;

    // 用户需求: "默认状态超过 60 秒没有动态变化 → 亮度调到最低(或关闭),
    //            检测到有人拿起(姿态变化) → 恢复 normal"
    // 因此分三级, 而不是 60 秒一刀切关屏:
    //   30s  → 降到 BL_BRIGHT_DIM (省电, 但仍能看清时间)
    //   60s  → 降到 BL_BRIGHT_NIGHT (最低可见, 夜里不刺眼)
    //   300s → 完全关闭 (最省电; 拿起/触摸靠 IMU 和触摸中断唤醒)
    //
    // ⚠️ 但"完全关闭"是有前提的: 必须至少还有一种唤醒手段可用。
    //    调试阶段经常只接了屏幕, 触摸和 IMU 都没接 —— 这时若照样把
    //    背光关掉, 屏幕就永远黑着, 只能拔电重插, 很容易被误判成"烧挂了"。
    //    所以这里先问一句能不能唤醒, 不能就停在最暗档, 绝不彻底关灯。
    bool canWake = touch.ready() || imu.ready();

    if (idle >= IDLE_SLEEP_MS && canWake) {
        if (!display.isOff()) display.backlight(0);
    } else if (idle >= IDLE_DIM_MS) {
        if (display.backlightDuty() > BL_BRIGHT_NIGHT)
            display.backlightFadeTo(BL_BRIGHT_NIGHT, 800);
    } else if (idle >= IDLE_DIM_MS / 2) {
        if (display.backlightDuty() > BL_BRIGHT_DIM)
            display.backlightFadeTo(BL_BRIGHT_DIM, 600);
    }
}
