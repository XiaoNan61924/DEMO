/**
 * @file    main.cpp
 * @brief   OLED 显示模块演示
 *
 * @details 接线: VCC→3.3V, GND→GND, SDA→GPIO7, SCL→GPIO1
 *          构造: Oled(sda, scl) → Oled(7, 1)
 */

#include <Arduino.h>
#include "oled.h"

Oled oled(7, 1);   // SDA=GPIO7, SCL=GPIO1

void setup() {
    Serial.begin(115200);
    delay(300);

    oled.begin();
    oled.clear();
    oled.showString(1, 1, "XiaoNan");
    oled.showString(2, 1, "FSY");
    oled.showString(3, 1, "XiaoNan");
    oled.showString(4, 1, "FSY");
    oled.display();

    Serial.println("OLED: XiaoNan / FSY");
}

void loop() { }
