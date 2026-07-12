# Buzzer 蜂鸣器模块 - ESP32-S3-UNO

## 型号
WROOM-1-N16R8

## 文件结构

```
BUZZER
├── data
├── include             # .h 文件
│   ├── buzzer.h        # 有源蜂鸣器控制类声明
│   ├── button.h        # 单按键控制类声明
│   └── oled.h          # OLED 控制类声明（SSD1306 I2C）
├── lib
├── src                 # .cpp 文件
│   ├── BUZZER
│   │   └── buzzer.cpp  # 有源蜂鸣器控制类实现
│   ├── BUTTON
│   │   └── button.cpp  # 单按键控制类实现
│   ├── OLED
│   │   └── oled.cpp    # OLED 控制类实现
│   └── main.cpp        # 蜂鸣器 + 按键 + OLED 音量控制演示
├── platformio.ini
└── README.md           # GPIO 口接线说明 / 文件结构说明
```

## GPIO 口接线说明

### 蜂鸣器（有源蜂鸣器，VCC/GND/I/O 三线制）

```
Buzzer
VCC -> 3.3V
GND -> GND
I/O -> GPIO4
```

> 有源蜂鸣器内部自带振荡电路，只需 GPIO 输出 HIGH/LOW 即可发声。
> 通过 LEDC PWM 占空比调节音量（0%~100%，0%=完全静音）。
> 低电平有效（GPIO=LOW 时蜂鸣器两端有压差，导通发声）。
> 接线方式: VCC→3.3V, GND→GND, I/O→GPIO4。

### 按键+（音量增加）

```
Button+
一端 -> GPIO12
另一端 -> GND
```

> 使用内部上拉 (INPUT_PULLUP):
> - 未按下: digitalRead() = HIGH
> - 按下:   digitalRead() = LOW
> 按下后音量 +1%（上限 100%）。

### 按键-（音量减少）

```
Button-
一端 -> GPIO9
另一端 -> GND
```

> 使用内部上拉 (INPUT_PULLUP):
> - 未按下: digitalRead() = HIGH
> - 按下:   digitalRead() = LOW
> 按下后音量 -1%（下限 0%，0%=完全静音）。

### OLED（4 针脚 I2C，SSD1306，128×64，0.96 寸）

```
OLED
VCC -> 3.3V
GND -> GND
SCL -> GPIO1
SDA -> GPIO7
```

> I2C 地址默认为 0x3C（Arduino Wire 7 位地址）。

### 多蜂鸣器使用

```cpp
Buzzer buzzer1(4);      // I/O→GPIO4, VCC→3.3V, GND→GND（低有效，默认）
Buzzer buzzer2(5);      // I/O→GPIO5
Buzzer buzzer3(6, true);// I/O→GPIO6（高有效: VCC→GPIO, GND→GND）
```

> ESP32-S3 共有 8 个 LEDC 高速通道，最多支持 8 个蜂鸣器实例。

## 使用方式

### 1. 复制文件

```
你的项目/
├── include/
│   ├── buzzer.h       ← 复制此文件
│   ├── button.h       ← 复制此文件（如需要按键调音量）
│   └── oled.h         ← 复制此文件（如需要 OLED 显示）
├── src/
│   ├── BUZZER/
│   │   └── buzzer.cpp ← 复制此文件
│   ├── BUTTON/
│   │   └── button.cpp ← 复制此文件（如需要按键调音量）
│   ├── OLED/
│   │   └── oled.cpp   ← 复制此文件（如需要 OLED 显示）
│   └── main.cpp
└── platformio.ini
```

### 2. 最简用法（仅蜂鸣器）

```cpp
#include "buzzer.h"

Buzzer buzzer(4);

void setup() {
    buzzer.begin();
    buzzer.setVolume(50);    // 音量 50%
    buzzer.on();             // 鸣叫
    delay(1000);
    buzzer.off();            // 停止
}
void loop() { }
```

### 3. 非阻塞间歇蜂鸣（报警声）

```cpp
#include "buzzer.h"

Buzzer buzzer(4);

void setup() {
    buzzer.begin();
    buzzer.setVolume(80);          // 音量 80%
    buzzer.beep(200, 800);         // 200ms 响 + 800ms 停（"滴—滴—滴"）
}

void loop() {
    buzzer.update();               // 必须循环调用驱动蜂鸣状态机
}
```

### 4. 按键调节音量 + OLED 显示（演示程序）

```cpp
#include "buzzer.h"
#include "button.h"
#include "oled.h"

Buzzer buzzer(4);
Button btnUp(12);           // 音量 +
Button btnDown(9);          // 音量 -
Oled   oled(7, 1);          // SDA=GPIO7, SCL=GPIO1

void setup() {
    buzzer.begin();
    buzzer.setVolume(50);
    buzzer.on();
    btnUp.begin();
    btnDown.begin();
    oled.begin();
}

void loop() {
    buzzer.update();

    if (btnUp.isPressed()) {
        buzzer.volumeUp();
    }
    if (btnDown.isPressed()) {
        buzzer.volumeDown();
    }

    // 每 200ms 刷新 OLED
    static unsigned long last = 0;
    if (millis() - last >= 200) {
        last = millis();
        oled.clear();
        oled.showString(1, 1, "Buzzer Control");
        oled.showString(2, 1, "Volume:");
        oled.showNum(2, 9, buzzer.getVolume(), 3);
        oled.showChar(2, 12, '%');
        oled.showString(3, 1, buzzer.read() ? "State: ON " : "State: OFF");
        oled.showString(4, 1, "+/- adjust vol");
        oled.display();
    }
}
```

## API 参考

### 构造与初始化

| 函数 | 说明 |
|------|------|
| `Buzzer(pin, activeHigh=false)` | 构造：指定 GPIO 和有效电平极性（默认低有效） |
| `begin()` | 初始化 LEDC PWM 通道 + GPIO 绑定 |

### 基础功能

| 函数 | 说明 |
|------|------|
| `on()` | 开始鸣叫（以当前音量） |
| `off()` | 停止鸣叫 |
| `toggle()` | 翻转鸣叫状态 |
| `write(state)` | 直接设置鸣叫状态（true=响, false=静） |
| `read()` | 查询当前鸣叫状态 |

### 音量控制（0%~100%）

| 函数 | 说明 |
|------|------|
| `setVolume(percent)` | 设置音量百分比 0~100（自动钳位，0=完全静音） |
| `getVolume()` | 查询当前音量百分比 |
| `volumeUp()` | 音量 +1%（上限 100%） |
| `volumeDown()` | 音量 -1%（下限 0%，0%=静音） |

### 非阻塞蜂鸣

| 函数 | 说明 |
|------|------|
| `beep(onTime, offTime)` | 启动间歇蜂鸣：onTime ms 响 + offTime ms 停 |
| `update()` | 状态机更新（必须在 loop() 中循环调用） |

### 预留接口（函数桩）

| 函数 | 说明 |
|------|------|
| `playMelody(notes, length)` | 旋律播放（待实现） |

### 常量

| 常量 | 数值 | 说明 |
|------|------|------|
| `VOLUME_MIN` | 0 | 最小音量（%，0=静音） |
| `VOLUME_MAX` | 100 | 最大音量（%） |
| `VOLUME_DEFAULT` | 50 | 默认音量（%） |

## 设计说明

- **全 PWM 驱动**: 所有控制通过 LEDC PWM 实现，音量 ≈ 占空比
- **LEDC 通道自动分配**: 从 CH0 开始递增，ESP32-S3 最多支持 8 个实例
- **非阻塞蜂鸣**: 基于 millis() 状态机，不阻塞按键/OLED
- **有效电平抽象**: `_activeHigh` 标志统一处理极性反转，默认低有效
- **模式自动退出**: 手动操作自动退出 BEEP/MELODY 模式
- **模式自动退出**: 手动操作自动退出 BEEP/MELODY 模式
- **依赖**: 仅 `Arduino.h`（无额外库依赖）

### 音量 = PWM 占空比原理

有源蜂鸣器内部自带振荡电路（通常 2~4kHz）。
I/O→GPIO, VCC→3.3V, GND→GND 的接线方式下：
GPIO=LOW 时蜂鸣器两端有压差，导通发声（低有效）。
PWM 信号中 LOW 的占比决定音量：
LOW 占比越大 → 线圈平均电流越大 → 振膜振幅越大 → 音量越大。

```
GPIO状态:      HH___HHH___  (H=HIGH, _=LOW)
占空比:        33% LOW = 音量 33%

音量 0%   → duty=255 (全HIGH, 蜂鸣器两端无压差, 完全静音)
音量 1%   → duty≈253 (约1%时间LOW → 极小音量)
音量 50%  → duty=127 (约50%时间LOW → 中等音量)
音量 100% → duty=0   (全LOW, 持续导通 → 最大音量)
```

> 蜂鸣器的音量-占空比并非精确线性关系，以上为近似值。
> 实际听感受蜂鸣器型号、谐振频率、供电电压等因素影响。
