/**
 * @file    main.cpp
 * @brief   LED 控制模块 — 呼吸灯演示程序
 *
 * @details 演示 5 路 Led 实例依次呼吸：
 *           每个 LED 以非阻塞方式独立运行呼吸灯状态机，
 *           5s 完成一次 灭→亮→灭 渐变，等待 5s 后重复。
 *           5 个 LED 依次间隔 2s 启动，形成波浪呼吸效果。
 *
 *          硬件接线：
 *          ┌──────────────────────────────────────────┐
 *          │ LED1~5:  VCC→3.3V,  GND→GPIO1/7/6/5/4  │
 *          └──────────────────────────────────────────┘
 */

#include <Arduino.h>
#include "led.h"

/* ================================================================
 * 硬件定义
 * ================================================================ */

// 5 路 LED 实例（低电平有效：VCC→3.3V, GND→GPIO）
Led led1(1);
Led led2(7);
Led led3(6);
Led led4(5);
Led led5(4, false);

/* ================================================================
 * 呼吸参数
 * ================================================================ */

const uint32_t BREATH_CYCLE = 5000;   // 呼吸周期 5s（灭→亮→灭）
const uint32_t BREATH_WAIT  = 5000;   // 等待时间 5s（LED 保持熄灭）
const uint32_t STAGGER_MS   = 2000;   // 各 LED 启动间隔 2s（形成波浪）

/* ================================================================
 * 初始化
 * ================================================================ */

void setup() {
    Serial.begin(115200);
    delay(300);

    // ── 初始化 5 路 LED ────────────────────────────────────────
    led1.begin();
    led2.begin();
    led3.begin();
    led4.begin();
    led5.begin();

    // ── 依次启动呼吸灯（每个间隔 STAGGER_MS） ──────────────────
    led1.breath(BREATH_CYCLE, BREATH_WAIT);
    delay(STAGGER_MS);

    led2.breath(BREATH_CYCLE, BREATH_WAIT);
    delay(STAGGER_MS);

    led3.breath(BREATH_CYCLE, BREATH_WAIT);
    delay(STAGGER_MS);

    led4.breath(BREATH_CYCLE, BREATH_WAIT);
    delay(STAGGER_MS);

    led5.breath(BREATH_CYCLE, BREATH_WAIT);

    Serial.println("=== 呼吸灯演示 ===");
    Serial.println("5 路 LED 波浪呼吸: 5s 渐变 + 5s 等待, 间隔 2s 启动");
    Serial.println("串口每秒输出各 LED 当前亮度\n");
}

/* ================================================================
 * 主循环
 * ================================================================ */

void loop() {
    // ── 核心：每个 LED 独立运行呼吸状态机（非阻塞） ─────────
    led1.update();
    led2.update();
    led3.update();
    led4.update();
    led5.update();

    // ── 串口调试输出（每秒一次） ────────────────────────────
    static unsigned long lastPrint = 0;
    if (millis() - lastPrint >= 1000) {
        lastPrint = millis();

        Serial.print("LED亮度: ");
        Led* leds[5] = {&led1, &led2, &led3, &led4, &led5};
        for (uint8_t i = 0; i < 5; i++) {
            Serial.print(i + 1);
            Serial.print("=");
            Serial.print(leds[i]->getBrightness());
            Serial.print("/255");
            if (i < 4) Serial.print("  ");
        }
        Serial.println();
    }
}
