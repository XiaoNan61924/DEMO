/**
 * @file    oled.h
 * @brief   单 OLED 显示屏控制封装 - ESP32-S3 UNO (WROOM-1-N16R8)
 *
 * @details 每个 Oled 实例独立控制一块 I2C SSD1306 128×64 OLED 屏。
 *          基于 Arduino Wire 库（硬件 I2C），内嵌 8×16 ASCII 字库。
 *          所有绘制写入帧缓冲，display() 刷新到屏幕。
 *
 *          ── 硬件规格 ─────────────────────────────────────
 *            控制器:  SSD1306
 *            分辨率:  128×64 像素
 *            接口:    I2C（4 针: VCC/GND/SCL/SDA）
 *            地址:    0x3C（7 位，Arduino Wire 标准）
 *            帧缓冲:  1024 字节
 *            字体:    8×16 ASCII（95 字符，1520 字节）
 *
 *          ── 接线方式 ─────────────────────────────────────
 *          VCC → 3.3V      GND → GND
 *          SCL → GPIO1     SDA → GPIO7
 *
 *          ── 基本用法 ─────────────────────────────────────
 *          @code
 *          #include "oled.h"
 *
 *          Oled oled(7, 1);            // SDA=GPIO7, SCL=GPIO1
 *
 *          void setup() {
 *              oled.begin();           // 初始化硬件
 *              oled.clear();           // 清空帧缓冲
 *              oled.showString(1, 1, "Hello");  // 第1行
 *              oled.display();         // 刷新到屏幕
 *          }
 *          void loop() { }
 *          @endcode
 */

#ifndef __OLED_H
#define __OLED_H

#include <Arduino.h>

class Oled {
public:
    /* ================================================================
     * 硬件常量
     * ================================================================ */

    static const uint8_t WIDTH  = 128;   ///< 屏幕宽度（像素）
    static const uint8_t HEIGHT = 64;    ///< 屏幕高度（像素）
    static const uint8_t LINES  = 4;     ///< 文本行数（8×16 字体下为 4 行）
    static const uint8_t COLS   = 16;    ///< 文本列数（8×16 字体下为 16 列）

    /* ================================================================
     * 构造与初始化
     * ================================================================ */

    /**
     * @brief  构造 Oled 实例（保存 I2C 引脚与地址，不操作硬件）
     *
     * @param  sda  I2C SDA 数据引脚号（如 GPIO7）
     * @param  scl  I2C SCL 时钟引脚号（如 GPIO1）
     * @param  addr I2C 从机地址（7 位），默认 0x3C
     *              - 0x3C: 模块 SA0 接 GND（最常见）
     *              - 0x3D: 模块 SA0 接 VCC
     *              Arduino Wire 库使用 7 位地址（不含 R/W 位），
     *              与 STM32 参考代码中的 8 位地址 0x78 换算:
     *              0x78 >> 1 = 0x3C
     *
     * @note   构造函数仅保存配置，不操作硬件。
     *          硬件初始化需在 setup() 中调用 begin()。
     *          同一 I2C 总线可挂载多个不同地址的 OLED 设备。
     */
    Oled(uint8_t sda, uint8_t scl, uint8_t addr = 0x3C);

    /**
     * @brief  初始化硬件: Wire.begin() → SSD1306 初始化 → 清屏并刷新
     *
     * @details 内部执行步骤:
     *          1. Wire.begin(sda, scl) — 启动 I2C 总线（400kHz）
     *          2. 发送 SSD1306 初始化命令序列（对比度/扫描方向/充电泵等）
     *          3. 清空帧缓冲
     *          4. 刷新到屏幕（全屏灭）
     *
     * @note   **必须且仅需调用一次**，通常在 setup() 中调用。
     *         调用后帧缓冲和屏幕均为全灭状态。
     */
    void begin();

    /* ================================================================
     * 显示控制
     * ================================================================ */

    /**
     * @brief  清空帧缓冲（全部写入 0x00）
     *
     * @note   仅清空内存中的帧缓冲，屏幕不变。
     *          需调用 display() 后屏幕才更新为全灭。
     *
     * @see    display()
     */
    void clear();

    /**
     * @brief  将帧缓冲内容刷新到 SSD1306 屏幕
     *
     * @details 通过 I2C 将 1024 字节帧缓冲逐字节写入 SSD1306 GRAM。
     *          采用页寻址模式，每字节一个独立 I2C 事务。
     *          写入模式参照 STM32 参考代码的 OLED_Clear 函数，
     *          确保 I2C 通信可靠、无缓冲溢出。
     *
     * @note   绘制操作（showString / drawPixel 等）仅修改帧缓冲，
     *         必须调用 display() 才能让修改在屏幕上可见。
     *         全屏刷新约需 1024 次 I2C 事务（~200ms @ 400kHz）。
     *
     * @see    clear()
     */
    void display();

    /**
     * @brief  设置屏幕反色显示
     *
     * @param  inv true=白底黑字（反色）, false=黑底白字（正常）
     *
     * @note   硬件功能，调用后立即可见，无需 display()。
     *         反色不改变帧缓冲内容，仅改变显示方式。
     */
    void invert(bool inv);

    /* ================================================================
     * 文本显示 — 行列坐标（1-based）
     *
     *   坐标系:
     *     line: 1~4  （从上到下 4 行，每行 16 像素高）
     *     col:  1~16 （从左到右 16 列，每列 8 像素宽）
     *     字体: 8×16 像素 ASCII
     *
     *   超出坐标范围的字符会被忽略（不显示，不越界）。
     *   所有文本函数写入帧缓冲，需 display() 后可见。
     * ================================================================ */

    /**
     * @brief  显示一个 ASCII 字符（8×16 像素）
     *
     * @param  line 行号 1~4
     * @param  col  列号 1~16
     * @param  c    ASCII 可打印字符（0x20~0x7E）
     *              超出范围的字符替换为空格
     */
    void showChar(uint8_t line, uint8_t col, char c);

    /**
     * @brief  显示字符串
     *
     * @param  line 起始行号 1~4
     * @param  col  起始列号 1~16
     * @param  s    C 字符串（以 '\0' 结尾）
     *
     * @note   超出第 16 列的字符会被自动截断（不换行）。
     *         仅支持 ASCII 字符，中文等多字节字符会乱码。
     */
    void showString(uint8_t line, uint8_t col, const char* s);

    /**
     * @brief  显示无符号整数（十进制）
     *
     * @param  line   行号 1~4
     * @param  col    起始列号 1~16
     * @param  num    要显示的数字 0~4294967295
     * @param  length  显示位数 1~10
     *                 不足时前面补空格，超长时高位截断
     *
     * @note   例如: showNum(1, 1, 42, 4) → "  42"
     */
    void showNum(uint8_t line, uint8_t col, uint32_t num, uint8_t length);

    /**
     * @brief  显示有符号整数（十进制，带 +/- 号）
     *
     * @param  line   行号 1~4
     * @param  col    起始列号 1~16
     * @param  num    有符号数 -2147483648~2147483647
     * @param  length  显示位数（含符号位）1~10
     *
     * @note   例如: showSignedNum(1, 1, -5, 3) → " -5"
     *          正数前显示 '+' 号
     */
    void showSignedNum(uint8_t line, uint8_t col, int32_t num, uint8_t length);

    /**
     * @brief  显示十六进制数（大写 A~F）
     *
     * @param  line   行号 1~4
     * @param  col    起始列号 1~16
     * @param  num    要显示的数 0~0xFFFFFFFF
     * @param  length  显示位数 1~8（每位 = 4 bit）
     *
     * @note   例如: showHexNum(1, 1, 0xFF, 4) → "00FF"
     */
    void showHexNum(uint8_t line, uint8_t col, uint32_t num, uint8_t length);

    /**
     * @brief  显示二进制数
     *
     * @param  line   行号 1~4
     * @param  col    起始列号 1~16
     * @param  num    要显示的数 0~0xFFFF
     * @param  length  显示位数 1~16（每位 = 1 bit）
     *
     * @note   例如: showBinNum(1, 1, 5, 8) → "00000101"
     */
    void showBinNum(uint8_t line, uint8_t col, uint32_t num, uint8_t length);

    /**
     * @brief  显示浮点数（含四舍五入）
     *
     * @param  line     行号 1~4
     * @param  col      起始列号 1~16
     * @param  num      要显示的浮点数
     * @param  intLen   整数部分显示位数 1~8
     * @param  fracLen  小数部分显示位数 0~6
     *
     * @note   例如: showFloat(1, 1, 3.14159, 1, 2) → "3.14"
     *          总列数 = intLen + 1(小数点) + fracLen，需 ≤ 16
     */
    void showFloat(uint8_t line, uint8_t col, float num, uint8_t intLen, uint8_t fracLen);

    /* ================================================================
     * 图形绘制 — 像素坐标（0-based）
     *
     *   坐标系:
     *     x: 0~127（左→右）
     *     y: 0~63 （上→下）
     *     超出边界的坐标被忽略，不会崩溃。
     *
     *   与文本坐标换算:
     *     文本行 line → y = (line-1) × 16
     *     文本列 col  → x = (col-1)  × 8
     * ================================================================ */

    /**
     * @brief  绘制单个像素点
     *
     * @param  x     X 坐标 0~127
     * @param  y     Y 坐标 0~63
     * @param  color true=点亮（白）, false=熄灭（黑），默认点亮
     *
     * @note   写入帧缓冲，需 display() 后可见。
     */
    void drawPixel(uint8_t x, uint8_t y, bool color = true);

    /**
     * @brief  绘制直线（Bresenham 算法，整数运算）
     *
     * @param  x0 起点 X 坐标 0~127
     * @param  y0 起点 Y 坐标 0~63
     * @param  x1 终点 X 坐标 0~127
     * @param  y1 终点 Y 坐标 0~63
     *
     * @note   纯整数运算，无浮点开销。
     *         写入帧缓冲，需 display() 后可见。
     */
    void drawLine(uint8_t x0, uint8_t y0, uint8_t x1, uint8_t y1);

private:
    /* ================================================================
     * 实例成员
     * ================================================================ */

    uint8_t _sda;               ///< I2C SDA 引脚号（构造时指定，不可变）
    uint8_t _scl;               ///< I2C SCL 引脚号（构造时指定，不可变）
    uint8_t _addr;              ///< I2C 从机地址（7 位，默认 0x3C）

    /**
     * @brief  帧缓冲 1024 字节（128 × 64 / 8）
     *
     *         布局: 8 页 (page 0~7)，每页 128 字节。
     *         byte[page * 128 + col] = 该列 8 个垂直像素的亮灭。
     *         bit 0 = 该页顶部像素, bit 7 = 该页底部像素。
     */
    uint8_t _buffer[1024];

    /* ================================================================
     * 私有方法
     * ================================================================ */

    /**
     * @brief  I2C 写入一条 SSD1306 命令字节
     *
     * @param  cmd 命令字节（参见 SSD1306 数据手册）
     *
     * @note   I2C 格式: [控制字节 0x00][命令字节]
     *         0x00 表示后续是命令（Co=0, D/C#=0）。
     *         参照 STM32 参考代码 OLED_WriteCommand。
     */
    void _writeCmd(uint8_t cmd);

    /**
     * @brief  发送 SSD1306 初始化命令序列
     *
     * @details 包含: 时钟分频、多路复用比、显示偏移、扫描方向、
     *          COM 引脚配置、对比度、预充电周期、VCOMH、
     *          充电泵使能、正常/反色、开启显示。
     *          所有参数使用芯片推荐值。
     */
    void _initSSD1306();

    /**
     * @brief  整数幂运算 base^exp，用于数字转 ASCII 字符
     * @return base 的 exp 次方
     */
    static uint32_t _pow(uint32_t base, uint32_t exp);
};

#endif /* __OLED_H */
