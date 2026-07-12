# LightSensor 光敏电阻传感器模块 - ESP32-S3-UNO

## 型号
WROOM-1-N16R8

## 文件结构

```
LIGHTSENSOR
├── data
├── include             # .h 文件
│   ├── lightsensor.h   # 光敏传感器控制类声明
│   └── oled.h          # OLED 控制类声明（SSD1306 I2C, 128×64）
├── lib
├── src                 # .cpp 文件
│   ├── LIGHTSENSOR
│   │   └── lightsensor.cpp  # 光敏传感器控制类实现（AO ADC + DO GPIO）
│   ├── OLED
│   │   └── oled.cpp         # OLED 控制类实现（Wire I2C + SSD1306）
│   └── main.cpp        # 演示程序：AO/DO 读取 + OLED 实时显示
├── platformio.ini
└── README.md           # GPIO 口接线说明 / 文件结构说明
```

## GPIO 口接线说明

### 光敏电阻传感器（4 线制）

```
光敏电阻传感器
VCC -> 3.3V
GND -> GND
AO  -> GPIO14      (ADC 模拟输入，0~3.3V)
DO  -> GPIO46      (数字阈值输出，HIGH=暗, LOW=亮)
```

> **模块引脚说明:**
> - **AO** (Analog Output): 模拟电压输出，光照越强电压越高（0~3.3V 范围），对应 ADC 原始值 0~4095。
> - **DO** (Digital Output): 数字阈值输出，由板载电位器调节阈值。
>   - 光线**亮**（高于阈值）→ DO = LOW
>   - 光线**暗**（低于阈值）→ DO = HIGH
> - **电位器**: 顺时针调节 → 灵敏度增加（阈值升高），检测更亮的光照。

### OLED（4 针脚 I2C，SSD1306，128×64，0.96 寸）

```
OLED
VCC -> 3.3V
GND -> GND
SCL -> GPIO1
SDA -> GPIO7
```

> I2C 地址默认为 0x3C（Arduino Wire 7 位地址）。
> 若模块 SA0 引脚接高电平，地址为 0x3D，
> 构造时传入 `Oled oled(7, 1, 0x3D);` 即可。

## 使用方式

### 1. 复制文件

```
你的项目/
├── include/
│   ├── lightsensor.h    ← 复制此文件
│   └── oled.h           ← 复制此文件（如需 OLED）
├── src/
│   ├── LIGHTSENSOR/
│   │   └── lightsensor.cpp  ← 复制此文件
│   ├── OLED/
│   │   └── oled.cpp         ← 复制此文件（如需 OLED）
│   └── main.cpp
└── platformio.ini
```

### 2. 基本用法（仅读取 AO + DO，无 OLED）

```cpp
#include "lightsensor.h"

LightSensor ls(14, 46);   // AO=GPIO14, DO=GPIO46

void setup() {
    Serial.begin(115200);
    ls.begin();
}

void loop() {
    uint16_t ao  = ls.readAO();                // 读取 AO ADC 值
    uint8_t  pct = ls.getBrightnessPercent();  // 亮度百分比 0~100%
    bool  isDark = ls.isDark();                // 是否暗（DO=HIGH）

    Serial.print("AO=");
    Serial.print(ao);
    Serial.print("/4095 (");
    Serial.print(pct);
    Serial.print("%)  ");
    Serial.println(isDark ? "Dark" : "Bright");

    delay(500);
}
```

### 3. 配合 OLED 显示（推荐）

```cpp
#include "lightsensor.h"
#include "oled.h"

LightSensor ls(14, 46);
Oled oled(7, 1);                 // SDA=GPIO7, SCL=GPIO1

void setup() {
    ls.begin();
    oled.begin();
}

void loop() {
    uint16_t ao  = ls.readAO();
    uint8_t  pct = ls.getBrightnessPercent();

    oled.clear();
    oled.showString(1, 1, "Light Sensor");
    oled.showString(2, 1, "AO:");
    oled.showNum(2, 5, ao, 4);
    oled.showString(3, 1, "Bright:");
    oled.showNum(3, 9, pct, 3);
    oled.showChar(3, 12, '%');
    oled.showString(4, 1, ls.isDark() ? "DO:Dark " : "DO:Bright");
    oled.display();

    delay(500);
}
```

### 4. 仅使用 AO 或仅使用 DO

```cpp
// 仅使用 AO 模拟量（不需要 DO）
LightSensor ls(14, 255);   // AO=14, DO=未使用

// 仅使用 DO 数字量（不需要 AO）
LightSensor ls(255, 46);   // AO=未使用, DO=46
```

> 传入 255 表示不使用该引脚，对应的 read 函数将跳过硬件读取。

### 5. 多传感器并行

```cpp
LightSensor ls1(14, 46);     // 传感器 1
LightSensor ls2(15, 47);     // 传感器 2

void setup() {
    ls1.begin();  ls2.begin();
}
void loop() {
    Serial.print("LS1="); Serial.print(ls1.readAO());
    Serial.print(" LS2="); Serial.println(ls2.readAO());
    delay(500);
}
```

## API 参考

### 构造与初始化

| 函数 | 说明 |
|------|------|
| `LightSensor(aoPin, doPin)` | 构造：指定 AO 引脚和 DO 引脚（255=不使用） |
| `begin()` | 初始化 GPIO 为 INPUT 模式 |

### 硬件读取

| 函数 | 说明 |
|------|------|
| `readAO()` | 读取 AO 模拟值（`analogRead`），返回 0~4095 |
| `readDO()` | 读取 DO 数字量（`digitalRead`），返回 HIGH(暗) / LOW(亮) |

### 缓存读取

| 函数 | 说明 |
|------|------|
| `getAO()` | 获取缓存的 AO 值（不触发硬件读取） |
| `getDO()` | 获取缓存的 DO 值（不触发硬件读取） |

### 状态判断

| 函数 | 说明 |
|------|------|
| `isDark()` | 是否暗（DO=HIGH），触发硬件读取 |
| `isBright()` | 是否亮（DO=LOW），触发硬件读取 |

### 亮度换算

| 函数 | 说明 |
|------|------|
| `getBrightnessPercent()` | AO 值 → 亮度百分比 0~100%（使用缓存值） |

### 非阻塞更新

| 函数 | 说明 |
|------|------|
| `update()` | 非阻塞轮询更新（函数桩，预留未来扩展） |

### 常量

| 常量 | 数值 | 说明 |
|------|------|------|
| `ADC_MAX` | 4095 | ESP32-S3 12 bit ADC 最大值 |

## 设计说明

- **参照**: STM32 参考代码光敏电阻传感器例程 (`4-光敏电阻传感器`) + LED/BUTTON 模块封装规范
- **硬件直读**: 每次 `readAO()` / `readDO()` 调用 `analogRead()` / `digitalRead()` 直接读取硬件
- **缓存机制**: `getAO()` / `getDO()` 返回缓存值，避免同帧重复硬件读取
- **引脚哨兵值**: 构造时传入 255 表示不使用该引脚，`readAO(255)` / `readDO(255)` 静默返回缓存值
- **DO 逻辑**: 与参考例程同步 — 暗=HIGH, 亮=LOW
- **依赖**: 仅 `Arduino.h`（analogRead / digitalRead / pinMode），无外部库
