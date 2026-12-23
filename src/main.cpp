/*
 * Cardputer-Adv 空中飞鼠 / 演示遥控器
 * -------------------------------------------------------------
 * 一个 BLE 复合 HID 设备：键盘 + 鼠标 + 多媒体键
 *  - 常态：整机当无线键盘（PPT 翻页、F5 放映、B/W 黑屏白屏）
 *  - 按住 Opt：进入空中飞鼠模式（陀螺仪驱动光标，空格=左键，退格=右键，Ctrl=中键）
 *  - 屏幕：实时显示模式、计时、页码、电量
 *
 * 硬件要点（Cardputer-Adv）：
 *  - 键盘：TCA8418，I2C G8/G9，中断 G11
 *  - IMU：BMI270（INT 未引出，只能轮询）
 *  - 无 PSRAM，所有数据结构都放在内部 RAM
 */

#include <Arduino.h>
#include <M5Cardputer.h>
#include <Preferences.h>
#include <NimBLEDevice.h>
#include <NimBLEHIDDevice.h>
#include <cmath>
#include <cstring>
#include <vector>

// ===== 临时诊断开关：排障时才改 1（1=F13 心跳/屏幕调试行/串口打印） =====
#define HID_DEBUG 0

// ============================================================ HID
// 三份报告：1=键盘(8字节) 2=鼠标(4字节) 3=多媒体(2字节)
static const uint8_t kReportMap[] = {
    // ---- Keyboard, Report ID 1 ----
    0x05, 0x01, 0x09, 0x06, 0xA1, 0x01, 0x85, 0x01,
    0x05, 0x07, 0x19, 0xE0, 0x29, 0xE7, 0x15, 0x00, 0x25, 0x01,
    0x75, 0x01, 0x95, 0x08, 0x81, 0x02,
    0x95, 0x01, 0x75, 0x08, 0x81, 0x01,
    0x95, 0x05, 0x75, 0x01, 0x05, 0x08, 0x19, 0x01, 0x29, 0x05,
    0x91, 0x02,
    0x95, 0x01, 0x75, 0x03, 0x91, 0x01,
    0x95, 0x06, 0x75, 0x08, 0x15, 0x00, 0x25, 0x65,
    0x05, 0x07, 0x19, 0x00, 0x29, 0x65, 0x81, 0x00,
    0xC0,
    // ---- Mouse, Report ID 2 ----
    0x05, 0x01, 0x09, 0x02, 0xA1, 0x01, 0x85, 0x02,
    0x09, 0x01, 0xA1, 0x00,
    0x05, 0x09, 0x19, 0x01, 0x29, 0x03, 0x15, 0x00, 0x25, 0x01,
    0x95, 0x03, 0x75, 0x01, 0x81, 0x02,
    0x95, 0x01, 0x75, 0x05, 0x81, 0x01,
    0x05, 0x01, 0x09, 0x30, 0x09, 0x31, 0x09, 0x38,
    0x15, 0x81, 0x25, 0x7F, 0x75, 0x08, 0x95, 0x03, 0x81, 0x06,
    0xC0, 0xC0,
    // ---- Consumer, Report ID 3 ----
    0x05, 0x0C, 0x09, 0x01, 0xA1, 0x01, 0x85, 0x03,
    0x15, 0x00, 0x26, 0x3C, 0x02, 0x19, 0x00, 0x2A, 0x3C, 0x02,
    0x75, 0x10, 0x95, 0x01, 0x81, 0x00,
    0xC0,
};

static const char *kDeviceName = "Cardputer Presenter";

static NimBLEServer *gServer = nullptr;
static NimBLEHIDDevice *gHid = nullptr;
static NimBLECharacteristic *gChrKb = nullptr;
static NimBLECharacteristic *gChrMouse = nullptr;
static NimBLECharacteristic *gChrConsumer = nullptr;
static volatile bool gBleConnected = false;

#if HID_DEBUG
static bool gAutoTestDone = true;
static uint32_t gAutoTestAt = 0;
#endif

class ServerCB : public NimBLEServerCallbacks {
    void onConnect(NimBLEServer *s) override {
        gBleConnected = true;
#if HID_DEBUG
        gAutoTestAt = millis() + 2500;
        gAutoTestDone = false;
#endif
        Serial.println("[BLE] connected");
    }
    void onDisconnect(NimBLEServer *s) override {
        gBleConnected = false;
        Serial.println("[BLE] disconnected");
        NimBLEDevice::startAdvertising();
    }
};

static uint8_t gLastKb[8] = {0, 0, 0, 0, 0, 0, 0, 0};

// 配对回调：Just Works（无 MITM），HID 键盘在 Windows 上必须有加密链路
class SecCB : public NimBLESecurityCallbacks {
    uint32_t onPassKeyRequest() override { return 123456; }
    void onPassKeyNotify(uint32_t passKey) override { Serial.printf("[BLE] passkey %u\n", passKey); }
    bool onSecurityRequest() override { return true; }
    void onAuthenticationComplete(ble_gap_conn_desc *desc) override {
        Serial.printf("[BLE] auth complete encrypted=%d bonded=%d\n", desc->sec_state.encrypted,
                      desc->sec_state.bonded);
    }
    bool onConfirmPIN(uint32_t pin) override { return true; }
};

// ===== 临时诊断：把按键事件和 notify 返回值打到串口 =====
#if HID_DEBUG
static int gDbgKeys = 0;
static char gDbgLastChar = 0;
static unsigned gDbgTx = 0;
static size_t gDbgSub = 0;
#endif

static void hidKeyboard(uint8_t mods, const uint8_t keys[6]) {
    if (!gChrKb || !gBleConnected) {
#if HID_DEBUG
        if (mods || keys[0]) Serial.printf("[KEY] blocked conn=%d chr=%p\n", (int)gBleConnected,
                                           (void *)gChrKb);
#endif
        return;
    }
    uint8_t rep[8] = {mods, 0, keys[0], keys[1], keys[2], keys[3], keys[4], keys[5]};
    if (memcmp(rep, gLastKb, 8) == 0) return;
    memcpy(gLastKb, rep, 8);
    gChrKb->setValue(rep, sizeof(rep));
    gChrKb->notify();
#if HID_DEBUG
    gDbgTx++;
    Serial.printf("[KEY] mods=%02x k=%02x %02x %02x\n", mods, keys[0], keys[1], keys[2]);
#endif
}

static void hidMouse(uint8_t buttons, int8_t dx, int8_t dy, int8_t wheel) {
    if (!gChrMouse || !gBleConnected) return;
    uint8_t rep[4] = {buttons, (uint8_t)dx, (uint8_t)dy, (uint8_t)wheel};
    gChrMouse->setValue(rep, sizeof(rep));
    gChrMouse->notify();
}

static void hidConsumer(uint16_t usage) {
    if (!gChrConsumer || !gBleConnected) return;
    uint8_t rep[2] = {(uint8_t)(usage & 0xFF), (uint8_t)(usage >> 8)};  // 16bit LE
    gChrConsumer->setValue(rep, sizeof(rep));
    gChrConsumer->notify();
}

static uint8_t gStuckBtn = 0;  // 用于松开飞鼠时释放按键

#if HID_DEBUG
// 每 3 秒发一个 F13（Windows 里没有默认动作），用来验证报告是否真的送达 PC
static uint32_t gLastBeat = 0;
static void beatPoll() {
    if (!gBleConnected) return;
    if (millis() - gLastBeat < 3000) return;
    gLastBeat = millis();
    uint8_t down[6] = {0x68, 0, 0, 0, 0, 0};
    hidKeyboard(0, down);
    delay(40);
    uint8_t up[6] = {0, 0, 0, 0, 0, 0};
    hidKeyboard(0, up);
}

// 串口输入 'n'：模拟一串键盘输入（Win+R → notepad → Enter），用来在 PC 侧验证 HID 通路
static void sendTestTyping() {
    auto tap = [](uint8_t mods, uint8_t k) {
        uint8_t ks[6] = {k, 0, 0, 0, 0, 0};
        hidKeyboard(mods, ks);
        delay(50);
        uint8_t empty[6] = {0, 0, 0, 0, 0, 0};
        hidKeyboard(0, empty);
        delay(35);
    };
    Serial.println("[TEST] typing Win+R notepad");
    tap(0x08, 0x15);  // Win+R
    delay(900);
    tap(0, 0x11);  // n
    tap(0, 0x12);  // o
    tap(0, 0x17);  // t
    tap(0, 0x08);  // e
    tap(0, 0x13);  // p
    tap(0, 0x04);  // a
    tap(0, 0x07);  // d
    tap(0, 0x28);  // Enter
    Serial.println("[TEST] done");
}
#endif

// ============================================================ 配置（存 NVS）
struct Cfg {
    uint8_t sens = 1;      // 0=慢 1=正常 2=快
    uint8_t pitchSel = 0;  // 0:X+ 1:X- 2:Y+ 3:Y-
    int8_t yawSign = 1;
    uint8_t tv = 1;        // 1=遥控层（单键翻页/放映） 0=键盘层（完整打字）
} cfg;

static bool gTvLayer = true;  // 当前是否遥控层

// 切层瞬间在屏幕中间弹一条提示，避免"按了 Alt 但看不出变化"
static uint32_t gToastUntil = 0;
static const char *gToastText = nullptr;

static Preferences gPrefs;

static void cfgLoad() {
    gPrefs.begin("airmouse", false);
    cfg.sens = gPrefs.getUChar("sens", 1);
    cfg.pitchSel = gPrefs.getUChar("psel", 0);
    cfg.yawSign = (int8_t)gPrefs.getChar("ysgn", 1);
    cfg.tv = gPrefs.getUChar("tv", 1);
    if (cfg.sens > 2) cfg.sens = 1;
    if (cfg.pitchSel > 3) cfg.pitchSel = 0;
    if (cfg.yawSign == 0) cfg.yawSign = 1;
    if (cfg.tv > 1) cfg.tv = 1;
    gTvLayer = (cfg.tv != 0);
}

static void cfgSave() {
    gPrefs.putUChar("sens", cfg.sens);
    gPrefs.putUChar("psel", cfg.pitchSel);
    gPrefs.putChar("ysgn", cfg.yawSign);
    gPrefs.putUChar("tv", cfg.tv);
}

// ============================================================ 键扫描
enum : uint32_t {
    ACT_SENS_UP = 1u << 0,
    ACT_SENS_DN = 1u << 1,
    ACT_PITCH_CYC = 1u << 2,
    ACT_YAW_FLIP = 1u << 3,
    ACT_CALIB = 1u << 4,
    ACT_F5 = 1u << 5,
    ACT_PGUP = 1u << 6,
    ACT_PGDN = 1u << 7,
    ACT_ESC = 1u << 8,
};

struct KeyScan {
    bool fn = false, ctrl = false, shift = false, alt = false, opt = false;
    bool sp = false, bks = false;    // 原始空格 / 退格（飞鼠左/右键用，不受层影响）
    std::vector<char> chars;         // 需要当作字符发送的
    std::vector<char> fnChars;       // Fn+字母（第三层为空）
    std::vector<uint8_t> specials;   // 直接给 HID usage 的
    uint16_t consumer = 0;           // 多媒体 usage（音量等）
    uint32_t actions = 0;
};

static KeyScan scanKeys() {
    KeyScan s;
    const auto &list = M5Cardputer.Keyboard.keyList();

    for (const auto &p : list) {  // 先收修饰键
        uint8_t f = M5Cardputer.Keyboard.getKeyValue(p).value_first;
        if (f == KEY_FN) s.fn = true;
        else if (f == KEY_OPT) s.opt = true;
        else if (f == KEY_LEFT_CTRL) s.ctrl = true;
        else if (f == KEY_LEFT_SHIFT) s.shift = true;
        else if (f == KEY_LEFT_ALT) s.alt = true;
    }

    for (const auto &p : list) {
        KeyValue_t kv = M5Cardputer.Keyboard.getKeyValue(p);
        uint8_t f = kv.value_first;
        if (f == KEY_FN || f == KEY_OPT || f == KEY_LEFT_CTRL ||
            f == KEY_LEFT_SHIFT || f == KEY_LEFT_ALT)
            continue;

        if (f == ' ') s.sp = true;
        if (f == KEY_BACKSPACE) s.bks = true;

        if (s.fn) {  // ---------- Fn 层 ----------
            uint8_t t = kv.value_third;
            if (t == KEY_NONE) {
                char c = kv.value_first;
                if (c == 'q' || c == 't' || c == 'e' || c == 'r' || c == 'a') {
                    s.fnChars.push_back(c);
                } else if (c == 'w' || c == 'b') {
                    s.chars.push_back(c);  // 黑屏/白屏：直接当字符发出去
                }
                continue;
            }
            uint8_t u = 0;
            switch (t) {
                case KEY_ESCAPE: u = 0x29; break;
                case KEY_DELETE: u = 0x4C; break;
                case KEY_UP: u = 0x52; break;
                case KEY_DOWN: u = 0x51; break;
                case KEY_LEFT: u = 0x4B; break;   // 左 → PageUp
                case KEY_RIGHT: u = 0x4E; break;  // 右 → PageDown
                default:
                    if (t >= KEY_F1 && t <= KEY_F12) u = 0x3A + (uint8_t)(t - KEY_F1);
                    break;
            }
            if (u) {
                s.specials.push_back(u);
                if (u == 0x3E) s.actions |= ACT_F5;
                if (u == 0x4B) s.actions |= ACT_PGUP;
                if (u == 0x4E) s.actions |= ACT_PGDN;
                if (u == 0x29) s.actions |= ACT_ESC;
            }
            continue;
        }

        // ---------- 基础层 ----------
        if (gTvLayer) {
            // 遥控层：只保留翻页两条单键（老师上课不用记组合键）
            if (f == ' ') {                                   // 空格 = 下一页
                s.specials.push_back(0x4E);
                s.actions |= ACT_PGDN;
            } else if (f == KEY_BACKSPACE) {                  // del 键 = 上一页
                s.specials.push_back(0x4B);
                s.actions |= ACT_PGUP;
            } else if (f == KEY_TAB) {
                s.specials.push_back(0x2B);
            } else if (f == ';') {
                s.consumer = 0x00E9;                          // 音量 +
            } else if (f == '\'') {
                s.consumer = 0x00EA;                          // 音量 -
            } else {
                char c = s.shift ? kv.value_second : kv.value_first;
                s.chars.push_back(c);                         // b/w 送出去就是 PPT 的黑屏/白屏
            }
            continue;
        }

        if (f == KEY_TAB) s.specials.push_back(0x2B);
        else if (f == KEY_ENTER) s.specials.push_back(0x28);
        else if (f == KEY_BACKSPACE) s.specials.push_back(0x2A);
        else {
            char c = s.shift ? kv.value_second : kv.value_first;
            s.chars.push_back(c);
        }
    }

    for (char c : s.fnChars) {
        if (c == 'q') s.actions |= ACT_SENS_DN;
        if (c == 't') s.actions |= ACT_SENS_UP;
        if (c == 'e') s.actions |= ACT_PITCH_CYC;
        if (c == 'r') s.actions |= ACT_YAW_FLIP;
        if (c == 'a') s.actions |= ACT_CALIB;
    }
    return s;
}

// ASCII → HID usage（同时判断是否需要 Shift）
static uint8_t usageFromChar(char c, bool &needShift) {
    needShift = false;
    if (c >= 'a' && c <= 'z') return 0x04 + (c - 'a');
    if (c >= 'A' && c <= 'Z') { needShift = true; return 0x04 + (c - 'A'); }
    if (c >= '1' && c <= '9') return 0x1E + (c - '1');
    if (c == '0') return 0x27;
    switch (c) {
        case ' ': return 0x2C;
        case '-': return 0x2D;
        case '=': return 0x2E;
        case '[': return 0x2F;
        case ']': return 0x30;
        case '\\': return 0x31;
        case ';': return 0x33;
        case '\'': return 0x34;
        case '`': return 0x35;
        case ',': return 0x36;
        case '.': return 0x37;
        case '/': return 0x38;
        // Shift 组合
        case '!': needShift = true; return 0x1E;
        case '@': needShift = true; return 0x1F;
        case '#': needShift = true; return 0x20;
        case '$': needShift = true; return 0x21;
        case '%': needShift = true; return 0x22;
        case '^': needShift = true; return 0x23;
        case '&': needShift = true; return 0x24;
        case '*': needShift = true; return 0x25;
        case '(': needShift = true; return 0x26;
        case ')': needShift = true; return 0x27;
        case '_': needShift = true; return 0x2D;
        case '+': needShift = true; return 0x2E;
        case '{': needShift = true; return 0x2F;
        case '}': needShift = true; return 0x30;
        case '|': needShift = true; return 0x31;
        case ':': needShift = true; return 0x33;
        case '"': needShift = true; return 0x34;
        case '~': needShift = true; return 0x35;
        case '<': needShift = true; return 0x36;
        case '>': needShift = true; return 0x37;
        case '?': needShift = true; return 0x38;
        default: return 0;
    }
}

// ============================================================ 姿态 / 指针
static bool gImuOk = false;

static float gBiasX = 0, gBiasY = 0, gBiasZ = 0;  // 陀螺零偏
static float gGrav[3] = {0, 0, -1};              // 重力方向（设备坐标系下的单位向量）
static float gAccX = 0, gAccY = 0;               // 亚像素累积
static uint32_t gStillMs = 0;

static const float kGain[3] = {5.0f, 8.5f, 13.0f};  // px/s per (deg/s)，慢/正常/快
static const float kDeadZone = 0.55f;               // deg/s
// 快速甩动时叠加加速：慢速精细、快速覆盖大屏
static const float kAccelDiv = 45.0f;               // 每 45°/s 加一倍
static const float kAccelCap = 2.2f;                // 最多加成 3.2 倍

static inline float speedFactor(float rate) {
    float a = fabsf(rate) / kAccelDiv;
    if (a > kAccelCap) a = kAccelCap;
    return 1.0f + a;
}

static void imuInit() {
    gImuOk = M5.Imu.isEnabled();
    if (!gImuOk) {
        Serial.println("[IMU] not enabled");
        return;
    }
    // 初次零偏：假设上电时静止
    float sx = 0, sy = 0, sz = 0;
    int n = 0;
    uint32_t t0 = millis();
    while (millis() - t0 < 400) {
        float x, y, z;
        if (M5.Imu.getGyro(&x, &y, &z)) {
            sx += x; sy += y; sz += z; ++n;
        }
        delay(5);
    }
    if (n > 0) {
        gBiasX = sx / n; gBiasY = sy / n; gBiasZ = sz / n;
        Serial.printf("[IMU] bias %.2f %.2f %.2f\n", gBiasX, gBiasY, gBiasZ);
    }
}

static void imuCalibrate() {
    if (!gImuOk) return;
    float sx = 0, sy = 0, sz = 0;
    int n = 0;
    uint32_t t0 = millis();
    while (millis() - t0 < 500) {
        float x, y, z;
        if (M5.Imu.getGyro(&x, &y, &z)) { sx += x; sy += y; sz += z; ++n; }
        delay(5);
    }
    if (n > 0) {
        gBiasX = sx / n; gBiasY = sy / n; gBiasZ = sz / n;
        gAccX = gAccY = 0;
        Serial.printf("[IMU] recalibrated %.2f %.2f %.2f\n", gBiasX, gBiasY, gBiasZ);
    }
}

// 返回 true 表示本帧需要发鼠标报告
static bool pointerStep(float dt, int8_t &dx, int8_t &dy) {
    dx = dy = 0;
    if (!gImuOk) return false;

    float gx, gy, gz, ax, ay, az;
    if (!M5.Imu.getGyro(&gx, &gy, &gz)) return false;
    if (!M5.Imu.getAccel(&ax, &ay, &az)) return false;

    gx -= gBiasX; gy -= gBiasY; gz -= gBiasZ;

    // 用重力方向修正 yaw 轴：不管横着拿还是竖着拿都成立
    float amag = sqrtf(ax * ax + ay * ay + az * az);
    if (amag > 0.6f && amag < 1.6f) {
        float nx = -ax / amag, ny = -ay / amag, nz = -az / amag;
        const float k = 0.03f;
        gGrav[0] += (nx - gGrav[0]) * k;
        gGrav[1] += (ny - gGrav[1]) * k;
        gGrav[2] += (nz - gGrav[2]) * k;
        float gm = sqrtf(gGrav[0] * gGrav[0] + gGrav[1] * gGrav[1] + gGrav[2] * gGrav[2]);
        if (gm > 0.1f) { gGrav[0] /= gm; gGrav[1] /= gm; gGrav[2] /= gm; }
    }

    float yawRate = (gx * gGrav[0] + gy * gGrav[1] + gz * gGrav[2]) * cfg.yawSign;
    int axis = (cfg.pitchSel < 2) ? 0 : 1;
    float pitchSign = (cfg.pitchSel % 2 == 0) ? 1.0f : -1.0f;
    float pitchRate = (axis == 0 ? gx : gy) * pitchSign;

    // 静止时慢慢修零偏，防止漂移
    float mag = sqrtf(gx * gx + gy * gy + gz * gz);
    if (mag < 1.2f) gStillMs += (uint32_t)(dt * 1000);
    else gStillMs = 0;
    if (gStillMs > 180) {
        gBiasX += gx * 0.02f;
        gBiasY += gy * 0.02f;
        gBiasZ += gz * 0.02f;
    }

    float vx = 0, vy = 0;
    if (fabsf(yawRate) > kDeadZone) {
        float eff = yawRate - (yawRate > 0 ? kDeadZone : -kDeadZone);
        vx = eff * kGain[cfg.sens] * speedFactor(yawRate);
    }
    if (fabsf(pitchRate) > kDeadZone) {
        float eff = pitchRate - (pitchRate > 0 ? kDeadZone : -kDeadZone);
        vy = -eff * kGain[cfg.sens] * speedFactor(pitchRate);
    }

    gAccX += vx * dt;
    gAccY += vy * dt;

    if (fabsf(gAccX) < 1.0f && fabsf(gAccY) < 1.0f) return false;

    int ix = (int)gAccX, iy = (int)gAccY;
    if (ix > 60) ix = 60;
    if (ix < -60) ix = -60;
    if (iy > 60) iy = 60;
    if (iy < -60) iy = -60;
    gAccX -= ix; gAccY -= iy;
    dx = (int8_t)ix; dy = (int8_t)iy;
    return true;
}

// ============================================================ UI
static M5Canvas canvas(&M5Cardputer.Display);

static bool gTimerRun = false;
static uint32_t gTimerStart = 0;
static uint32_t gTimerElapsed = 0;
static uint16_t gSlide = 1;
static bool gPointerMode = false;

static int batteryPct() {
    int l = M5.Power.getBatteryLevel();
    if (l < 0) l = 0;
    if (l > 100) l = 100;
    return l;
}

static uint16_t C(uint8_t r, uint8_t g, uint8_t b) { return lgfx::color565(r, g, b); }

static void drawBattery(int x, int y, int pct) {
    uint16_t col = (pct > 50) ? C(70, 220, 130) : (pct > 20) ? C(255, 190, 70) : C(255, 90, 90);
    canvas.drawRoundRect(x, y, 24, 11, 2, C(110, 130, 158));
    canvas.fillRect(x + 24, y + 3, 2, 5, C(110, 130, 158));
    int w = (24 - 4) * (pct > 100 ? 100 : pct) / 100;
    if (w > 0) canvas.fillRect(x + 2, y + 2, w, 7, col);
}

// 中文标签统一走 efontCN_16（16px 点阵，CJK 定宽 16px / ASCII 8px）。
// datum 由调用方先设好，这里只负责字体、颜色、字号。
static void cjk(const char *s, int x, int y, uint16_t col, int size = 1) {
    canvas.setFont(&fonts::efontCN_16);
    canvas.setTextSize(size);
    canvas.setTextColor(col);
    canvas.drawString(s, x, y);
    canvas.setTextSize(1);
}

static void drawUI() {
    canvas.fillSprite(C(9, 13, 22));
    canvas.setTextSize(1);
    canvas.setTextDatum(top_left);

    // ---------------- 顶栏 ----------------
    canvas.fillRect(0, 0, 240, 21, C(15, 21, 34));
    canvas.drawFastHLine(0, 21, 240, C(34, 78, 112));

    canvas.setFont(&fonts::FreeSansBold9pt7b);

    // 层标签（左，48×14 正好放两个汉字）
    canvas.fillRoundRect(6, 4, 48, 14, 7, gTvLayer ? C(0, 96, 84) : C(58, 64, 92));
    canvas.setTextDatum(middle_center);
    cjk(gTvLayer ? "遥控" : "键盘", 30, 11, gTvLayer ? C(160, 255, 228) : C(205, 215, 238));

    // 切层提示 + 蓝牙灯
    canvas.setTextDatum(middle_left);
    cjk("Alt 切层", 62, 11, C(126, 142, 170));
    canvas.fillCircle(134, 11, 3, gBleConnected ? C(70, 220, 130) : C(88, 94, 108));

    // 电量百分比 + 电池图标
    canvas.setTextDatum(middle_right);
    char pctBuf[8];
    snprintf(pctBuf, sizeof(pctBuf), "%d%%", batteryPct());
    cjk(pctBuf, 190, 11, C(150, 168, 194));
    drawBattery(196, 5, batteryPct());

    if (gPointerMode) {
        // ---------------- 飞鼠面板 ----------------
        canvas.fillRoundRect(6, 25, 228, 78, 8, C(46, 27, 10));
        canvas.drawRoundRect(6, 25, 228, 78, 8, C(240, 150, 50));
        canvas.setTextDatum(middle_center);
        cjk("空中飞鼠", 120, 45, C(255, 178, 70), 2);
        cjk("空格 左键  退格 右键", 120, 70, C(255, 224, 180));
        cjk("Ctrl 中键  Fn 上下 滚轮", 120, 90, C(238, 200, 150));
    } else {
        // ---------------- 计时面板 ----------------
        canvas.fillRoundRect(6, 25, 133, 78, 8, C(22, 30, 47));
        canvas.drawRoundRect(6, 25, 133, 78, 8, C(42, 58, 84));
        canvas.setTextDatum(top_left);
        cjk("计时", 14, 26, C(118, 138, 168));

        uint32_t ms = gTimerRun ? (millis() - gTimerStart) : gTimerElapsed;
        uint32_t sec = ms / 1000;
        canvas.setFont(&fonts::FreeSansBold18pt7b);
        canvas.setTextDatum(top_left);
        canvas.setTextColor(sec > 2400 ? C(255, 185, 80) : C(232, 240, 250));
        char tbuf[12];
        snprintf(tbuf, sizeof(tbuf), "%02u:%02u", (unsigned)(sec / 60), (unsigned)(sec % 60));
        canvas.drawString(tbuf, 15, 42);

        // 状态行：圆点 + 中文状态，离计时底部 2px
        canvas.setTextDatum(middle_center);
        if (gTimerRun) {
            canvas.fillCircle(19, 94, 4, C(70, 230, 140));
            cjk("运行中", 50, 94, C(70, 230, 140));
        } else {
            canvas.fillCircle(19, 94, 4, C(110, 124, 150));
            cjk("已暂停", 50, 94, C(128, 144, 172));
        }

        // ---------------- 页码面板 ----------------
        canvas.fillRoundRect(145, 25, 89, 78, 8, C(22, 30, 47));
        canvas.drawRoundRect(145, 25, 89, 78, 8, C(42, 58, 84));
        canvas.setTextDatum(top_left);
        cjk("页码", 152, 26, C(118, 138, 168));

        canvas.setFont(&fonts::FreeSansBold18pt7b);
        canvas.setTextDatum(top_center);
        canvas.setTextColor(C(90, 205, 255));
        char sbuf[8];
        snprintf(sbuf, sizeof(sbuf), "%u", (unsigned)gSlide);
        canvas.drawString(sbuf, 189, 42);

        // 底行：灵敏度档位 + 黑白屏（S3 黑白 ≈ 56px，居中不压边）
        canvas.setTextDatum(middle_center);
        char lbuf[16];
        snprintf(lbuf, sizeof(lbuf), "S%d 黑白", cfg.sens + 1);
        cjk(lbuf, 189, 94, C(118, 138, 168));
    }

    // ---------------- 底部键位条 ----------------
    // 只留两条：上页 / 下页。物理键是 del（就是退格）和空格
    static const char *kAct[2] = {"上页", "下页"};
    static const char *kKey[2] = {"DEL", "SPACE"};
    static const uint16_t kAcc[2] = {0, 1};
    int cx = 0;
    for (int i = 0; i < 2; ++i) {
        canvas.fillRoundRect(cx, 104, 117, 28, 8, C(25, 34, 52));
        uint16_t fg = C(190, 204, 226);
        uint16_t sub = C(112, 128, 154);
        uint16_t bd = C(0, 0, 0);
        if (kAcc[i] == 1) { fg = C(120, 230, 220); sub = C(70, 150, 140); bd = C(0, 110, 100); }
        canvas.drawRoundRect(cx, 104, 117, 28, 8, bd);

        canvas.setTextDatum(middle_center);
        cjk(kAct[i], cx + 57, 113, fg);

        canvas.setFont(&fonts::Font0);
        canvas.setTextColor(sub);
        canvas.drawString(kKey[i], cx + 57, 125);
        cx += 123;
    }

    // ---------------- 切层提示 ----------------
    if (gToastText && (int32_t)(gToastUntil - millis()) > 0) {
        canvas.fillRoundRect(50, 46, 140, 46, 10, C(18, 26, 42));
        canvas.drawRoundRect(50, 46, 140, 46, 10, C(90, 205, 255));
        canvas.setTextDatum(middle_center);
        cjk(gToastText, 120, 69, C(150, 220, 255));
    }

    canvas.pushSprite(0, 0);
}

// ============================================================ 串口调试
static void debugDump() {
    Serial.println("[DUMP] gyro / accel / bias");
    for (int i = 0; i < 20; ++i) {
        float gx, gy, gz, ax, ay, az;
        M5.Imu.getGyro(&gx, &gy, &gz);
        M5.Imu.getAccel(&ax, &ay, &az);
        Serial.printf("%8.2f %8.2f %8.2f | %6.3f %6.3f %6.3f\n", gx, gy, gz, ax, ay, az);
        delay(50);
    }
    Serial.println("[DUMP] end");
}

// ============================================================ setup / loop
static uint32_t gLastFrame = 0;
static uint32_t gLastUi = 0;
static uint32_t gPrevActions = 0;
static int gLcdRot = -1;

// USB CDC 刚枚举时前几百毫秒的打印会丢，等主机把端口打开后再补一份自检信息
static void bootDump() {
    Serial.printf("[BOOT] Cardputer-Adv Presenter, lcd rot=%d w=%d h=%d\n", gLcdRot,
                  (int)M5Cardputer.Display.width(), (int)M5Cardputer.Display.height());
    canvas.setFont(&fonts::efontCN_16);
    Serial.printf("[UI] 遥控=%d 计时=%d 页码=%d 运行中=%d\n", canvas.textWidth("遥控"),
                  canvas.textWidth("计时"), canvas.textWidth("页码"), canvas.textWidth("运行中"));
    Serial.printf("[UI] 上页=%d 下页=%d 放映=%d 停止=%d S3黑白=%d\n", canvas.textWidth("上页"),
                  canvas.textWidth("下页"), canvas.textWidth("放映"), canvas.textWidth("停止"),
                  canvas.textWidth("S3 黑白"));
    Serial.printf("[UI] 空中飞鼠=%d 左键提示=%d 滚轮提示=%d Alt提示=%d\n",
                  canvas.textWidth("空中飞鼠"), canvas.textWidth("空格 左键  退格 右键"),
                  canvas.textWidth("Ctrl 中键  Fn 上下 滚轮"), canvas.textWidth("Alt 切键盘"));
    canvas.setFont(&fonts::FreeSansBold18pt7b);
    Serial.printf("[UI] timer=%d slide=%d\n", canvas.textWidth("00:00"), canvas.textWidth("999"));
}

// ESP_LOG 默认走 UART0，USB CDC 上看不到；这里改道到 Serial
static int logToSerial(const char *fmt, va_list ap) {
    char buf[256];
    int n = vsnprintf(buf, sizeof(buf), fmt, ap);
    if (n > 0) {
        Serial.write(buf, (n < (int)sizeof(buf)) ? (size_t)n : sizeof(buf) - 1);
    }
    return n;
}

void setup() {
    auto m5cfg = M5.config();
    m5cfg.internal_imu = true;
    m5cfg.internal_spk = false;
    m5cfg.internal_mic = false;
    M5Cardputer.begin(m5cfg, true);
    // 横屏：Cardputer-Adv 面板原生 135×240 且 rotation_offset=1，rotation 0 即是 240×135 横屏。
    // 这里扫一遍确认宽高，避免不同批次面板的偏移差异把 UI 转成竖屏。
    int lcdRot = 0;
    for (int r = 0; r < 4; ++r) {
        M5Cardputer.Display.setRotation(r);
        if (M5Cardputer.Display.width() == 240 && M5Cardputer.Display.height() == 135) {
            lcdRot = r;
            break;
        }
    }
    M5Cardputer.Display.setRotation(lcdRot);
    M5Cardputer.Display.setBrightness(80);

    Serial.begin(115200);
    delay(200);
    esp_log_set_vprintf(logToSerial);
    Serial.println("\n[BOOT] Cardputer-Adv Air Mouse");
    Serial.printf("[LCD] rot=%d w=%d h=%d\n", lcdRot, (int)M5Cardputer.Display.width(),
                  (int)M5Cardputer.Display.height());

    canvas.createSprite(240, 135);
    canvas.setTextDatum(top_left);
    gLcdRot = lcdRot;

    cfgLoad();

    // 启动画面
    canvas.fillSprite(C(9, 13, 22));
    canvas.fillRect(0, 0, 240, 21, C(15, 21, 34));
    canvas.drawFastHLine(0, 21, 240, C(34, 78, 112));
    canvas.setFont(&fonts::FreeSansBold9pt7b);
    canvas.setTextColor(C(90, 205, 255));
    canvas.setTextDatum(middle_center);
    canvas.drawString("PRESENTER", 120, 11);

    canvas.setTextDatum(middle_center);
    cjk("演示遥控器", 120, 46, C(232, 240, 250), 2);
    cjk("按住 Opt 空中飞鼠", 120, 76, C(255, 178, 70));
    cjk("Alt 切换 遥控 / 键盘", 120, 96, C(140, 158, 186));
    canvas.setFont(&fonts::FreeSans9pt7b);
    canvas.setTextColor(C(110, 128, 156));
    canvas.drawString("Cardputer Presenter", 120, 116);
    canvas.pushSprite(0, 0);

    imuInit();
    Serial.printf("[IMU] ok=%d\n", (int)gImuOk);

    // ---- BLE ----
    NimBLEDevice::init(kDeviceName);
    NimBLEDevice::setSecurityCallbacks(new SecCB());
    NimBLEDevice::setSecurityAuth(true, false, true);  // bonding, Just Works, LE Secure Connections
    NimBLEDevice::setSecurityIOCap(BLE_HS_IO_NO_INPUT_OUTPUT);
    gServer = NimBLEDevice::createServer();
    gServer->setCallbacks(new ServerCB());
    gHid = new NimBLEHIDDevice(gServer);
    gHid->manufacturer()->setValue("M5Stack");
    gHid->pnp(0x02, 0x303A, 0x8000, 0x0110);
    gHid->hidInfo(0x00, 0x01);
    gHid->reportMap((uint8_t *)kReportMap, sizeof(kReportMap));

    // 注意：Report 特征必须在 startServices() 之前创建，否则不会被注册进 GATT，
    // Windows 会看到 HID 服务但没有报告通道，直接给设备报错。
    gChrKb = gHid->inputReport(1);
    gChrMouse = gHid->inputReport(2);
    gChrConsumer = gHid->inputReport(3);

    // Windows 的 bthhid 会按“报告特征的当前值长度”推断每条 Input Report 的字节数，
    // 初始值为空会被判为非法报告长度 → Code 10。这里按 report map 里的位宽预置长度。
    {
        uint8_t zkb[8] = {0};
        uint8_t zms[4] = {0};
        uint8_t zcs[2] = {0};
        gChrKb->setValue(zkb, sizeof(zkb));
        gChrMouse->setValue(zms, sizeof(zms));
        gChrConsumer->setValue(zcs, sizeof(zcs));
    }

    gHid->startServices();
    gServer->start();   // 关键：ble_gatts_start() 才会把上面登记的服务真正建库、分配句柄
    gHid->setBatteryLevel(batteryPct());

    {
        NimBLEService *svc = gServer->getServiceByUUID(NimBLEUUID((uint16_t)0x1812));
        Serial.printf("[BLE] hid svc=%p svcHandle=%u handles kb=%u mouse=%u cons=%u\n", (void *)svc,
                      svc ? svc->getHandle() : 0,
                      gChrKb ? gChrKb->getHandle() : 0, gChrMouse ? gChrMouse->getHandle() : 0,
                      gChrConsumer ? gChrConsumer->getHandle() : 0);
    }

    NimBLEAdvertising *adv = NimBLEDevice::getAdvertising();
    adv->setAppearance(0x03C1);  // Keyboard
    adv->setName(kDeviceName);
    adv->addServiceUUID(NimBLEUUID((uint16_t)0x1812));  // HID
    adv->addServiceUUID(NimBLEUUID((uint16_t)0x180F));  // Battery
    adv->setMinPreferred(0x06);                         // 7.5ms，降低指针延迟
    adv->setMaxPreferred(0x12);
    NimBLEDevice::startAdvertising();
    Serial.printf("[BLE] advertising as %s\n", kDeviceName);

    gLastFrame = micros();
    gLastUi = millis();
}

void loop() {
    M5Cardputer.update();

    static bool bootDumped = false;
    if (!bootDumped && Serial) {
        bootDumped = true;
        bootDump();
    }

    uint32_t now = micros();
    float dt = (now - gLastFrame) / 1e6f;
    if (dt > 0.05f) dt = 0.05f;
    gLastFrame = now;

    KeyScan s = scanKeys();
#if HID_DEBUG
    gDbgKeys = (int)(s.chars.size() + s.specials.size());
    if (!s.chars.empty()) gDbgLastChar = s.chars.back();
    gDbgSub = gChrKb ? gChrKb->getSubscribedCount() : 0;
    beatPoll();
#endif

    // ---------- 设置类动作（只在上升沿触发）----------
    uint32_t rising = s.actions & ~gPrevActions;
    gPrevActions = s.actions;

    if (rising & ACT_SENS_UP) {
        cfg.sens = (cfg.sens + 1) % 3;
        cfgSave();
        Serial.printf("[CFG] sens=%d\n", cfg.sens);
    }
    if (rising & ACT_SENS_DN) {
        cfg.sens = (cfg.sens + 2) % 3;
        cfgSave();
        Serial.printf("[CFG] sens=%d\n", cfg.sens);
    }
    if (rising & ACT_PITCH_CYC) {
        cfg.pitchSel = (cfg.pitchSel + 1) % 4;
        cfgSave();
        Serial.printf("[CFG] pitchSel=%d\n", cfg.pitchSel);
    }
    if (rising & ACT_YAW_FLIP) {
        cfg.yawSign = -cfg.yawSign;
        cfgSave();
        Serial.printf("[CFG] yawSign=%d\n", cfg.yawSign);
    }
    if (rising & ACT_CALIB) imuCalibrate();

    // ---------- 计时 / 页码 ----------
    if (rising & ACT_F5) {
        gSlide = 1;
        gTimerStart = millis();
        gTimerRun = true;
        gTimerElapsed = 0;
    }
    if (rising & ACT_ESC) {
        if (gTimerRun) {
            gTimerElapsed = millis() - gTimerStart;
            gTimerRun = false;
        }
    }
    if (rising & ACT_PGDN) gSlide++;
    if ((rising & ACT_PGUP) && gSlide > 1) gSlide--;

    // ---------- 轻点 Alt 切层（遥控 <-> 打字）----------
    {
        static bool prevAlt = false;
        if (s.alt && !prevAlt) {
            gTvLayer = !gTvLayer;
            cfg.tv = gTvLayer ? 1 : 0;
            cfgSave();
            gToastText = gTvLayer ? "已切到 遥控层" : "已切到 打字层";
            gToastUntil = millis() + 900;
            Serial.printf("[CFG] layer=%s\n", gTvLayer ? "REMOTE" : "TYPING");
        }
        prevAlt = s.alt;
    }

    // ---------- 多媒体（音量）----------
    {
        static uint16_t lastCons = 0;
        if (s.consumer != lastCons) {
            hidConsumer(s.consumer);
            lastCons = s.consumer;
        }
    }

    // ---------- 按住 Opt = 飞鼠 ----------
    if (s.opt) {
        if (!gPointerMode) {
            gPointerMode = true;
            gLastKb[0] = 0xFF;  // 强制下一帧发空报告，释放残留按键
            uint8_t empty[6] = {0};
            hidKeyboard(0, empty);
            gLastKb[0] = 0;
        }

        uint8_t buttons = 0;
        if (s.sp) buttons |= 0x01;               // 空格 = 左键
        if (s.bks) buttons |= 0x02;              // 退格 = 右键
        if (s.ctrl) buttons |= 0x04;             // Ctrl = 中键

        int8_t dx = 0, dy = 0;
        bool moved = pointerStep(dt, dx, dy);

        static uint8_t lastBtn = 0;
        static uint8_t prevWheel = 0;
        uint8_t wheel = 0;
        for (uint8_t u : s.specials) {
            if (u == 0x52) wheel += 1;
            if (u == 0x51) wheel -= 1;
        }
        uint8_t wheelEdge = (wheel != prevWheel) ? wheel : 0;
        prevWheel = wheel;

        if (moved || buttons != lastBtn || wheelEdge) {
            hidMouse(buttons, dx, dy, (int8_t)wheelEdge);
            lastBtn = buttons;
        }
        gStuckBtn = buttons;
    } else {
        if (gPointerMode) {
            gPointerMode = false;
            hidMouse(0, 0, 0, 0);  // 释放所有鼠标键
            gStuckBtn = 0;
        }

        // ---------- 键盘报告 ----------
        uint8_t mods = 0;
        if (s.ctrl) mods |= 0x01;
        // Alt 被征用为切层键，不再当修饰键发出去

        uint8_t keys[6] = {0, 0, 0, 0, 0, 0};
        int n = 0;
        bool needShift = false;

        for (char c : s.chars) {
            if (s.ctrl && c >= 'A' && c <= 'Z') c = c - 'A' + 'a';  // Ctrl 组合不误加 Shift
            bool sh = false;
            uint8_t u = usageFromChar(c, sh);
            if (!u) continue;
            if (sh) needShift = true;
            if (n < 6) keys[n++] = u;
        }
        for (uint8_t u : s.specials) {
            if (n < 6) keys[n++] = u;
        }
        if (needShift) mods |= 0x02;

        hidKeyboard(mods, keys);
    }

    // ---------- UI ----------
    if (millis() - gLastUi > 100) {
        gLastUi = millis();
        gHid->setBatteryLevel(batteryPct());
        drawUI();
    }

    // ---------- 串口命令 ----------
    if (Serial.available()) {
        char c = Serial.read();
        if (c == 'g') debugDump();
        if (c == 'i') bootDump();
#if HID_DEBUG
        if (c == 'n') sendTestTyping();
        if (c == '?') Serial.println("[HELP] g=dump imu, r=reset cfg, n=test typing");
#else
        if (c == '?') Serial.println("[HELP] g=dump imu, r=reset cfg");
#endif
        if (c == 'r') {
            cfg.sens = 1; cfg.pitchSel = 0; cfg.yawSign = 1; cfg.tv = 1;
            gTvLayer = true;
            cfgSave();
            Serial.println("[CFG] reset");
        }
    }

    delay(6);
}
