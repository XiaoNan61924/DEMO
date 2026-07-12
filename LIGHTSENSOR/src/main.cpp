/**
 * @file    main.cpp
 * @brief   光敏电阻传感器 + OLED 显示演示程序
 *
 * @details 演示 LightSensor 实例读取 AO 模拟值和 DO 数字量，
 *          并在 OLED 显示屏上实时显示:
 *            - 第 1 行: 标题 "Light Sensor"
 *            - 第 2 行: AO 原始 ADC 值
 *            - 第 3 行: 亮度百分比
 *            - 第 4 行: DO 状态（Bright / Dark）
 *
 *          接线:
 *          ┌──────────────────────────────────────────────────┐
 *          │ 光敏传感器:  VCC→3.3V, GND→GND                   │
 *          │              AO→GPIO14, DO→GPIO46                │
 *          │ OLED:        VCC→3.3V, GND→GND                   │
 *          │              SDA→GPIO7, SCL→GPIO1                │
 *          └──────────────────────────────────────────────────┘
 */

#include <Arduino.h>
#include "lightsensor.h"
#include "oled.h"

/* ================================================================
 * 硬件定义
 * ================================================================ */

// 光敏电阻传感器: AO=GPIO14 (ADC), DO=GPIO46 (数字阈值)
LightSensor ls(14, 46);

// OLED 显示屏: SDA=GPIO7, SCL=GPIO1, I2C 地址 0x3C
Oled oled(7, 1);

/* ================================================================
 * 采样参数
 * ================================================================ */

const uint32_t SAMPLE_INTERVAL = 500;   // 采样间隔 500ms（每秒 2 次）

/* ================================================================
 * 初始化
 * ================================================================ */

void setup() {
    Serial.begin(115200);
    delay(300);

    // ── 初始化光敏传感器 ────────────────────────────────────
    ls.begin();

    // ── 初始化 OLED ──────────────────────────────────────────
    oled.begin();

    // ── 初始显示画面 ─────────────────────────────────────────
    oled.clear();
    oled.showString(1, 1, "Light Sensor");
    oled.showString(2, 1, "AO:----");
    oled.showString(3, 1, "Bright:---%");
    oled.showString(4, 1, "DO:----");
    oled.display();

    Serial.println("=== 光敏传感器 + OLED 显示演示 ===");
    Serial.println("AO=GPIO14 (ADC), DO=GPIO46 (数字阈值)");
    Serial.println("OLED: SDA=GPIO7, SCL=GPIO1\n");
}

/* ================================================================
 * 主循环
 * ================================================================ */

void loop() {
    // ── 定时采样（非阻塞，基于 millis()） ──────────────────
    static unsigned long lastSample = 0;
    unsigned long now = millis();

    if (now - lastSample >= SAMPLE_INTERVAL) {
        lastSample = now;

        // ── 读取传感器数据 ──────────────────────────────────
        uint16_t aoRaw  = ls.readAO();               // AO 原始 ADC 值
        uint8_t  pct    = ls.getBrightnessPercent(); // 亮度百分比
        bool     isDark = ls.readDO();               // DO 状态

        // ── 更新 OLED 显示 ──────────────────────────────────
        oled.clear();
        oled.showString(1, 1, "Light Sensor");

        // AO 原始值: 显示为 "AO: XXXX"
        oled.showString(2, 1, "AO:");
        oled.showNum(2, 5, aoRaw, 4);               // 4 位数字

        // 亮度百分比: 显示为 "Bright: XXX%"
        oled.showString(3, 1, "Bright:");
        oled.showNum(3, 9, pct, 3);                 // 3 位百分比
        oled.showChar(3, 12, '%');

        // DO 状态: 显示为 "DO: Bright" 或 "DO: Dark  "
        oled.showString(4, 1, "DO:");
        if (isDark) {
            oled.showString(4, 5, "Dark ");
        } else {
            oled.showString(4, 5, "Bright");
        }

        oled.display();

        // ── 串口调试输出 ────────────────────────────────────
        Serial.print("AO=");
        Serial.print(aoRaw);
        Serial.print("/4095 (");
        Serial.print(pct);
        Serial.print("%)  DO=");
        Serial.print(isDark ? "HIGH" : "LOW");
        Serial.print(" -> ");
        Serial.println(isDark ? "Dark" : "Bright");
    }

    // ── 非阻塞更新函数桩（调用无效果，预留未来扩展） ─────
    ls.update();
}
