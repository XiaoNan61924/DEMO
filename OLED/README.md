# OLED 显示模块 - ESP32-S3-UNO

## 型号
WROOM-1-N16R8

## 文件结构

```
OLED
├── data
├── include             # .h 文件
│   └── oled.h          # OLED 控制类声明
├── lib
├── src                 # .cpp 文件
│   ├── OLED
│   │   └── oled.cpp    # OLED 控制类实现（Wire I2C + SSD1306）
│   └── main.cpp        # 演示程序
├── platformio.ini
└── README.md           # GPIO 口接线说明 / 文件结构说明
```

## GPIO 口接线说明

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
> 构造时传入 `Oled oled(1, 7, 0x3D);` 即可。

## 使用方式

### 1. 复制文件

```
你的项目/
├── include/
│   └── oled.h          ← 复制此文件
├── src/
│   ├── OLED/
│   │   └── oled.cpp    ← 复制此文件
│   └── main.cpp
└── platformio.ini
```

### 2. 基本用法

```cpp
#include "oled.h"

Oled oled(1, 7);   // SDA=GPIO1, SCL=GPIO7

void setup() {
    oled.begin();
    oled.clear();
    oled.showString(1, 1, "XiaoNan");
    oled.showString(2, 1, "FSY");
    oled.display();
}

void loop() { }
```

### 3. 显示数字

```cpp
oled.showNum(3, 1, 12345, 5);             // "12345"
oled.showSignedNum(3, 1, -42, 3);         // " -42"
oled.showHexNum(3, 1, 0xABCD, 4);         // "ABCD"
oled.showBinNum(4, 1, 0b1010, 8);         // "00001010"
oled.showFloat(4, 1, 3.14, 1, 2);        // "3.14"
```

### 4. 图形绘制

```cpp
oled.drawPixel(64, 32, true);
oled.drawLine(0, 0, 127, 63);
oled.display();
```

## API 参考

### 构造与初始化

| 函数 | 说明 |
|------|------|
| `Oled(sda, scl, addr=0x3C)` | 构造：指定 SDA/SCL 引脚和 7 位 I2C 地址 |
| `begin()` | 初始化 Wire I2C + SSD1306 寄存器 + 清屏 |

### 显示控制

| 函数 | 说明 |
|------|------|
| `clear()` | 清空帧缓冲 |
| `display()` | 帧缓冲刷新到屏幕 |
| `invert(bool)` | 反色显示（立即可见） |

### 文本显示（1-based 行列, 8×16 字体）

| 函数 | 说明 |
|------|------|
| `showChar(line, col, c)` | 显示一个 ASCII 字符 |
| `showString(line, col, s)` | 显示字符串 |
| `showNum(line, col, n, len)` | 无符号整数 |
| `showSignedNum(line, col, n, len)` | 有符号整数 |
| `showHexNum(line, col, n, len)` | 十六进制数 |
| `showBinNum(line, col, n, len)` | 二进制数 |
| `showFloat(line, col, f, iLen, fLen)` | 浮点数 |

### 图形绘制（0-based 像素坐标）

| 函数 | 说明 |
|------|------|
| `drawPixel(x, y, color)` | 绘制单个像素 |
| `drawLine(x0, y0, x1, y1)` | Bresenham 直线 |

### 常量

| 常量 | 数值 | 说明 |
|------|------|------|
| `WIDTH` | 128 | 屏幕宽度（像素） |
| `HEIGHT` | 64 | 屏幕高度（像素） |
| `LINES` | 4 | 文本行数 |
| `COLS` | 16 | 文本列数 |

## 设计说明

- **帧缓冲**: 1024 字节（128×64/8），绘制 → display() 生效
- **字体**: 内嵌 8×16 ASCII 字库（95 字符, 1520 字节）
- **依赖**: 仅 `Wire.h`（Arduino 标准库）
