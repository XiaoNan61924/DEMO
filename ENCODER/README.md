# Encoder 旋转编码器模块 - ESP32-S3-UNO

## 型号
WROOM-1-N16R8

## 文件结构

```
ENCODER
├── data
├── include             # .h 文件
│   ├── encoder.h       # 增量式旋转编码器类声明
│   └── oled.h          # OLED 控制类声明（SSD1306 I2C, 128×64）
├── lib
├── src                 # .cpp 文件
│   ├── ENCODER
│   │   └── encoder.cpp # 编码器类实现（4态正交解码 + 中断/轮询双模式）
│   ├── OLED
│   │   └── oled.cpp    # OLED 控制类实现（Wire I2C + SSD1306）
│   └── main.cpp        # 演示程序：编码器计数 + OLED 显示
├── platformio.ini
└── README.md           # GPIO 口接线说明 / 文件结构说明
```

## GPIO 口接线说明

### 增量式旋转编码器

```
编码器
VCC -> 3.3V
GND -> GND
CLK (A 相) -> GPIO4
DT  (B 相) -> GPIO20
SW  (按键) -> 不使用
```

> **旋转编码器原理:**
> - CLK (A 相) 和 DT (B 相) 输出方波，相位差 90°
> - 顺时针 (CW): A 超前 B 90° → 计数增加
> - 逆时针 (CCW): B 超前 A 90° → 计数减少
> - 内置 INPUT_PULLUP 上拉，编码器公共端接 GND 即可
> - 支持中断（默认，4 倍频）和轮询两种模式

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
│   ├── encoder.h       ← 复制此文件
│   └── oled.h          ← 复制此文件（如需 OLED 显示）
├── src/
│   ├── ENCODER/
│   │   └── encoder.cpp ← 复制此文件
│   ├── OLED/
│   │   └── oled.cpp    ← 复制此文件（如需 OLED 显示）
│   └── main.cpp
└── platformio.ini
```

### 2. 基本用法（纯编码器，无 OLED）

```cpp
#include "encoder.h"

Encoder enc(4, 20);    // CLK=GPIO4, DT=GPIO20

void setup() {
    Serial.begin(115200);
    enc.begin();         // 默认中断模式，ISR 自动计数
}

void loop() {
    Serial.print("Count: ");
    Serial.print(enc.getCount());
    Serial.print("  Dir: ");
    Serial.println(enc.getDirection());
    delay(100);
}
```

### 3. 轮询模式（非中断）

```cpp
#include "encoder.h"

Encoder enc(4, 20);

void setup() {
    Serial.begin(115200);
    enc.begin();
    enc.useInterrupt(false);  // 切换到轮询模式
}

void loop() {
    enc.update();             // 必须循环调用，驱动轮询状态机

    if (enc.isRotating()) {
        Serial.print("Count: ");
        Serial.println(enc.getCount());
    }
}
```

### 4. 配合 OLED 显示（推荐，完整演示）

```cpp
#include "encoder.h"
#include "oled.h"

Encoder enc(4, 20);
Oled oled(7, 1);

void setup() {
    Serial.begin(115200);
    enc.begin();
    oled.begin();
}

void loop() {
    enc.update();                             // 中断模式下直接return，零开销

    // 200ms 刷新一次 OLED
    static unsigned long last = 0;
    if (millis() - last >= 200) {
        last = millis();

        oled.clear();
        oled.showString(1, 1, "Encoder Count:");
        oled.showSignedNum(2, 1, enc.getCount(), 10);

        if (enc.isRotating()) {
            oled.showString(3, 1, enc.getDirection() > 0
                ? "Dir: CW >>>>" : "Dir: CCW <<<<");
        } else {
            oled.showString(3, 1, "Dir: STOP     ");
        }

        oled.showString(4, 1, "Spd:");
        oled.showFloat(4, 5, enc.getSpeed(), 3, 1);
        oled.showString(4, 12, "Hz");
        oled.display();
    }
}
```

### 5. 速度测量

```cpp
// 获取旋转速度（脉冲/秒）
float hz = enc.getSpeed();

// 转换为 RPM（以 20 PPR 编码器为例）:
// RPM = 脉冲频率 × 60 / (PPR × 4倍频)
float rpm = hz * 60.0f / 80.0f;    // 20 PPR × 4 倍频 = 80

// 判断是否在旋转
if (enc.isRotating()) {
    Serial.print("Speed: ");
    Serial.print(hz);
    Serial.println(" Hz");
}
```

### 6. 多编码器并行

```cpp
Encoder enc1(4, 20);     // 编码器 1: CLK=GPIO4, DT=GPIO20
Encoder enc2(5, 21);     // 编码器 2: CLK=GPIO5, DT=GPIO21

void setup() {
    enc1.begin();
    enc2.begin();
}

void loop() {
    // 中断模式下 ISR 自动更新，无需任何操作即可读取
    Serial.print("Enc1="); Serial.print(enc1.getCount());
    Serial.print("  Enc2="); Serial.println(enc2.getCount());
    delay(200);
}
```

## 编码器时序

```
4 态正交解码（查表法）:

        CW (A 超前 B)                CCW (B 超前 A)
    A B  state                    A B  state
    1 1   3    ← detent          1 1   3    ← detent
    0 1   1    ← A↓ first        1 0   2    ← B↓ first
    0 0   0                      0 0   0
    1 0   2                      0 1   1
    1 1   3    ← next detent     1 1   3    ← next detent

4 倍频: 双引脚 CHANGE 中断 → 每个完整 AB 周期 4 次计数
2 倍频: 仅 CLK 引脚中断 → 每个周期 2 次计数（修改 begin() 即可）

20 PPR 编码器 × 4 倍频 = 80 计数/圈，角度分辨率 4.5°
```

## API 参考

### 构造与初始化

| 函数 | 说明 |
|------|------|
| `Encoder(clkPin, dtPin)` | 构造：指定 CLK (A相) 和 DT (B相) GPIO 引脚 |
| `begin()` | 初始化 GPIO（INPUT_PULLUP）+ 绑定双引脚 CHANGE 中断（4倍频） |
| `~Encoder()` | 析构：解除中断绑定 |

### 计数操作

| 函数 | 说明 |
|------|------|
| `getCount()` | 获取累计计数值（int32_t），正=CW方向累加，负=CCW方向累加 |
| `resetCount()` | 重置计数值为 0，同时清除方向和速度 |
| `setCount(n)` | 手动设置计数值（如从 EEPROM 恢复位置） |

### 方向与状态

| 函数 | 说明 |
|------|------|
| `getDirection()` | 获取最近一次旋转方向：+1=CW, -1=CCW, 0=停止 |
| `isRotating()` | 判断编码器是否正在旋转（ROTATION_TIMEOUT_MS=200ms） |

### 速度检测

| 函数 | 说明 |
|------|------|
| `getSpeed()` | 获取旋转速度（脉冲/秒），EMA平滑（系数0.3），静止返回0 |

### 模式切换

| 函数 | 说明 |
|------|------|
| `useInterrupt(enable)` | 启用/禁用中断模式（可热切换）。true=中断, false=轮询 |
| `update()` | 轮询模式状态机驱动（中断模式下直接return零开销） |

### 加速度（预留）

| 函数 | 说明 |
|------|------|
| `getAcceleration()` | 函数桩，待实现 |

### 常量

| 常量 | 数值 | 说明 |
|------|------|------|
| `ROTATION_TIMEOUT_MS` | 200 | 旋转超时判定（ms），超时后 isRotating() 返回 false |

## 设计说明

- **4 态正交解码器（查表法）**: 将 A/B 两相编码为 2 位状态，通过 16 项查找表判定方向。无效跳变（跨状态、抖动）自动过滤，提供硬件级消抖
- **4 倍频**: 双引脚 CHANGE 中断，每个完整 AB 方波周期产生 4 次计数，提供最高角度分辨率
- **中断 + 轮询双模式**: 默认中断模式（ISR 实时驱动），可通过 `useInterrupt(false)` 切换到轮询模式，两种模式共享同一查表逻辑和计数值
- **EMA 速度平滑**: 指数移动平均（系数 0.3）平滑瞬时速度，减少显示抖动
- **非阻塞**: 中断模式下计数在 ISR 中自动更新，无需 loop() 内操作；轮询模式下基于状态变化（非时间采样），不阻塞主循环
- **纯独立封装**: Encoder 类仅依赖 `Arduino.h`（digitalRead / pinMode / attachInterrupt），无需外部库
- **命名规则**: 私有成员前缀 `_`（`_count`, `_dir`, `_lastAB`），常量 `UPPER_SNAKE`，参照 LED/BUTTON/COUNTSENSOR 模块规范
- **Doxygen 文档**: 所有公开 API 均有详细的 `@brief` / `@param` / `@return` / `@note` 注释

## 技术参数

| 参数 | 数值 |
|------|------|
| 解码方式 | 4 态正交解码器（查表法，16 项） |
| 触发模式 | CHANGE（上升沿 + 下降沿），4 倍频 |
| 输入模式 | INPUT_PULLUP（内部上拉 3.3V） |
| 计数范围 | int32_t（-2,147,483,648 ~ 2,147,483,647） |
| 速度平滑 | EMA（指数移动平均），系数 0.3 |
| 旋转超时 | 200ms（可修改 ROTATION_TIMEOUT_MS） |
| ISR 执行时间 | ~1.5μs @ 240MHz |
| 依赖 | Arduino.h（无外部库） |
