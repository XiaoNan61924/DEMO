/**
 * @file    main.cpp
 * @brief   对射式红外传感器计次 + OLED 显示 + 阈值 LED 指示灯演示
 *
 * @details 接线:
 *          ┌──────────────────────────────────────────────────┐
 *          │ 计数传感器:  VCC→3.3V, GND→GND                    │
 *          │              DO→GPIO18, AO→GPIO11                 │
 *          │ LED 指示灯:  GND→GPIO3, VCC→3.3V                  │
 *          │              （低电平点亮，阈值到达时亮起）         │
 *          │ 清零按钮:    IO→GND, IO→GPIO46                     │
 *          │              （按下将计数值清零）                   │
 *          │ OLED:        VCC→3.3V, GND→GND                    │
 *          │              SDA→GPIO7, SCL→GPIO1                 │
 *          └──────────────────────────────────────────────────┘
 *
 *          功能:
 *          遮挡红外对射 → 计数 +1（中断触发，防抖 1000μs）
 *          计数达阈值 10 → LED 亮起（GPIO3 LOW）
 *          按下按钮 → 计数清零 + LED 熄灭
 *          OLED 第 1 行显示阈值，第 2 行显示当前计数
 *
 *          参照 STM32 参考代码 5-1 对射式红外传感器计次。
 */

#include <Arduino.h>
#include "countsensor.h"
#include "oled.h"
#include "button.h"

/* ================================================================
 * 硬件定义
 * ================================================================ */

// 对射式红外计数传感器: DO=GPIO18 (中断计数), AO=GPIO11 (函数桩)
CountSensor cs(18, 11);

// OLED 显示屏: SDA=GPIO7, SCL=GPIO1, I2C 地址 0x3C
Oled oled(7, 1);

// 清零按钮: GPIO46, INPUT_PULLUP（按下→GND）
Button btnClear(46);

// LED 阈值指示灯: GPIO3（低电平点亮）
const uint8_t LED_PIN = 3;

/* ================================================================
 * 参数配置
 * ================================================================ */

const uint32_t DISPLAY_INTERVAL = 200;   // OLED 刷新间隔 200ms

/* ================================================================
 * 初始化
 * ================================================================ */

void setup() {
    Serial.begin(115200);
    delay(300);

    // ── 初始化计数传感器 ────────────────────────────────────
    cs.begin();
    cs.setThreshold(10);
    Serial.println("计数传感器: DO=GPIO18 (中断), AO=GPIO11 (函数桩)");

    // ── 初始化 OLED ──────────────────────────────────────────
    oled.begin();
    oled.clear();
    oled.showString(1, 1, "Threshold:10");
    oled.showString(2, 1, "Count:0");
    oled.display();
    Serial.println("OLED: SDA=GPIO7, SCL=GPIO1");

    // ── 初始化 LED ───────────────────────────────────────────
    pinMode(LED_PIN, OUTPUT);
    digitalWrite(LED_PIN, HIGH);    // 初始熄灭（高电平=熄灭）
    Serial.println("LED 指示灯: GPIO3 (阈值到达时亮起)");

    // ── 初始化清零按钮 ──────────────────────────────────────
    btnClear.begin();
    Serial.println("清零按钮: GPIO46 (按下清零)");

    Serial.println("\n=== 对射式红外传感器计次演示 ===");
    Serial.println("遮挡红外对射 → 计数+1, 达10次 → LED亮, 按键→清零\n");
}

/* ================================================================
 * 主循环
 * ================================================================ */

void loop() {
    static unsigned long lastDisplay = 0;

    // ── 检测清零按钮 ────────────────────────────────────────
    if (btnClear.isPressed()) {
        cs.resetCount();
        digitalWrite(LED_PIN, HIGH);    // LED 熄灭（高电平）
        Serial.println(">>> 计数已清零 <<<");
    }

    // ── 阈值检测 ────────────────────────────────────────────
    if (cs.isThresholdReached() && digitalRead(LED_PIN) == HIGH) {
        digitalWrite(LED_PIN, LOW);     // LED 点亮（低电平）
        Serial.println("*** 阈值到达! 计数 >= 10 ***");
    }

    // ── 定时更新 OLED 显示 ──────────────────────────────────
    if (millis() - lastDisplay >= DISPLAY_INTERVAL) {
        lastDisplay = millis();

        oled.clear();
        oled.showString(1, 1, "Threshold:");
        oled.showNum(1, 11, cs.getThreshold(), 2);
        oled.showString(2, 1, "Count:");
        oled.showNum(2, 8, cs.getCount(), 10);     // 最多 10 位数字
        oled.display();

        // 串口调试输出
        Serial.print("Count=");
        Serial.print(cs.getCount());
        Serial.print(", Threshold=");
        Serial.print(cs.getThreshold());
        Serial.print(", LED=");
        Serial.print(digitalRead(LED_PIN) == LOW ? "ON" : "OFF");
        Serial.print(", DO=");
        Serial.println(cs.readDO() ? "Blocked" : "Clear");
    }

    // ── 非阻塞更新函数桩（调用无效果，预留未来扩展） ─────
    cs.update();
}
