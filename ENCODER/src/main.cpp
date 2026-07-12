/**
 * @file    main.cpp
 * @brief   增量式旋转编码器 + OLED 计数显示演示
 *
 * @details 接线:
 *          ┌──────────────────────────────────────────────────┐
 *          │ 编码器:     VCC→3.3V, GND→GND                    │
 *          │             CLK (A 相)→GPIO4                     │
 *          │             DT  (B 相)→GPIO20                    │
 *          │             按键 SW→不使用                        │
 *          │                                                  │
 *          │ OLED:       VCC→3.3V, GND→GND                    │
 *          │             SDA→GPIO7, SCL→GPIO1                 │
 *          └──────────────────────────────────────────────────┘
 *
 *          功能:
 *          旋转编码器 → 中断驱动 4 倍频计数（默认模式）
 *          OLED 第 1 行: 标题
 *          OLED 第 2 行: 累计计数值（signed，含符号）
 *          OLED 第 3 行: 旋转方向（CW / CCW / STOP）
 *          OLED 第 4 行: 旋转速度（Hz）
 *          串口同步输出
 */

#include <Arduino.h>
#include "encoder.h"
#include "oled.h"

/* ================================================================
 * 硬件定义
 * ================================================================ */

// 增量式旋转编码器: CLK=GPIO4, DT=GPIO20（中断模式 4 倍频）
Encoder enc(4, 20);

// OLED 显示屏: SDA=GPIO7, SCL=GPIO1, I2C 地址 0x3C
Oled oled(7, 1);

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

    // ── 初始化编码器 ──────────────────────────────────────
    enc.begin();
    Serial.println("编码器: CLK=GPIO4, DT=GPIO20 (中断模式, 4倍频)");
    Serial.println("顺时针旋转 → 计数增加 (+)");
    Serial.println("逆时针旋转 → 计数减少 (-)");

    // ── 初始化 OLED ────────────────────────────────────────
    oled.begin();
    oled.clear();
    oled.showString(1, 1, "Encoder Test");
    oled.showString(2, 1, "Count: 0");
    oled.showString(3, 1, "Dir: STOP");
    oled.showString(4, 1, "Speed: 0.0 Hz");
    oled.display();
    Serial.println("OLED: SDA=GPIO7, SCL=GPIO1");

    Serial.println("\n=== 旋转编码器 + OLED 计数演示 ===");
    Serial.println("旋转编码器 → OLED 实时显示计数/方向/速度\n");
}

/* ================================================================
 * 主循环
 * ================================================================ */

void loop() {
    // ── 编码器更新（中断模式下直接 return，零开销） ────
    enc.update();

    // ── 定时更新 OLED 显示 ────────────────────────────────
    static unsigned long lastDisplay = 0;
    if (millis() - lastDisplay >= DISPLAY_INTERVAL) {
        lastDisplay = millis();

        int32_t count = enc.getCount();
        int8_t  dir   = enc.getDirection();
        float   speed = enc.getSpeed();

        // ── OLED 第 1 行: 标题 ──────────────────────────
        oled.clear();
        oled.showString(1, 1, "Encoder Count:");

        // ── OLED 第 2 行: 计数值（含符号） ─────────────
        oled.showSignedNum(2, 1, count, 10);

        // ── OLED 第 3 行: 方向 ─────────────────────────
        const char* dirStr;
        if (enc.isRotating()) {
            dirStr = (dir > 0) ? "Dir: CW >>>>" : "Dir: CCW <<<<";
        } else {
            dirStr = "Dir: STOP     ";
        }
        oled.showString(3, 1, dirStr);

        // ── OLED 第 4 行: 速度 ─────────────────────────
        oled.showString(4, 1, "Speed:");
        oled.showFloat(4, 7, speed, 3, 1);
        oled.showString(4, 14, "Hz");

        oled.display();

        // ── 串口调试输出 ────────────────────────────────
        Serial.print("Count=");
        Serial.print(count);
        Serial.print("  Dir=");
        Serial.print(dir > 0 ? "CW " : (dir < 0 ? "CCW" : "STOP"));
        Serial.print("  Speed=");
        Serial.print(speed);
        Serial.print(" Hz  Rotating=");
        Serial.println(enc.isRotating() ? "YES" : "NO");
    }
}
