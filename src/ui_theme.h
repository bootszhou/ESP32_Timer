/**
 * ============================================================
 *  ui_theme.h — 配色 / 布局常量
 * ============================================================
 *  深色底 + 高对比大字号, 这是桌面时钟的经典做法:
 *  夜间不刺眼, 白天近距离可读性高。
 * ============================================================
 */
#pragma once

#include <stdint.h>

// ---------- 配色 (RGB565) ----------
#define COL_BG          0x0000   // 纯黑背景
#define COL_BG_CARD     0x18E3   // 深灰卡片 (#1C1C1C 附近)
#define COL_FG          0xFFFF   // 主文字 白
#define COL_FG_DIM      0x8410   // 次要文字 灰
#define COL_ACCENT      0x2D7F   // 主色 青蓝 (#2A8FFF 附近)
#define COL_ACCENT2     0xFD20   // 强调 橙 (#FFA500)
#define COL_OK          0x07E0   // 绿
#define COL_WARN        0xFD20   // 橙
#define COL_DANGER      0xF800   // 红
#define COL_RING        0xFB20   // 响铃时的暖黄

// ---------- 功能② 每个面对应的颜色 (让用户一眼区分) ----------
static const uint16_t FACE_COLORS[5] = {
    0x8410,   // UNKNOWN 灰
    0x2D7F,   // UP     青蓝
    0x07E0,   // DOWN   绿
    0xFD20,   // LEFT   橙
    0xF81F    // RIGHT  洋红
};

// ---------- 布局 (240x320 竖屏) ----------
#define SCR_W   240
#define SCR_H   320

// 状态栏
#define STATUS_H        24
// 主区域
#define MAIN_Y          28
// 底部功能指示条: 上面一行小圆点 + 下面的功能名
// ⚠️ 原来 BOTTOM_H=22 装不下 16px 中文, 圆点(cx,309)会和文字(296..312)叠在一起,
//    所以加高到 34: 圆点 cy=294(290..298), 文字 y=300(300..316), 互不干扰。
#define BOTTOM_H        34
#define BOTTOM_Y        (SCR_H - BOTTOM_H)      // 286
#define DOT_CY          (BOTTOM_Y + 8)          // 294
#define MODE_NAME_Y     300

// ---------- 功能③ 设置页布局 ----------
// 这些常量被 ui.cpp 绘制和 app.cpp 触摸判定共用, 改一处两边同时生效,
// 避免"画的位置和点的位置对不上"这种最难查的问题。
// 可用竖向空间: MAIN_Y(28) .. BOTTOM_Y(286), 共 258px。
//   大数字 36..72 / 步进 78..110 / 预设 116..210 / 清零 216..244 / 开始 248..280
#define CS_TIME_CY      54      // 大数字中心 y
#define CS_TIME_BAND    36      // 大数字带高度 (FONT_TIME_BIG=32px)
#define CS_STEP_Y       78      // 步进按钮行 (4 个)
#define CS_STEP_H       32
#define CS_PRE_Y0       116     // 快捷预设第一行
#define CS_PRE_H        28
#define CS_PRE_GAP_Y    5
#define CS_ACT_Y        216     // 清零按钮
#define CS_ACT_H        28
#define CS_START_Y      248     // 开始按钮
#define CS_START_H      32
#define CS_START_W      140
#define CS_BTN_X0       10      // 4 列按钮: 10/68/126/184, 宽 52 间距 6
#define CS_BTN_W        52
#define CS_BTN_GAP      6

// ---------- 字号 ----------
#define FONT_TIME_HUGE  7    // 内置 7 号字 ≈ 48px 高
#define FONT_TIME_BIG   6
#define FONT_LABEL      4
#define FONT_SMALL      2

// ---------- WiFi 设置页布局 ----------
// 240x320 竖屏要塞下 50 个软键盘按键, 只能挤。竖向空间:
//   标题 30..46 / 两行输入框 50..94 / 键盘 100..218 / 按钮 224..252 / 提示 256..272
#define WS_TITLE_Y      30
#define WS_SSID_LABEL_Y 54
#define WS_SSID_BOX_Y   50
#define WS_PWD_LABEL_Y  80
#define WS_PWD_BOX_Y    76
#define WS_BOX_H        20
#define WS_BOX_X        52      // 输入框左边(左边留给"名称"/"密码"标签)
#define WS_BOX_W        (SCR_W - WS_BOX_X - 8)   // 180
#define WS_KB_Y0        100
#define WS_KEY_H        22
#define WS_KEY_GAP      2
#define WS_KEY_W        22
#define WS_KEY_STEP     (WS_KEY_W + 1)   // 22+1=23
#define WS_KEY_X0       5
#define WS_BTN_Y        224
#define WS_BTN_H        28

// 键盘行数(第 5 行是 大写/空格/删除, 宽度按"单元"算)
#define WS_KB_ROWS      5

// ============================================================
//  UI 重设计 (照 UI-1.png / UI-2.png) 新增常量 — 只增不改
//  旧量继续给 wifisetting.cpp / touchcal.cpp / app.cpp 用。
// ============================================================

// ---------- OLED 深色配色 (RGB565) ----------
#define COL_WHITE       0xFFFF
#define COL_CYAN        0x07FF   // UI-1 大时间 青色
#define COL_CYAN_DIM    0x0410   // 青色暗版(未点亮段)
#define COL_YELLOW      0xFFE0   // 太阳 / 天气图标
#define COL_ORANGE      0xFD20   // PM 徽标 / 渐变末端
#define COL_RED         0xF800
#define COL_GREEN       0x07E0
#define COL_LIME        0xBFE0   // 黄绿
#define COL_BLUE        0x001F
#define COL_CARD        0x1082   // 卡片底 (近黑蓝灰)
#define COL_CARD_EDGE   0x2104
#define COL_TRACK       0x18E3   // 数据条轨道(深灰)
#define COL_SEG_OFF     0x1082   // 分段环"已过去"的暗段

// ---------- 功能① 时钟页布局 (UI-1) ----------
#define CLK_WX_HEAD_Y   34      // 今天/明天/后天 表头
#define CLK_WX_ICON_CY  66      // 天气图标中心
#define CLK_WX_TMAX_Y   90      // 最高温
#define CLK_WX_LINE_Y   108     // 天气卡下分隔线
#define CLK_TIME_CY     152     // 七段 HH:MM 中心
#define CLK_PM_X        196     // AM/PM 徽标
#define CLK_PM_Y        128
#define CLK_PM_W        34
#define CLK_PM_H        18
#define CLK_SEC_X       232     // 秒 (TR_DATUM)
#define CLK_SEC_Y       170
#define CLK_DATE_Y      198     // 8月16日 周五
#define CLK_BAR1_Y      224     // 温度数据条
#define CLK_BAR2_Y      254     // 湿度数据条
#define CLK_BAR_X       40
#define CLK_BAR_W       150
#define CLK_BAR_H       10

// ---------- 功能②③ 计时页分段环 (UI-2) ----------
#define RING_CX         120
#define RING_CY         150
#define RING_R_OUT      102
#define RING_R_IN       84
#define RING_SEGMENTS   36      // 每段 10°, 留 2° 间隙
#define RING_TIME_CY    142     // 环内七段大数字中心
#define RING_STATUS_Y   184     // 环内状态文字
#define RING_GLYPH_R    116     // 环周小图标半径

// ---------- 功能③ 设置页: 深色卡片风 ----------
// ⚠️ CS_* 命中坐标绝对不动 (app.cpp:357-392 用同一套坐标判定点击)。
//    这里只加"外观用"的颜色/圆角, 不改任何几何。
#define CS_BTN_RADIUS   8
#define CS_PRE_RADIUS   8
#define CS_START_RADIUS 10

// ============================================================
//  底部三段式功能条 (替代原来的三个小圆点)
//  每个格子 80x34, 命中面积是圆点的 20 倍以上
// ============================================================
#define TAB_Y           BOTTOM_Y        // 286
#define TAB_H           BOTTOM_H        // 34
#define TAB_W           (SCR_W / 3)     // 80
#define COL_TAB_ON      0x4C17          // 选中: 蓝 (仿 UI 稿 #4A80B8)
#define COL_TAB_EDGE    0x18C3          // 格子边框

// ============================================================
//  功能③ 圆环选时 (60 分钟表盘)
//  几何与功能② 的 RING_* 完全一致 → 两页切换时圆环不会跳
// ============================================================
// ⚠️ 环内可用区只到 r=82 (环内边缘 84 再留 2px 缝), 这一竖条里的三样东西
//    必须按"提示 16px / 数字 48px / 按钮 30px"排开, 相邻留 8px 以上,
//    否则提示语会和七段数字的顶段叠在一起。
//    实机图: 提示 96..112 + 数字 106..154 重叠了 6px。
#define DIAL_HINT_Y     91      // 环内顶部提示语 (91..107)
#define DIAL_TIME_CY    140     // 环内七段大数字中心 (116..164)
#define DIAL_BTN_Y      172     // 环心"开始定时"按钮 (172..202)
#define DIAL_BTN_W      120
#define DIAL_BTN_H      30
#define DIAL_LABEL_R    112     // 环外 60/15/30/45 刻度标签半径
