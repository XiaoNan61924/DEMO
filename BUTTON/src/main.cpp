/**
 * @file    main.cpp
 * @brief   Button + OLED 计数演示
 *
 * @details 接线:
 *          OLED:  VCC→3.3V, GND→GND, SDA→GPIO7, SCL→GPIO1
 *          Button: 一端→GPIO9, 另一端→GND
 *
 *          功能:
 *          按下按键 → 计数 +1（0~9 循环）
 *          OLED 实时显示当前计数值
 */

#include <Arduino.h>
#include "button.h"
#include "oled.h"

Button btn(9);       // 按键: GPIO9, INPUT_PULLUP
Oled   oled(7, 1);  // OLED: SDA=GPIO7, SCL=GPIO1

uint8_t counter = 0;         // 计数器 0~9

void setup() {
    Serial.begin(115200);
    delay(300);

    // ── 初始化 OLED ────────────────────────────────────────
    oled.begin();

    // ── 初始化按键 ────────────────────────────────────────
    btn.begin();

    // ── 初始显示 ──────────────────────────────────────────
    oled.clear();
    oled.showString(1, 1, "Button Counter");
    oled.showString(2, 1, "Press: 0/9");
    oled.display();

    Serial.println("按键计数演示: 按下 GPIO9 按键开始计数 0~9");
}

void loop() {
    // ── 检测按键按下（消抖 + 下降沿，非阻塞） ─────────────
    if (btn.isPressed()) {
        // 计数 +1，0~9 循环
        counter++;
        if (counter > 9) counter = 0;

        // ── 更新 OLED 显示 ─────────────────────────────────
        oled.clear();
        oled.showString(1, 1, "Button Counter");
        oled.showString(2, 1, "Count:");
        oled.showNum(2, 8, counter, 1);         // 显示计数
        oled.showChar(2, 9, '/');
        oled.showNum(2, 10, 9, 1);              // 总数
        oled.showString(4, 1, "Press to next");
        oled.display();

        Serial.print("计数: ");
        Serial.println(counter);
    }
}
