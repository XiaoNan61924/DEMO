/**
 * @file    main.cpp
 * @brief   蜂鸣器控制模块 — 按键音量调节演示程序
 *
 * @details 演示 1 路有源蜂鸣器 + 2 个按键 + OLED 显示的音量控制系统:
 *          1. 上电蜂鸣器以 50% 音量持续鸣叫
 *          2. 按键+ (GPIO12): 按下音量 +1%（上限 100%）
 *          3. 按键- (GPIO9):  按下音量 -1%（下限 0%，0%=静音）
 *          4. OLED 实时显示当前音量和蜂鸣器状态
 *          5. 非阻塞按键扫描 + OLED 刷新，蜂鸣器持续运行
 *
 *          硬件接线：
 *          ┌──────────────────────────────────────────────────┐
 *          │ Buzzer: VCC→3.3V, GND→GND, I/O→GPIO4            │
 *          │ Button+: 一端→GPIO12, 另一端→GND                  │
 *          │ Button-: 一端→GPIO9,  另一端→GND                  │
 *          │ OLED:   VCC→3.3V, GND→GND, SCL→GPIO1, SDA→GPIO7 │
 *          └──────────────────────────────────────────────────┘
 */

#include <Arduino.h>
#include "buzzer.h"
#include "button.h"
#include "oled.h"

/* ================================================================
 * 硬件定义
 * ================================================================ */

Buzzer buzzer(4);            // I/O→GPIO4, VCC→3.3V, GND→GND（低有效, GPIO=LOW 时响）

Button btnUp(12);            // 按键+: GPIO12→GND, 音量 +1%
Button btnDown(9);           // 按键-: GPIO9→GND,  音量 -1%

Oled   oled(7, 1);           // OLED: SDA=GPIO7, SCL=GPIO1

/* ================================================================
 * 初始化
 * ================================================================ */

void setup() {
    Serial.begin(115200);
    delay(300);

    // ── 初始化蜂鸣器 ────────────────────────────────────────
    buzzer.begin();
    buzzer.setVolume(50);       // 初始音量 50%
    buzzer.on();                // 上电即鸣叫

    // ── 初始化按键 ──────────────────────────────────────────
    btnUp.begin();
    btnDown.begin();

    // ── 初始化 OLED ────────────────────────────────────────
    oled.begin();
    oled.clear();
    oled.showString(1, 1, "Buzzer Control");
    oled.showString(2, 1, "Volume:");
    oled.showNum(2, 9, buzzer.getVolume(), 3);
    oled.showChar(2, 12, '%');
    oled.showString(4, 1, "Btn+/- adjust");
    oled.display();

    Serial.println("=== 蜂鸣器音量控制演示 ===");
    Serial.println("蜂鸣器: GPIO4 (持续鸣叫, 初始音量 50%)");
    Serial.println("按键+: GPIO12 (+1%)  按键-: GPIO9 (-1%)");
    Serial.println("OLED: SDA=GPIO7, SCL=GPIO1");
    Serial.print("当前音量: ");
    Serial.println(buzzer.getVolume());
}

/* ================================================================
 * 主循环
 * ================================================================ */

void loop() {
    // ── 核心: 更新蜂鸣器状态机 ──────────────────────────
    buzzer.update();

    // ── 按键+ 检测（非阻塞，消抖 + 下降沿） ────────────
    if (btnUp.isPressed()) {
        buzzer.volumeUp();                          // 音量 +1%
        Serial.print("音量+ → ");
        Serial.print(buzzer.getVolume());
        Serial.println("%");
    }

    // ── 按键- 检测（非阻塞，消抖 + 下降沿） ────────────
    if (btnDown.isPressed()) {
        buzzer.volumeDown();                        // 音量 -1%
        Serial.print("音量- → ");
        Serial.print(buzzer.getVolume());
        Serial.println("%");
    }

    // ── OLED 实时刷新（每 200ms 更新一次，减少 I2C 开销）───
    static unsigned long lastDisplay = 0;
    if (millis() - lastDisplay >= 200) {
        lastDisplay = millis();

        oled.clear();

        // 第1行: 标题
        oled.showString(1, 1, "Buzzer Control");

        // 第2行: 音量百分比
        oled.showString(2, 1, "Volume:");
        oled.showNum(2, 9, buzzer.getVolume(), 3);
        oled.showChar(2, 12, '%');
        /*
         * 音量进度条: 第2行后半段 (第14~16列)
         *
         * 字符映射（基于 OLED 8×16 字体）:
         *   空格(全灭) → 空
         *   '=' → 等号（全高竖条，视觉上接近满格）
         *
         * 进度条算法:
         *   音量 1%=0格, 33%=1格, 66%=2格, 100%=3格
         *   极简设计，3 列可区分 4 种大致音量区间
         */
        uint8_t bars = (uint8_t)(((uint16_t)buzzer.getVolume() * 3) / 100);
        for (uint8_t i = 0; i < 3; i++) {
            oled.showChar(2, 14 + i, (i < bars) ? '=' : ' ');
        }

        // 第3行: 状态
        oled.showString(3, 1, "State:");
        if (buzzer.read()) {
            oled.showString(3, 8, "ON ");
        } else {
            oled.showString(3, 8, "OFF");
        }

        // 第4行: 按键提示
        oled.showString(4, 1, "+/- adjust vol");

        oled.display();
    }
}
