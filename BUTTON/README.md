# Button 按键模块 - ESP32-S3-UNO

## 型号
WROOM-1-N16R8

## 文件结构

```
BUTTON
├── data
├── include             # .h 文件
│   └── button.h        # 单按键控制类声明
├── lib
├── src                 # .cpp 文件
│   ├── BUTTON
│   │   └── button.cpp  # 单按键控制类实现
│   └── main.cpp        # 按键 + OLED 计数演示
├── platformio.ini
└── README.md           # GPIO 口接线说明 / 文件结构说明
```

## GPIO 口接线说明

### 按键（一端接 GPIO，另一端接 GND）

```
按键
一端 -> GPIO9
另一端 -> GND
```

> 使用内部上拉 (INPUT_PULLUP):
> - 未按下: digitalRead() = HIGH
> - 按下:   digitalRead() = LOW（导通到 GND）
>
> 消抖时间默认 20ms（参照 STM32 参考代码 Key 模块）。

### 多按键使用

```cpp
Button btn1(9);      // GPIO9
Button btn2(10);     // GPIO10
Button btn3(11);     // GPIO11
```

## 使用方式

### 1. 复制文件

```
你的项目/
├── include/
│   └── button.h       ← 复制此文件
├── src/
│   ├── BUTTON/
│   │   └── button.cpp ← 复制此文件
│   └── main.cpp
└── platformio.ini
```

### 2. 非阻塞检测（推荐）

```cpp
#include "button.h"

Button btn(9);

void setup() { btn.begin(); }

void loop() {
    if (btn.isPressed()) {
        Serial.println("按键按下");
    }
}
```

### 3. 阻塞等待

```cpp
void loop() {
    btn.waitForPress();  // 卡住直到按下并松手
    Serial.println("检测到按键");
}
```

### 4. 长按检测

```cpp
if (btn.isHeld() && btn.holdTime() > 1000) {
    Serial.println("长按 > 1 秒");
}
```

## API 参考

### 构造与初始化

| 函数 | 说明 |
|------|------|
| `Button(pin, debounceMs=20)` | 构造：指定 GPIO 和消抖时间 |
| `begin()` | 初始化 GPIO 为 INPUT_PULLUP |

### 读取操作

| 函数 | 说明 |
|------|------|
| `raw()` | 读原始电平（无消抖） |
| `isPressed()` | 消抖 + 下降沿检测（非阻塞，边沿触发） |
| `isReleased()` | 消抖 + 上升沿检测（非阻塞，边沿触发） |
| `waitForPress()` | 阻塞等待按下并松手 |
| `isHeld()` | 是否按住中（持续触发） |
| `holdTime()` | 按住持续时间 (ms) |

## 设计说明

- **参照**: STM32 参考代码 Key 模块（`3-4 按键控制LED/Hardware/Key.c`）
- **消抖**: 20ms 延迟 + 电平变化计时（非阻塞基于 millis()）
- **边沿触发**: isPressed()/isReleased() 每次按下/松手只触发一次
- **单按键封装**: 每个 `Button` 实例独立管理一个 GPIO，互不影响
