/**
 * ============================================================
 *  touchcal.cpp — 四点触摸校准 (屏幕十字线引导)
 * ============================================================
 */
#include "touchcal.h"
#include "ui_theme.h"
#include "ui_font_cn.h"   // FONT_CN_H
#include "display.h"
#include "touch.h"
#include "buzzer.h"
#include "ui.h"          // cnText / cnTextCenter / cnTextWidth
#include "wifisetting.h" // 打开本页时踢掉 WiFi 页
#include <TFT_eSPI.h>
#include <Arduino.h>
#include <stdlib.h>

namespace TouchCal {

// ---------- 状态 ----------
static bool s_open  = false;
static bool s_dirty = true;

// 四个目标点。位置就是屏幕上画十字线的地方, 用户看着点。
// 为什么留 30px 边距: 手指有面积, 贴在屏幕最边缘点容易点到边框上,
// 采样会偏; 而且校准只要 4 个点能覆盖整个量程就够了。
struct Target { int16_t x, y; };
static const Target s_tgt[4] = {
    {  30,  70 },   // 左上
    { 210,  70 },   // 右上
    {  30, 250 },   // 左下
    { 210, 250 },   // 右下
};

struct RawPt { uint16_t rx = 0, ry = 0; bool ok = false; };
static RawPt s_pts[4];
static uint8_t s_idx  = 0;      // 当前要点第几个 (0..3), 4 = 采完
static bool    s_done = false;  // 四点采完, 显示结果等用户确认
static char    s_msg[48] = "";

// 拟合结果
static float s_linAX = 1.0f, s_linBX = 0.0f;
static float s_linAY = 1.0f, s_linBY = 0.0f;
static bool  s_swap = false;

// ---------- 绘制辅助 ----------
static TFT_eSPI& tft() { return display.tft(); }

static void drawCross(int16_t cx, int16_t cy, uint16_t col, uint16_t bg) {
    // 十字线 + 一个圈: 光有十字在 240x320 的屏上偏细, 加个圈好瞄。
    const int16_t arm = 13;
    tft().drawFastHLine(cx - arm, cy, arm * 2 + 1, col);
    tft().drawFastVLine(cx, cy - arm, arm * 2 + 1, col);
    tft().drawCircle(cx, cy, arm - 4, col);
    // 中心留 3px 小方洞, 提示"精确点这里"
    tft().fillRect(cx - 1, cy - 1, 3, 3, bg);
}

static void drawCheck(int16_t cx, int16_t cy) {
    // 已采到的点: 画个绿色对勾, 让用户知道这个点收下了
    const int16_t r = 11;
    tft().drawLine(cx - r, cy, cx - 3, cy + r - 3, COL_OK);
    tft().drawLine(cx - 3, cy + r - 3, cx + r, cy - r, COL_OK);
    tft().drawCircle(cx, cy, r + 3, COL_OK);
}

// 判断采集到的四点是否可用, 并拟合出映射。
//
// ⚠️ 这里曾经的做法是: 把四点里"左上那个 raw"当成"屏幕 x=0", "右上那个
//    raw"当成"屏幕 x=239", 然后线性插值。那是错的 —— 四个十字是画在
//    离屏幕边 30px 的地方(手指有面积, 贴边采样必然偏), 不是画在角上。
//    直接当边界用, 等于把量程放大了 240/(214-47)=1.44 倍, 于是:
//      校准页上四个十字点得准(那正是拟合用的点),
//      一进验证页就整体往外撑 —— 顶部点一下, 准星跑到上面 60 多像素处。
//    正确做法是带上"这个采样点本来应该在屏幕哪个坐标", 做最小二乘拟合:
//      screenX = ax * u + bx
//      screenY = ay * v + by
//    四点拟合还顺带把单次点击的抖动平摊掉(实测同一角连点两次 raw X
//    能差 41 个单位, 取边界会被某一次带偏)。
static bool computeCalib() {
    // ---- 判断 XY 是否互换 ----
    // 从"左上"点移到"右上"点, 屏幕 X 变了 180px。
    // 哪一路 raw 变化大, 哪一路就是屏幕 X。
    // 这样不需要用户去猜 TP_SWAP_XY, 也不需要预先知道面板分辨率。
    int32_t dxx = abs((int32_t)s_pts[1].rx - (int32_t)s_pts[0].rx);
    int32_t dyy = abs((int32_t)s_pts[1].ry - (int32_t)s_pts[0].ry);
    s_swap = (dyy > dxx);

    float u[4], v[4];
    for (int i = 0; i < 4; i++) {
        u[i] = s_swap ? (float)s_pts[i].ry : (float)s_pts[i].rx;
        v[i] = s_swap ? (float)s_pts[i].rx : (float)s_pts[i].ry;
    }

    // 屏幕整体转 180°(UI_ROTATE_180)时, 用户看到的"左上十字"物理上在面板右下。
    // 拟合统一在"面板原生坐标"里做, 再由 Touch::_map() 的 180° 步骤转回显示坐标,
    // 这样以后重做校准也不会被转两遍。
    float tx[4], ty[4];
    for (int i = 0; i < 4; i++) {
        tx[i] = UI_ROTATE_180 ? (float)(SCR_W - 1 - s_tgt[i].x) : (float)s_tgt[i].x;
        ty[i] = UI_ROTATE_180 ? (float)(SCR_H - 1 - s_tgt[i].y) : (float)s_tgt[i].y;
    }

    // ---- 量程检查 ----
    float umin = u[0], umax = u[0], vmin = v[0], vmax = v[0];
    for (int i = 1; i < 4; i++) {
        if (u[i] < umin) umin = u[i];
        if (u[i] > umax) umax = u[i];
        if (v[i] < vmin) vmin = v[i];
        if (v[i] > vmax) vmax = v[i];
    }
    float du = umax - umin;
    float dv = vmax - vmin;
    if (du < 40.0f || dv < 40.0f) {
        snprintf(s_msg, sizeof(s_msg), "量程太小 du=%.0f dv=%.0f, 重点一遍",
                 (double)du, (double)dv);
        Serial.printf("[TCA] 校准失败: du=%.0f dv=%.0f\n", (double)du, (double)dv);
        return false;
    }

    // ---- 最小二乘拟合 ----
    // 四点里 x 只有两个取值(左 30 / 右 210), y 也只有两个(上 70 / 下 250),
    // 所以拟合退化成一个"两点连线", 每两点各自求一次再平均, 效果等价且
    // 不需要解 2x2 正规方程。
    //   sx = Σ(u-ū)(X-X̄) / Σ(u-ū)²
    float ax, bx, ay, by;
    {
        float ubar = 0, vbar = 0, xbar = 0, ybar = 0;
        for (int i = 0; i < 4; i++) {
            ubar += u[i];
            vbar += v[i];
            xbar += tx[i];
            ybar += ty[i];
        }
        ubar /= 4.0f;  vbar /= 4.0f;
        xbar /= 4.0f;  ybar /= 4.0f;

        float numX = 0, denX = 0, numY = 0, denY = 0;
        for (int i = 0; i < 4; i++) {
            float du2 = u[i] - ubar;
            float dv2 = v[i] - vbar;
            numX += du2 * (tx[i] - xbar);
            denX += du2 * du2;
            numY += dv2 * (ty[i] - ybar);
            denY += dv2 * dv2;
        }
        if (denX < 1.0f || denY < 1.0f) {
            snprintf(s_msg, sizeof(s_msg), "采样点挤在一起, 重点一遍");
            return false;
        }
        ax = numX / denX;
        bx = xbar - ax * ubar;
        ay = numY / denY;
        by = ybar - ay * vbar;
    }

    // ---- 残差检查 ----
    // 单点歪得离谱时, 拟合线会被拉偏, 光看量程查不出来。这里看每个采样点
    // 拟合后的预测值离它应有位置差多少, 超过 12px 就认为那一下点歪了。
    for (int i = 0; i < 4; i++) {
        float px = ax * u[i] + bx;
        float py = ay * v[i] + by;
        float ex = px - tx[i];
        float ey = py - ty[i];
        if (ex < 0) ex = -ex;
        if (ey < 0) ey = -ey;
        if (ex > 14.0f || ey > 14.0f) {
            snprintf(s_msg, sizeof(s_msg), "第%d点偏差大(%.0f,%.0f), 重点一遍",
                     i + 1, (double)ex, (double)ey);
            Serial.printf("[TCA] 校准失败: p%d 残差=(%.1f,%.1f)\n",
                          i, (double)ex, (double)ey);
            return false;
        }
    }

    s_linAX = ax; s_linBX = bx;
    s_linAY = ay; s_linBY = by;
    return true;
}

static void drawResult() {
    int16_t y = 108;
    tft().setTextFont(FONT_SMALL);
    tft().setTextDatum(TL_DATUM);

    char buf[40];
    snprintf(buf, sizeof(buf), "x = %.3f*u %+.1f", (double)s_linAX, (double)s_linBX);
    tft().setTextColor(COL_FG, COL_BG);
    tft().drawString(buf, 20, y);
    y += 14;

    snprintf(buf, sizeof(buf), "y = %.3f*v %+.1f", (double)s_linAY, (double)s_linBY);
    tft().drawString(buf, 20, y);
    y += 14;

    snprintf(buf, sizeof(buf), "swap=%d", (int)s_swap);
    tft().drawString(buf, 20, y);

    cnTextCenter("点任意处试准不准", SCR_W / 2, 168, COL_FG_DIM, COL_BG, 1);
}

// 验证用的准星: 用户点一下, 就在他点的位置画个十字 + 同心圆。
// 为什么值得画: 校准准不准, 看四个数字是完全看不出来的 —— 必须
// "点哪儿、屏上立刻在哪儿出现记号" 才直观。点偏了立刻能看出来。
static void drawVerifyMark(int16_t cx, int16_t cy) {
    tft().drawFastHLine(cx - 9, cy, 19, COL_OK);
    tft().drawFastVLine(cx, cy - 9, 19, COL_OK);
    tft().drawCircle(cx, cy, 6, COL_ACCENT2);
}

static void drawButtons() {
    const int16_t by = 286, bh = 26, bw = 96;
    // 重来 (左)
    tft().drawRoundRect(18, by, bw, bh, 6, COL_FG_DIM);
    cnTextCenter("重来", 18 + bw / 2, by + (bh - FONT_CN_H) / 2, COL_FG_DIM, COL_BG, 1);
    // 保存 (右)
    tft().fillRoundRect(SCR_W - 18 - bw, by, bw, bh, 6, COL_ACCENT);
    cnTextCenter("保存", SCR_W - 18 - bw / 2, by + (bh - FONT_CN_H) / 2,
                 COL_BG, COL_ACCENT, 1);
}

// ---------- 对外接口 ----------
void open() {
    // 两个全屏独占页(本页 / WiFi 设置页)可能都被打开 —— 比如先长按进了
    // WiFi 设置, 串口又敲了 'k'。那样两边的 active() 都返回 true,
    // Ui::render 只会画排在前面那个, 但 App 的独占分支又放行了两者,
    // 触摸事件归谁全看判断顺序, 会出现"画的是校准页、点的却是键盘"。
    // 这里互相踢掉, 保证同一时刻只有一个独占页。
    if (WifiCfg::active()) WifiCfg::close();

    s_open  = true;
    s_dirty = true;
    s_idx   = 0;
    s_done  = false;
    s_msg[0] = 0;
    for (int i = 0; i < 4; i++) s_pts[i].ok = false;
    Serial.println("[TCA] 打开触摸校准页");
}


void close() {
    s_open = false;
    Serial.println("[TCA] 关闭触摸校准页");
}

bool active() { return s_open; }

void render(bool force) {
    if (!s_open) return;
    if (!s_dirty && !force) return;
    s_dirty = false;

    tft().fillScreen(COL_BG);

    // ---- 标题 ----
    cnTextCenter("触摸校准", SCR_W / 2, 6, COL_FG, COL_BG, 1);

    // ---- 提示 / 进度 ----
    tft().setTextFont(FONT_SMALL);
    tft().setTextDatum(TL_DATUM);

    if (!s_done) {
        char buf[32];
        snprintf(buf, sizeof(buf), "%u / 4", (unsigned)(s_idx + 1 > 4 ? 4 : s_idx + 1));
        tft().setTextColor(COL_ACCENT, COL_BG);
        tft().drawString(buf, SCR_W - 40, 8);

        const char* what[4] = { "点左上", "点右上", "点左下", "点右下" };
        if (s_idx < 4) {
            cnTextCenter(what[s_idx], SCR_W / 2, 30, COL_ACCENT2, COL_BG, 1);
        }

        // ---- 四个十字 ----
        for (int i = 0; i < 4; i++) {
            if (s_pts[i].ok) {
                drawCheck(s_tgt[i].x, s_tgt[i].y);
            } else {
                // 当前要点的那个用亮色 + 更粗的提示, 其余的暗一点
                uint16_t c = (i == (int)s_idx) ? COL_ACCENT2 : COL_FG_DIM;
                drawCross(s_tgt[i].x, s_tgt[i].y, c, COL_BG);
            }
        }
    } else {
        cnTextCenter("校准完成, 点任意处验证", SCR_W / 2, 30, COL_OK, COL_BG, 1);
        drawResult();
        drawButtons();
    }

    // ---- 底部提示 ----
    if (s_msg[0]) {
        tft().setTextColor(COL_DANGER, COL_BG);
        tft().drawString(s_msg, 4, 268);
    }
}

bool onTap(int16_t x, int16_t y) {
    if (!s_open) return false;

    if (!s_done) {
        // 采样。注意这里记的是**原始坐标** touch.rawX/rawY, 不是映射后的 ——
        // 映射正是我们要算的东西, 拿映射后的值来校准会自己咬自己。
        if (s_idx >= 4) return true;
        // ⚠️ 用 pressRawX/Y 而不是 rawX/Y。
        //    本函数是在**抬手**时被调用的(App 的 justReleased 分支), 而
        //    rawX/rawY 每 20ms 刷新一次, 抬手那一刻记到的是"手指滑到的
        //    位置"。手指按在屏上抬手前必然会滑 1-3mm, 四个角各偏一点,
        //    算出来的 u/v 边界就整体缩一圈 —— 表现为"边缘点不准, 中间还行"。
        s_pts[s_idx].rx = touch.pressRawX();
        s_pts[s_idx].ry = touch.pressRawY();
        s_pts[s_idx].ok = true;
        Serial.printf("[TCA] p%u raw=(%u,%u) 目标=(%d,%d) 实际点=(%d,%d)\n",
                      (unsigned)s_idx, s_pts[s_idx].rx, s_pts[s_idx].ry,
                      s_tgt[s_idx].x, s_tgt[s_idx].y, x, y);
        s_idx++;
        Buzzer::beep(30);
        if (s_idx >= 4) {
            if (computeCalib()) {
                s_done = true;
                // 立刻生效, 好让用户马上能验证准不准
                touch.setCalibLinear(s_linAX, s_linBX, s_linAY, s_linBY, s_swap);
            } else {
                s_idx = 0;
                for (int i = 0; i < 4; i++) s_pts[i].ok = false;
            }
        }
        s_dirty = true;
        return true;
    }

    // ---- 已完成: 两个按钮 ----
    const int16_t by = 286, bh = 26, bw = 96;

    // 按钮区以外的点击 = 验证准星: 就地画个记号, 让用户看"点这里,
    // 记号是不是正好落在手指下面"。这个比任何数字都好判断。
    if (y < by) {
        drawVerifyMark(x, y);
        Buzzer::beep(20);
        return true;
    }

    if (y >= by && y <= by + bh) {
        if (x >= 18 && x <= 18 + bw) {          // 重来
            s_idx = 0; s_done = false; s_msg[0] = 0;
            for (int i = 0; i < 4; i++) s_pts[i].ok = false;
            s_dirty = true;
            Buzzer::beep(30);
            return true;
        }
        if (x >= SCR_W - 18 - bw && x <= SCR_W - 18) {   // 保存
            touch.saveCalib();
            Buzzer::beep(60);
            Serial.println("[TCA] 校准已保存, 关闭校准页");
            // 直接关: 校准已经生效(采完第四点就 setCalibQuad 过了),
            // 留在页面上也不会更准, 早点回主界面让用户实际点两下验证。
            close();
            return true;
        }
    }
    return true;   // 其它点击在页面内一律吃掉, 不漏给底层
}

}  // namespace TouchCal
