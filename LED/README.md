# LED 控制模块 - ESP32-S3-UNO

## 型号
WROOM-1-N16R8

## 文件结构

```
LED
├── data
├── include             # .h 文件
│   └── led.h           # 单 LED 控制类声明
├── lib
├── src                 # .cpp 文件
│   ├── LED
│   │   └── led.cpp     # 单 LED 控制类实现（LEDC PWM + 呼吸灯）
│   └── main.cpp        # 呼吸灯演示程序
├── platformio.ini
└── README.md           # GPIO 口接线说明 / 文件结构说明
```

## GPIO 口接线说明

### LED（5 路，低电平有效）

```
LED1
VCC -> 3.3V
GND -> GPIO1

LED2
VCC -> 3.3V
GND -> GPIO7

LED3
VCC -> 3.3V
GND -> GPIO6

LED4
VCC -> 3.3V
GND -> GPIO5

LED5
VCC -> 3.3V
GND -> GPIO4
```

> 若某路 LED 为高电平有效（VCC→GPIO, GND→GND），
> 构造时传入 `false`：`Led led(2, false);`

## 使用方式

### 1. 复制文件

```
你的项目/
├── include/
│   └── led.h          ← 复制此文件
├── src/
│   ├── LED/
│   │   └── led.cpp    ← 复制此文件
│   └── main.cpp
└── platformio.ini
```

### 2. 基础开关

```cpp
#include "led.h"

Led led(1);

void setup() { led.begin(); }

void loop() {
    led.on();                     // 点亮
    delay(1000);
    led.off();                    // 熄灭
    delay(1000);
}
```

### 3. PWM 调光

```cpp
led.setBrightness(128);           // 半亮
led.setBrightness(64);            // 1/4 亮
led.setBrightness(0);             // 灭
```

### 4. 呼吸灯 — 单灯

```cpp
Led led(1);

void setup() {
    led.begin();
    led.breath(5000, 5000);       // 5s 渐变 + 5s 等待
}

void loop() {
    led.update();                 // 必须循环调用，驱动呼吸状态机
}
```

### 5. 呼吸灯 — 5 灯依次波浪

```cpp
Led led1(1), led2(7), led3(6), led4(5), led5(4);

void setup() {
    led1.begin(); led2.begin(); led3.begin(); led4.begin(); led5.begin();

    // 依次启动，每个间隔 2s
    led1.breath(5000, 5000); delay(2000);
    led2.breath(5000, 5000); delay(2000);
    led3.breath(5000, 5000); delay(2000);
    led4.breath(5000, 5000); delay(2000);
    led5.breath(5000, 5000);
}

void loop() {
    led1.update(); led2.update(); led3.update(); led4.update(); led5.update();
}
```

## 呼吸灯时序

```
breath(cycleTime, waitTime):

LED 亮度
255 ┤      ╱‾‾╲
    ┤     ╱    ╲         ╱‾‾╲
    ┤    ╱      ╲       ╱    ╲
  0 ┤───╱        ╲─────╱      ╲───
    ├─ cycleTime ─┼─ waitTime ─┤  循环...
    │  灭→亮→灭    │  LED 灭    │
```

## API 参考

### 构造与初始化

| 函数 | 说明 |
|------|------|
| `Led(pin, activeLow=true)` | 构造：指定 GPIO 和有效电平 |
| `begin()` | 初始化 LEDC PWM 通道并绑定 GPIO |

### 基础功能（已实现）

| 函数 | 说明 |
|------|------|
| `on()` | 点亮（最大亮度），退出自动模式 |
| `off()` | 熄灭，退出自动模式 |
| `toggle()` | 翻转亮灭状态，退出自动模式 |
| `write(state)` | 设置状态，退出自动模式 |
| `read()` | 查询状态（bool） |

### PWM 调光（已实现）

| 函数 | 说明 |
|------|------|
| `setBrightness(0~255)` | 设置亮度，0=灭, 255=最亮，退出自动模式 |
| `getBrightness()` | 查询当前亮度值 |

### 呼吸灯（已实现，非阻塞）

| 函数 | 说明 |
|------|------|
| `breath(cycle, wait=0)` | 启动呼吸灯。cycle=渐变周期ms, wait=等待ms。breath(0,0) 停止 |
| `update()` | 状态机循环，放 loop() 中调用，驱动呼吸/闪烁 |

### 非阻塞闪烁（预留）

| 函数 | 说明 |
|------|------|
| `blink(interval)` | 函数桩，待实现 |

## 设计原则

- **单 LED 封装**：每个 `Led` 实例独立控制一个物理 LED，互不影响
- **不含传感器**：按钮、光敏等传感器逻辑在 main.cpp 中实现
- **LEDC 自动分配**：通道 0~7 自动递增分配，最多 8 个实例
- **自动模式打断**：呼吸期间调用 `on()`/`off()`/`setBrightness()` 立即切回手动控制
- **非阻塞**：呼吸灯基于 `millis()`，不阻塞主循环

## 技术参数

| 参数 | 数值 |
|------|------|
| PWM 驱动 | ESP32-S3 LEDC 硬件 |
| PWM 频率 | 5000 Hz |
| PWM 分辨率 | 8 bit (0~255) |
| 最大实例数 | 8 个（对应 8 路 LEDC 高速通道） |
| 呼吸曲线 | sin(phase×2π - π/2) 映射 |
