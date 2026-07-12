# CountSensor 对射式红外传感器计次模块 - ESP32-S3-UNO

## 型号
WROOM-1-N16R8

## 文件结构

```
COUNTSENSOR
├── data
├── include             # .h 文件
│   ├── countsensor.h   # 对射式红外计数传感器类声明
│   ├── oled.h          # OLED 控制类声明（SSD1306 I2C, 128×64）
│   └── button.h        # 单按键控制类声明
├── lib
├── src                 # .cpp 文件
│   ├── COUNTSENSOR
│   │   └── countsensor.cpp  # 计数传感器类实现（中断计数 + 防抖）
│   ├── OLED
│   │   └── oled.cpp         # OLED 控制类实现（Wire I2C + SSD1306）
│   ├── BUTTON
│   │   └── button.cpp       # 按键控制类实现（消抖 + 边沿检测）
│   └── main.cpp        # 演示程序：计数 + OLED 显示 + LED 阈值指示 + 按钮清零
├── platformio.ini
└── README.md           # GPIO 口接线说明 / 文件结构说明
```

## GPIO 口接线说明

### 对射式红外传感器（计数传感器）

```
对射式红外传感器
VCC -> 3.3V
GND -> GND
DO  -> GPIO18      (数字输出，中断计数)
AO  -> GPIO11      (模拟输出，函数桩预留)
```

> **模块引脚说明:**
> - **DO** (Digital Output): 数字输出，遮挡状态变化触发计数。
>   - 无遮挡 → DO = HIGH（内部上拉）
>   - 有遮挡 → DO = LOW  → 触发下降沿中断，计数 +1
> - **AO** (Analog Output): 模拟电压输出（当前为函数桩，不实现功能）。
> - **计数方式**: 硬件中断（FALLING）+ 时间门控防抖（1000μs）。
>   参照 STM32 参考代码 `5-1 对射式红外传感器计次` 的 EXTI 中断模式。

### LED 阈值指示灯

```
LED
GND -> GPIO3
VCC -> 3.3V
```

> 低电平点亮（GPIO3 LOW = LED ON）:
> - 计数 <  阈值: LED 熄灭（GPIO3 = HIGH）
> - 计数 >= 阈值: LED 亮起（GPIO3 = LOW）
> - 按下清零按钮后 LED 熄灭

### 清零按钮

```
按钮
一端 -> GPIO46
另一端 -> GND
```

> 使用内部上拉 (INPUT_PULLUP):
> - 未按下: digitalRead() = HIGH
> - 按下:   digitalRead() = LOW
> - 按下后计数值归零 + LED 熄灭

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
│   ├── countsensor.h    ← 复制此文件
│   ├── oled.h           ← 复制此文件（如需 OLED）
│   └── button.h         ← 复制此文件（如需按键清零）
├── src/
│   ├── COUNTSENSOR/
│   │   └── countsensor.cpp  ← 复制此文件
│   ├── OLED/
│   │   └── oled.cpp         ← 复制此文件（如需 OLED）
│   ├── BUTTON/
│   │   └── button.cpp       ← 复制此文件（如需按键清零）
│   └── main.cpp
└── platformio.ini
```

### 2. 基本用法（仅计数，无 OLED + LED）

```cpp
#include "countsensor.h"

CountSensor cs(18, 11);    // DO=GPIO18, AO=GPIO11

void setup() {
    Serial.begin(115200);
    cs.begin();
    cs.setThreshold(10);   // 每 10 次触发阈值
}

void loop() {
    Serial.print("Count: ");
    Serial.println(cs.getCount());

    if (cs.isThresholdReached()) {
        Serial.println("阈值到达!");
        cs.resetCount();   // 清零重新计数
    }

    delay(200);
}
```

### 3. 配合 OLED + LED + 按钮（推荐，完整演示）

```cpp
#include "countsensor.h"
#include "oled.h"
#include "button.h"

CountSensor cs(18, 11);
Oled oled(7, 1);
Button btnClear(46);
const uint8_t LED_PIN = 3;

void setup() {
    cs.begin();
    cs.setThreshold(10);
    oled.begin();
    btnClear.begin();
    pinMode(LED_PIN, OUTPUT);
    digitalWrite(LED_PIN, HIGH);
}

void loop() {
    // 清零按钮
    if (btnClear.isPressed()) {
        cs.resetCount();
        digitalWrite(LED_PIN, HIGH);
    }

    // 阈值检测 → 亮灯
    if (cs.isThresholdReached()) {
        digitalWrite(LED_PIN, LOW);
    }

    // OLED 显示
    oled.clear();
    oled.showString(1, 1, "Threshold:");
    oled.showNum(1, 11, cs.getThreshold(), 2);
    oled.showString(2, 1, "Count:");
    oled.showNum(2, 8, cs.getCount(), 10);
    oled.display();

    delay(200);
}
```

### 4. 仅使用 DO，不使用 AO

```cpp
CountSensor cs(18, 255);   // DO=18, AO=未使用
```

> 传入 255 表示不使用该引脚。

### 5. 多传感器并行

```cpp
CountSensor cs1(18, 11);    // 传感器 1
CountSensor cs2(19, 12);    // 传感器 2

void setup() {
    cs1.begin();
    cs1.setThreshold(10);
    cs2.begin();
    cs2.setThreshold(20);
}

void loop() {
    Serial.print("CS1="); Serial.println(cs1.getCount());
    Serial.print("CS2="); Serial.println(cs2.getCount());
    delay(500);
}
```

## API 参考

### 构造与初始化

| 函数 | 说明 |
|------|------|
| `CountSensor(doPin, aoPin=255)` | 构造：指定 DO 引脚和 AO 引脚（255=不使用） |
| `begin()` | 初始化 GPIO（INPUT_PULLUP）+ 绑定硬件中断（FALLING） |

### 计数操作

| 函数 | 说明 |
|------|------|
| `getCount()` | 获取当前计数值（0~4294967295），ISR 中自增 |
| `resetCount()` | 重置计数值为 0，同时清除阈值到达标记 |

### 阈值管理

| 函数 | 说明 |
|------|------|
| `setThreshold(threshold)` | 设置计数阈值（默认 10），0=禁用阈值检测 |
| `getThreshold()` | 获取当前阈值设置 |
| `isThresholdReached()` | 检测计数是否 ≥ 阈值（到达后保持 true 直到 resetCount） |

### 传感器状态读取

| 函数 | 说明 |
|------|------|
| `readDO()` | 读取 DO 数字量（触发硬件读取），true=有遮挡(LOW), false=无遮挡(HIGH) |
| `getDO()` | 获取缓存的 DO 值（不触发硬件读取） |
| `isBlocked()` | 是否有遮挡（等价于 readDO() == true） |
| `isClear()` | 是否无遮挡（等价于 readDO() == false） |

### 模拟读取（函数桩）

| 函数 | 说明 |
|------|------|
| `readAO()` | 读取 AO 模拟值（函数桩，固定返回 0） |

### 非阻塞更新（函数桩）

| 函数 | 说明 |
|------|------|
| `update()` | 非阻塞轮询更新（函数桩，预留未来扩展） |

### 常量

| 常量 | 数值 | 说明 |
|------|------|------|
| `DEFAULT_THRESHOLD` | 10 | 默认阈值 |
| `DEFAULT_DEBOUNCE_US` | 1000 | 默认防抖时间（微秒） |

## 设计说明

- **参照**: STM32 参考代码 `5-1 对射式红外传感器计次`（`CountSensor.h/c`）+ BUTTON/LIGHTSENSOR 模块封装规范
- **中断驱动**: 使用 `attachInterrupt(FALLING)` 替代 STM32 的 `EXTI15_10_IRQHandler`，ISR 内时间门控 + 二次电平确认防抖
- **防抖策略**（参照 STM32 参考代码 EXTI 中断）:
  1. `micros()` 时间门控: 距上次中断不足 1000μs 的重复触发被忽略
  2. `digitalRead()` 二次确认: ISR 内再读一次引脚电平，必须为 LOW 才计数
- **计数范围**: `uint32_t`（0~4,294,967,295），ESP32 上自然对齐原子读写
- **阈值机制**: 计数 ≥ 阈值时 `isThresholdReached()` 返回 true，标记保持直到 `resetCount()` 清零
- **AO 函数桩**: `readAO()` 返回 0，不操作硬件；`begin()` 中仅声明 INPUT 模式
- **依赖**: 仅 `Arduino.h`（digitalRead / pinMode / attachInterrupt），无外部库
- **中断安全**: ISR 内不使用 Serial/ Wire/ delay，仅操作成员变量
