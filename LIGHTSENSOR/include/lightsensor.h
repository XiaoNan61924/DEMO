/**
 * @file    lightsensor.h
 * @brief   光敏电阻传感器控制封装 - ESP32-S3 UNO (WROOM-1-N16R8)
 *
 * @details 每个 LightSensor 实例独立控制一个 4 线制光敏电阻传感器模块。
 *          模块包含两路输出:
 *            - AO (Analog Output):   模拟电压值，光照越强电压越高
 *            - DO (Digital Output):  数字阈值输出，阈值由模块电位器调节
 *
 *          ── 功能总览 ─────────────────────────────────────
 *          【已实现】
 *            - 读取 AO 模拟值      readAO()       → 0~4095 (12bit ADC)
 *            - 读取 DO 数字量      readDO()       → HIGH/LOW
 *            - 亮度百分比换算      getBrightnessPercent()  → 0~100%
 *            - 阈值状态判断        isDark() / isBright()
 *            - 缓存读取            getAO() / getDO() （不触发硬件读取）
 *          【预留接口（函数桩）】
 *            - 非阻塞轮询更新      update() （声明 + 文档，不实现功能）
 *
 *          ── 硬件规格 ─────────────────────────────────────
 *            模块类型:  4 线制光敏电阻传感器
 *            工作电压:  3.3V / 5V
 *            AO 输出:   0~VCC 模拟电压（光照越强 → 电压越高 → ADC 值越大）
 *            DO 输出:   数字开关量
 *                         光线亮 (高于阈值) → DO = LOW
 *                         光线暗 (低于阈值) → DO = HIGH
 *            阈值调节:  模块板载电位器，顺时针 = 灵敏度增加
 *
 *          ── 接线方式 ─────────────────────────────────────
 *          VCC → 3.3V        GND → GND
 *          AO  → GPIO14      DO  → GPIO46
 *
 *          ── 基本用法 ─────────────────────────────────────
 *          @code
 *          #include "lightsensor.h"
 *
 *          LightSensor ls(14, 46);      // AO=GPIO14, DO=GPIO46
 *
 *          void setup() {
 *              Serial.begin(115200);
 *              ls.begin();
 *          }
 *
 *          void loop() {
 *              uint16_t ao = ls.readAO();      // 读取模拟量
 *              uint8_t  pct = ls.getBrightnessPercent();  // 百分比
 *              bool dark = ls.isDark();        // 是否暗
 *
 *              Serial.print("AO="); Serial.print(ao);
 *              Serial.print(" ("); Serial.print(pct);
 *              Serial.print("%) DO=");
 *              Serial.println(dark ? "Dark" : "Bright");
 *
 *              delay(500);
 *          }
 *          @endcode
 *
 *          ── 多传感器示例 ─────────────────────────────────
 *          @code
 *          LightSensor ls1(14, 46);     // 传感器 1: AO=14, DO=46
 *          LightSensor ls2(15, 47);     // 传感器 2: AO=15, DO=47
 *
 *          void setup() {
 *              ls1.begin();  ls2.begin();
 *          }
 *          void loop() {
 *              Serial.print("LS1="); Serial.print(ls1.readAO());
 *              Serial.print(" LS2="); Serial.println(ls2.readAO());
 *              delay(500);
 *          }
 *          @endcode
 */

#ifndef __LIGHTSENSOR_H
#define __LIGHTSENSOR_H

#include <Arduino.h>

class LightSensor {
public:
    /* ================================================================
     * 硬件常量
     * ================================================================ */

    /** ESP32-S3 ADC 最大读数（12 bit），对应输入电压 ≈ 3.3V */
    static const uint16_t ADC_MAX = 4095;

    /* ================================================================
     * 构造与初始化
     * ================================================================ */

    /**
     * @brief  构造 LightSensor 实例（绑定 AO/DO 两个 GPIO 引脚）
     *
     * @param  aoPin  AO 模拟输出引脚号（如 GPIO14）
     *                连接至模块 AO 引脚，通过 analogRead() 读取光照强度。
     *                ESP32-S3 ADC 为 12 bit，返回值范围 0~4095。
     *
     * @param  doPin  DO 数字输出引脚号（如 GPIO46）
     *                连接至模块 DO 引脚，通过 digitalRead() 读取阈值状态。
     *                阈值由模块板载电位器调节。
     *
     * @note   构造函数仅保存配置，不操作硬件。
     *         硬件初始化需在 setup() 中调用 begin()。
     *         同一 GPIO 不应被多个 LightSensor 实例绑定。
     *
     * @note   AO 与 DO 可以分别绑定不同的 GPIO，
     *         也可以只用一个（不需要的引脚传入 255 即可忽略，但 read 操作将不读取硬件）。
     */
    LightSensor(uint8_t aoPin, uint8_t doPin);

    /**
     * @brief  析构函数
     *
     * @note   当前实现不做 GPIO 资源释放。
     *         光敏传感器模块无状态性（无 I2C/SPI 外设绑定），
     *         析构后 GPIO 仍为 INPUT 模式，不影响其他外设。
     */
    ~LightSensor();

    /**
     * @brief  初始化硬件 GPIO 模式
     *
     * @details 内部执行步骤:
     *          1. 若 AO 引脚有效 (_aoPin != 255) → pinMode(_aoPin, INPUT)
     *          2. 若 DO 引脚有效 (_doPin != 255) → pinMode(_doPin, INPUT)
     *
     * @note   **必须且仅需调用一次**，通常在 setup() 中调用。
     *         AO 引脚: ESP32-S3 ADC1 通道，无需额外配置即可使用 analogRead()。
     *         DO 引脚: 普通数字输入，读取模块比较器输出的 HIGH/LOW。
     *
     * @note   AO 引脚仅做 INPUT 声明（不启用内部上下拉），
     *         因为模块 AO 输出为模拟电压，上下拉会干扰 ADC 读数。
     *         DO 引脚同样不做上下拉，模块 DO 输出为推挽数字信号。
     */
    void begin();

    /* ================================================================
     * 数据读取 — 直接硬件读取（已完整实现）
     * ================================================================ */

    /**
     * @brief  读取 AO 模拟值（触发硬件 analogRead）
     *
     * @return uint16_t ADC 原始值，范围 0~4095
     *         -    0: 最暗（AO 电压 ≈ 0V）
     *         - 2048: 中等亮度（AO 电压 ≈ 1.65V）
     *         - 4095: 最亮（AO 电压 ≈ 3.3V）
     *
     * @details 调用 ESP32-S3 的 analogRead() 读取 12 bit ADC 值。
     *          ADC 采样时间默认（~1μs），适用于光敏电阻的慢速变化信号。
     *
     * @note   **每次调用都会触发一次硬件 ADC 转换**。
     *         若需高频读取（如 >1kHz），建议降低调用频率或自行做均值滤波。
     *         读取后同时更新内部缓存 _aoValue，可通过 getAO() 获取。
     *
     * @note   若 AO 引脚无效（构造时传入 255），返回 0。
     *
     * @see    getAO(), getBrightnessPercent()
     */
    uint16_t readAO();

    /**
     * @brief  读取 DO 数字量（触发硬件 digitalRead）
     *
     * @return bool DO 引脚电平状态
     *         - true  = HIGH: 光线**暗**（低于阈值）→ 参照参考例程 DO 逻辑
     *         - false = LOW:  光线**亮**（高于阈值）
     *
     * @details 调用 digitalRead() 直接读取模块 DO 引脚的比较器输出。
     *          模块 LM393 比较器逻辑:
     *            - 光敏电阻阻值大（暗）→ 比较器输出 HIGH
     *            - 光敏电阻阻值小（亮）→ 比较器输出 LOW
     *          阈值可通过模块板载电位器调节。
     *
     * @note   **每次调用都会触发一次硬件 GPIO 读取**。
     *         读取后同时更新内部缓存 _doValue。
     *
     * @note   若 DO 引脚无效（构造时传入 255），返回 false。
     *
     * @see    getDO(), isDark(), isBright()
     */
    bool readDO();

    /* ================================================================
     * 缓存读取 — 无硬件触发的软件读取
     * ================================================================ */

    /**
     * @brief  获取最近一次 readAO() 的缓存值（不触发硬件读取）
     *
     * @return uint16_t 缓存的 AO ADC 值，范围 0~4095
     *         - 若从未调用 readAO()，返回 0（初始化默认值）
     *
     * @note   适合在需要多次引用同一采样值的场景使用，
     *         避免重复触发 ADC 转换。
     *
     * @see    readAO(), getDO()
     */
    uint16_t getAO() const;

    /**
     * @brief  获取最近一次 readDO() 的缓存值（不触发硬件读取）
     *
     * @return bool 缓存的 DO 状态
     *         - true  = HIGH: 暗
     *         - false = LOW:  亮
     *         - 若从未调用 readDO()，返回 false（初始化默认值）
     *
     * @see    readDO(), getAO()
     */
    bool getDO() const;

    /* ================================================================
     * 光照状态判断 — 基于 DO 数字阈值
     * ================================================================ */

    /**
     * @brief  判断当前是否光线暗（基于 DO 阈值）
     *
     * @return true=暗（DO=HIGH）, false=亮（DO=LOW）或 DO 引脚无效
     *
     * @note   内部调用 readDO() 触发硬件读取并更新缓存。
     *         等价于 readDO() == HIGH。
     *
     * @see    readDO(), isBright()
     */
    bool isDark();

    /**
     * @brief  判断当前是否光线亮（基于 DO 阈值）
     *
     * @return true=亮（DO=LOW）, false=暗（DO=HIGH）或 DO 引脚无效
     *
     * @note   内部调用 readDO() 触发硬件读取并更新缓存。
     *         等价于 readDO() == LOW。
     *
     * @see    readDO(), isDark()
     */
    bool isBright();

    /* ================================================================
     * 亮度换算
     * ================================================================ */

    /**
     * @brief  将 AO 模拟值换算为亮度百分比（0~100%）
     *
     * @return uint8_t 亮度百分比 0~100
     *         -   0: 最暗（AO=0，完全无光）
     *         -  50: 中等亮度（AO≈2048）
     *         - 100: 最亮（AO=4095，最大光照）
     *
     * @details 换算公式: percent = aoValue * 100 / 4095
     *          纯整数运算，无浮点开销。
     *          AO 值越大 → 百分比越大（正比关系）。
     *
     * @note   使用缓存的 _aoValue 计算，不触发硬件读取。
     *         如需获取最新的百分比，先调用 readAO() 再调用此函数。
     *
     * @note   百分比为线性映射，不代表人眼感知亮度。
     *         人眼对低光照更敏感，如需感知线性可做对数校正。
     *
     * @see    readAO(), getAO()
     */
    uint8_t getBrightnessPercent() const;

    /* ================================================================
     * 非阻塞更新 — 函数桩（预留接口，待后续实现）
     * ================================================================ */

    /**
     * @brief  非阻塞轮询更新（当前为函数桩，待实现）
     *
     * @details 预期行为（未来实现）:
     *          在 loop() 中每次循环调用，自动完成:
     *            - 定时采样 AO 值（可配置采样间隔）
     *            - 自动均值滤波（滑动窗口 / 指数移动平均）
     *            - 检测 DO 状态变化（上升沿/下降沿回调）
     *            - 光照变化超过阈值时触发用户回调
     *
     *          当前设计为函数桩的原因:
     *            - 光敏电阻传感器本身为被动读取器件，无状态机需求
     *            - 参考 LED 模块的 update() 模式预留接口，保持 API 一致性
     *            - 用户可根据需要自行实现采样/滤波逻辑
     *
     * @note   **当前为函数桩，调用后无实际效果。**
     *          实现要点：
     *          1. 新增成员 _sampleInterval 和 _lastSampleTime
     *          2. 新增滑动窗口缓冲区 _aoBuffer[N]
     *          3. 在 update() 中比对 millis() 并自动采样
     *          4. 提供 onBrightChange / onDarkChange 回调注册接口
     *
     * @see    readAO(), readDO()
     */
    void update();

private:
    /* ================================================================
     * 实例成员 — 每个 LightSensor 实例独立维护
     * ================================================================ */

    uint8_t  _aoPin;     ///< AO 模拟输入引脚号，255=无效（不使用 AO）
    uint8_t  _doPin;     ///< DO 数字输入引脚号，255=无效（不使用 DO）
    uint16_t _aoValue;   ///< 缓存的 AO ADC 值（最后一次 readAO() 的结果）
    bool     _doValue;   ///< 缓存的 DO 数字量（最后一次 readDO() 的结果）
};

#endif /* __LIGHTSENSOR_H */
