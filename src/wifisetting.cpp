/**
 * ============================================================
 *  wifisetting.cpp — 屏上输入 WiFi 名称/密码
 * ============================================================
 *  界面 (240x320):
 *    标题
 *    名称 [_______________]
 *    密码 [_______________]
 *    软键盘 (数字 / qwerty / 符号, 大小写切换)
 *    [保存]  [取消]
 *
 *  按键布局是"算出来"的, 不是一张大表 —— 这样以后改字号/改屏幕尺寸
 *  只要动 ui_theme.h 里的 WS_* 常量, 绘制和触摸判定会同时跟着变,
 *  不会出现"画的位置和点的位置对不上"。
 * ============================================================
 */
#include "wifisetting.h"

#include "config.h"
#include "display.h"
#include "touchcal.h"   // 打开本页时踢掉校准页
#include "secrets.h"
#include "ui.h"          // cnText / cnTextCenter / cnTextWidth
#include "ui_theme.h"

#include <Arduino.h>
#include <Preferences.h>
#include <TFT_eSPI.h>
#include <string.h>

namespace {

const char* NVS_NS = "wifi";
const char* K_SSID = "ssid";
const char* K_PWD  = "pwd";
const char* K_N    = "n";      // 列表长度; 键存在(哪怕为 0)即表示"列表已初始化"

constexpr size_t SSID_MAX = 32;
constexpr size_t PWD_MAX  = 64;
constexpr uint8_t MAX_NETS = WIFI_MAX_SAVED;

// 设置页里正在编辑的内容 (点"保存"才会进列表, 点"取消"直接丢弃)
char s_editSsid[SSID_MAX + 1] = {0};
char s_editPwd[PWD_MAX + 1]   = {0};

// 已保存的网络列表: 下标 0 = 最近保存/优先, 依次向后
char    s_ssid[MAX_NETS][SSID_MAX + 1] = {{0}};
char    s_pwd [MAX_NETS][PWD_MAX  + 1] = {{0}};
uint8_t s_count = 0;

bool     s_active  = false;
bool     s_pending = false;   // 保存后待上层重连
bool     s_dirty   = true;    // 页面内容变了才重画(否则整屏 fillScreen 每秒上千次 → 闪)
bool     s_upper   = false;
uint8_t  s_field   = 0;       // 0 = 名称, 1 = 密码
uint32_t s_msgAt   = 0;
char     s_msg[48] = {0};

// ---------------- 软键盘 ----------------
enum : uint8_t { KA_CHAR = 0, KA_SHIFT, KA_BACK, KA_SPACE };

struct Key {
    const char* label;   // 非字符键的文字
    uint8_t     action;
    char        ch;      // 字符键的小写形式
    int16_t     x, y, w, h;
};

Key     s_keys[48];
uint8_t s_keyCount = 0;

void addCharRow(const char* chars, int16_t y, int16_t x0) {
    int16_t x = x0;
    for (const char* p = chars; *p; ++p) {
        Key& k = s_keys[s_keyCount++];
        k.label  = nullptr;
        k.action = KA_CHAR;
        k.ch     = *p;
        k.x = x; k.y = y; k.w = WS_KEY_W; k.h = WS_KEY_H;
        x += WS_KEY_STEP;
    }
}

void addSpecial(const char* label, uint8_t act, int16_t x, int16_t y, int16_t w) {
    Key& k = s_keys[s_keyCount++];
    k.label  = label;
    k.action = act;
    k.ch     = 0;
    k.x = x; k.y = y; k.w = w; k.h = WS_KEY_H;
}

void buildKeyboard() {
    s_keyCount = 0;
    const int16_t y0  = WS_KB_Y0;
    const int16_t dy  = WS_KEY_H + WS_KEY_GAP;   // 22 + 2 = 24

    // 第 1 行: 数字 (WiFi 密码里数字最多, 放最上面最省手指移动)
    addCharRow("1234567890", y0 + 0 * dy, WS_KEY_X0);

    // 第 2 行: qwertyuiop 十个字母, 正好铺满
    addCharRow("qwertyuiop", y0 + 1 * dy, WS_KEY_X0);

    // 第 3 行: asdfghjkl 九个, 居中
    {
        const int16_t rowW = 9 * WS_KEY_STEP - WS_KEY_GAP;
        addCharRow("asdfghjkl", y0 + 2 * dy, (SCR_W - rowW) / 2);
    }

    // 第 4 行: [大小写] zxcvbnm [退格]
    {
        const int16_t y  = y0 + 3 * dy;
        const int16_t bw = 32;
        addSpecial("Aa", KA_SHIFT, 7, y, bw);
        int16_t x = 7 + bw + 2;
        for (const char* p = "zxcvbnm"; *p; ++p) {
            Key& k = s_keys[s_keyCount++];
            k.label = nullptr; k.action = KA_CHAR; k.ch = *p;
            k.x = x; k.y = y; k.w = WS_KEY_W; k.h = WS_KEY_H;
            x += WS_KEY_STEP;
        }
        addSpecial("<-", KA_BACK, 240 - 7 - bw, y, bw);
    }

    // 第 5 行: 常用符号 + 空格
    {
        const int16_t y = y0 + 4 * dy;
        addCharRow("._-@:/", y, 7);
        int16_t x = 7 + 6 * WS_KEY_STEP + 3;
        addSpecial("空格", KA_SPACE, x, y, SCR_W - 7 - x);
    }
}

// ---------------- 缓冲读写 ----------------
char*  curBuf() { return (s_field == 0) ? s_editSsid : s_editPwd; }
size_t curMax() { return (s_field == 0) ? SSID_MAX : PWD_MAX; }
const char* fieldName(uint8_t f) { return (f == 0) ? "名称" : "密码"; }

void setMsg(const char* m) {
    strncpy(s_msg, m, sizeof(s_msg) - 1);
    s_msg[sizeof(s_msg) - 1] = 0;
    s_msgAt = millis();
    s_dirty = true;
}

void insertChar(char c) {
    char*  b   = curBuf();
    size_t len = strlen(b);
    if (len >= curMax()) return;
    b[len]     = c;
    b[len + 1] = 0;
    s_dirty    = true;
}

void backspace() {
    char*  b   = curBuf();
    size_t len = strlen(b);
    if (len > 0) { b[len - 1] = 0; s_dirty = true; }
}

String keySsid(uint8_t i) { return String("ssid") + (unsigned)i; }
String keyPwd(uint8_t i)  { return String("pwd")  + (unsigned)i; }

// 把整个列表写回 NVS (同时同步 "ssid"/"pwd" = 第 0 项, 兼容旧格式)
void persistAll() {
    Preferences p;
    p.begin(NVS_NS, false);
    p.putUInt(K_N, (uint32_t)s_count);
    for (uint8_t i = 0; i < MAX_NETS; i++) {
        String ks = keySsid(i), kp = keyPwd(i);
        if (i < s_count) {
            p.putString(ks.c_str(), s_ssid[i]);
            p.putString(kp.c_str(), s_pwd[i]);
        } else {
            // ⚠️ 先 isKey() 再 remove(): 对不存在的键 remove 会刷
            //    `nvs_erase_key fail: ssidN NOT_FOUND` 红字, 看着像出错
            if (p.isKey(ks.c_str())) p.remove(ks.c_str());
            if (p.isKey(kp.c_str())) p.remove(kp.c_str());
        }
    }
    p.putString(K_SSID, s_count ? s_ssid[0] : "");
    p.putString(K_PWD,  s_count ? s_pwd[0]  : "");
    p.end();
}

void loadFromNvs() {
    s_count = 0;
    for (uint8_t i = 0; i < MAX_NETS; i++) { s_ssid[i][0] = 0; s_pwd[i][0] = 0; }

    Preferences p;
    p.begin(NVS_NS, false);          // 读写打开: 首次会自动建命名空间,
                                     // 用只读打开会刷一条 nvs_open failed
    // ⚠️ 必须先 isKey() 再 getString()。直接 getString("ssid","") 读取一个
    //    不存在的键, NVS 会打红字 `nvs_get_str len fail: ssid NOT_FOUND`,
    //    首次上电必现 —— 看着像出错, 其实只是"从没存过"。
    bool migrated = false;
    bool haveList = p.isKey(K_N);
    if (haveList) {
        uint32_t n = p.getUInt(K_N, 0);
        if (n > MAX_NETS) n = MAX_NETS;
        uint8_t out = 0;
        for (uint8_t i = 0; i < n; i++) {
            String ks = keySsid(i), kp = keyPwd(i);
            String a, b;
            if (p.isKey(ks.c_str())) a = p.getString(ks.c_str(), "");
            if (p.isKey(kp.c_str())) b = p.getString(kp.c_str(), "");
            if (a.length() == 0) continue;
            strncpy(s_ssid[out], a.c_str(), SSID_MAX); s_ssid[out][SSID_MAX] = 0;
            strncpy(s_pwd[out],  b.c_str(), PWD_MAX);  s_pwd[out][PWD_MAX]   = 0;
            out++;
        }
        s_count = out;
        Serial.printf("[WCFG] 从 NVS 读到 %u 个已保存 WiFi\n", (unsigned)s_count);
    } else {
        // 没有列表键: 可能是旧固件存过单组 "ssid"/"pwd", 也可能从来没配过
        String a, b;
        if (p.isKey(K_SSID)) a = p.getString(K_SSID, "");
        if (p.isKey(K_PWD))  b = p.getString(K_PWD,  "");
        if (a.length() > 0) {
            strncpy(s_ssid[0], a.c_str(), SSID_MAX); s_ssid[0][SSID_MAX] = 0;
            strncpy(s_pwd[0],  b.c_str(), PWD_MAX);  s_pwd[0][PWD_MAX]   = 0;
            s_count = 1;
            migrated = true;
            Serial.printf("[WCFG] 旧版单组 WiFi 凭据迁移为列表: %s\n", s_ssid[0]);
        } else {
            // 从来没有 NVS 值 → 用编译期默认值, 用户第一次开箱就能用
            strncpy(s_ssid[0], WIFI_SSID,     SSID_MAX); s_ssid[0][SSID_MAX] = 0;
            strncpy(s_pwd[0],  WIFI_PASSWORD, PWD_MAX);  s_pwd[0][PWD_MAX]   = 0;
            s_count = 1;
            Serial.printf("[WCFG] 使用 secrets.h 默认值: %s\n", s_ssid[0]);
        }
    }
    p.end();
    if (migrated) persistAll();
    if (s_count == 0) Serial.println("[WCFG] 已保存网络数为 0 (尚未配置或已全部清除)");
    for (uint8_t i = 0; i < s_count; i++)
        Serial.printf("[WCFG] 已保存网络[%u]: %s\n", (unsigned)i, s_ssid[i]);
}

// ---------------- 绘制 ----------------
void drawField(uint8_t idx, int16_t y) {
    TFT_eSPI& t = display.tft();
    const bool  on  = (s_field == idx);
    const char* val = (idx == 0) ? s_editSsid : s_editPwd;

    // 标签 ("名称" / "密码")
    cnText(fieldName(idx), 8, y + 2, on ? COL_ACCENT : COL_FG_DIM, COL_BG);

    // 输入框
    t.drawRoundRect(WS_BOX_X, y, WS_BOX_W, WS_BOX_H, 4,
                    on ? COL_ACCENT : COL_FG_DIM);

    // 内容。密码按惯例打码, 但**保留最后一位明文** —— 小屏上盲打
    // 一个 14 位密码几乎必然打错, 留一位能立刻发现错在哪个键上。
    char show[PWD_MAX + 1];
    size_t n = strlen(val);
    if (idx == 1) {
        for (size_t i = 0; i < n; i++) show[i] = (i + 1 == n) ? val[i] : '*';
        show[n] = 0;
    } else {
        strncpy(show, val, PWD_MAX); show[PWD_MAX] = 0;
    }

    // 内容比框宽时显示尾部 (像是在打字, 光标在最右)
    t.setTextFont(FONT_SMALL);
    t.setTextDatum(TL_DATUM);
    t.setTextColor(on ? COL_FG : COL_FG_DIM, COL_BG);
    int16_t maxW = WS_BOX_W - 8;
    const char* p = show;
    while (*p && t.textWidth(p) > maxW) p++;
    t.drawString(p, WS_BOX_X + 4, y + 2);

    // 光标竖线
    if (on) {
        int16_t cw = t.textWidth(p);
        t.drawFastVLine(WS_BOX_X + 4 + cw + 1, y + 3, WS_BOX_H - 6, COL_ACCENT);
    }
}

void drawKeyboard() {
    TFT_eSPI& t = display.tft();
    t.setTextFont(FONT_SMALL);
    t.setTextDatum(MC_DATUM);

    for (uint8_t i = 0; i < s_keyCount; i++) {
        const Key& k = s_keys[i];
        bool special = (k.action != KA_CHAR);
        t.drawRoundRect(k.x, k.y, k.w, k.h, 3,
                        special ? COL_ACCENT : COL_FG_DIM);

        if (k.action == KA_CHAR) {
            char s[2] = { s_upper ? (char)toupper(k.ch) : k.ch, 0 };
            t.setTextColor(COL_FG, COL_BG);
            t.drawString(s, k.x + k.w / 2 + 1, k.y + k.h / 2);
        } else {
            t.setTextColor(COL_ACCENT, COL_BG);
            if (k.action == KA_SPACE) {
                cnTextCenter("空格", k.x + k.w / 2, k.y + 3, COL_ACCENT, COL_BG);
            } else {
                t.drawString(k.label, k.x + k.w / 2 + 1, k.y + k.h / 2);
            }
        }
    }
    t.setTextDatum(TL_DATUM);
}

}  // namespace

// ============================================================
//  公开接口
// ============================================================
namespace WifiCfg {

void begin() {
    loadFromNvs();
    buildKeyboard();
}

const char* ssid()     { return s_count ? s_ssid[0] : ""; }
const char* password() { return s_count ? s_pwd[0]  : ""; }

uint8_t savedCount() { return s_count; }
const char* savedSsid(uint8_t idx)     { return (idx < s_count) ? s_ssid[idx] : ""; }
const char* savedPassword(uint8_t idx) { return (idx < s_count) ? s_pwd[idx]  : ""; }

void forgetAll() {
    s_count = 0;
    for (uint8_t i = 0; i < MAX_NETS; i++) { s_ssid[i][0] = 0; s_pwd[i][0] = 0; }
    persistAll();   // 写入 "n"=0, 下次上电不会再回落到 secrets.h 默认值
    Serial.println("[WCFG] 已清除全部已保存的 WiFi 网络");
}

bool have() {
    const char* s = ssid();
    if (strlen(s) < 2) return false;
    if (strncmp(s, "YOUR_", 5) == 0) return false;
    return true;
}

void open() {
    // 反过来也要踢: 校准页和本页都是全屏独占, 同时打开会让触摸事件
    // 归属混乱(见 touchcal.cpp 里 open() 的同款注释)。
    if (TouchCal::active()) TouchCal::close();

    // 把当前优先网络(列表第 0 项)载入编辑框; 取消时这些编辑直接丢弃
    if (s_count > 0) {
        strncpy(s_editSsid, s_ssid[0], SSID_MAX); s_editSsid[SSID_MAX] = 0;
        strncpy(s_editPwd,  s_pwd[0],  PWD_MAX);  s_editPwd[PWD_MAX]   = 0;
    } else {
        s_editSsid[0] = 0; s_editPwd[0] = 0;
    }
    s_active = true;
    s_field  = 0;
    s_upper  = false;
    s_msg[0] = 0;
    s_dirty  = true;
    Serial.println("[WCFG] 打开 WiFi 设置页");
}

void close() {
    s_active = false;
    Serial.println("[WCFG] 关闭 WiFi 设置页");
}

bool active() { return s_active; }

void setCredentials(const char* ssid, const char* pwd) {
    const char* name = ssid ? ssid : "";
    int ex = -1;
    for (uint8_t i = 0; i < s_count; i++)
        if (strcmp(s_ssid[i], name) == 0) { ex = i; break; }

    char np[PWD_MAX + 1];
    np[0] = 0;
    if (pwd != nullptr) {
        strncpy(np, pwd, PWD_MAX); np[PWD_MAX] = 0;
    } else if (ex >= 0) {
        strncpy(np, s_pwd[ex], PWD_MAX); np[PWD_MAX] = 0;
    } else if (s_count > 0) {
        strncpy(np, s_pwd[0], PWD_MAX); np[PWD_MAX] = 0;
    }

    // 新列表: [name] + 其余项(保持相对顺序, 去掉旧的同名项), 最多 MAX_NETS 项
    char ns[MAX_NETS][SSID_MAX + 1];
    char nw[MAX_NETS][PWD_MAX  + 1];
    memset(ns, 0, sizeof(ns));
    memset(nw, 0, sizeof(nw));
    strncpy(ns[0], name, SSID_MAX); ns[0][SSID_MAX] = 0;
    strncpy(nw[0], np,   PWD_MAX);  nw[0][PWD_MAX]  = 0;
    uint8_t out = 1;
    for (uint8_t i = 0; i < s_count && out < MAX_NETS; i++) {
        if ((int)i == ex) continue;
        strncpy(ns[out], s_ssid[i], SSID_MAX); ns[out][SSID_MAX] = 0;
        strncpy(nw[out], s_pwd[i],  PWD_MAX);  nw[out][PWD_MAX]  = 0;
        out++;
    }
    memcpy(s_ssid, ns, sizeof(ns));
    memcpy(s_pwd,  nw, sizeof(nw));
    s_count = out;

    persistAll();
    s_pending = true;
    Serial.printf("[WCFG] 凭据已更新: %s (优先连接, 已保存 %u 个网络)\n",
                  s_ssid[0], (unsigned)s_count);
}

bool takePendingSync() {
    bool v = s_pending;
    s_pending = false;
    return v;
}

void render(bool force) {
    if (!s_active) return;

    // ⚠️ 只在内容变化时重画。主循环大约 1ms 一圈, 如果每帧都 fillScreen +
    //    画 48 个按键, 屏上就是持续闪烁/撕裂 —— 实测用户第一眼就会说"屏幕一直在闪"。
    //    这个页面是纯静态的软键盘, 只有打字/切输入框/改提示才需要重画。
    if (!s_dirty && !force) return;
    s_dirty = false;

    TFT_eSPI& t = display.tft();
    t.fillScreen(COL_BG);

    // 标题
    cnTextCenter("WiFi 设置", SCR_W / 2, WS_TITLE_Y, COL_ACCENT, COL_BG);

    // 两个输入框
    drawField(0, WS_SSID_BOX_Y);
    drawField(1, WS_PWD_BOX_Y);

    // 键盘
    drawKeyboard();

    // 底部按钮: 保存(实心) / 取消(描边)
    t.fillRoundRect(10, WS_BTN_Y, 100, WS_BTN_H, 6, COL_ACCENT);
    cnTextCenter("保存", 60, WS_BTN_Y + 6, COL_BG, COL_ACCENT);
    t.drawRoundRect(130, WS_BTN_Y, 100, WS_BTN_H, 6, COL_FG_DIM);
    cnTextCenter("取消", 180, WS_BTN_Y + 6, COL_FG_DIM, COL_BG);

    // 提示行: 选中"密码"时提醒一句, 否则显示操作提示
    const char* hint = s_msg;
    if (strlen(hint) == 0) hint = (s_field == 0) ? "输入 WiFi 名称" : "输入 WiFi 密码";
    cnTextCenter(hint, SCR_W / 2, 258, COL_FG_DIM, COL_BG);
}

bool onTap(int16_t x, int16_t y) {
    if (!s_active) return false;

    // ---- 输入框: 切换当前编辑项 ----
    if (y >= WS_SSID_BOX_Y - 4 && y < WS_SSID_BOX_Y + WS_BOX_H + 2) {
        s_field = 0;
        setMsg("输入 WiFi 名称");
        return true;
    }
    if (y >= WS_PWD_BOX_Y - 4 && y < WS_PWD_BOX_Y + WS_BOX_H + 2) {
        s_field = 1;
        setMsg("输入 WiFi 密码");
        return true;
    }

    // ---- 保存 / 取消 ----
    if (y >= WS_BTN_Y && y < WS_BTN_Y + WS_BTN_H) {
        if (x >= 10 && x < 110) {
            if (strlen(s_editSsid) < 2) {
                setMsg("名称不能为空");
                return true;
            }
            setCredentials(s_editSsid, s_editPwd);
            s_active  = false;
            Serial.printf("[WCFG] 已保存: ssid=%s pwd_len=%u\n",
                          s_ssid[0], (unsigned)strlen(s_pwd[0]));
            return true;
        }
        if (x >= 130 && x < 230) {
            s_active = false;
            Serial.println("[WCFG] 取消编辑, 未改动");
            return true;
        }
    }

    // ---- 键盘 ----
    for (uint8_t i = 0; i < s_keyCount; i++) {
        const Key& k = s_keys[i];
        if (x < k.x || x >= k.x + k.w || y < k.y || y >= k.y + k.h) continue;

        switch (k.action) {
        case KA_CHAR:
            insertChar(s_upper ? (char)toupper(k.ch) : k.ch);
            break;
        case KA_SHIFT:
            s_upper = !s_upper;
            s_dirty = true;      // 整盘大小写都要变, 必须重画
            break;
        case KA_BACK:
            backspace();
            break;
        case KA_SPACE:
            insertChar(' ');
            break;
        }
        // 打字算是有操作, 清掉上一次的提示
        if (s_msgAt != 0 && s_msg[0] != 0) { s_msg[0] = 0; s_dirty = true; }
        return true;
    }

    return true;      // 设置页吃掉所有触摸, 不让它漏到底层界面
}

}  // namespace WifiCfg
