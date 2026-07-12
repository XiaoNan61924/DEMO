/**
 * @file    countsensor.h
 * @brief   对射式红外计数传感器控制封装 - ESP32-S3 UNO (WROOM-1-N16R8)
 *
 * @details 每个 CountSensor 实例独立控制一个对射式红外传感器模块。
 *          模块包含两路输出:
 *            - DO (Digital Output): 数字输出，遮挡时输出 LOW
 *            - AO (Analog Output):  模拟电压输出（预留，当前为函数桩）
 *
 *          ── 功能总览 ─────────────────────────────────────
 *          【已实现】
 *            - 中断 + 防抖计数      硬件中断下降沿触发 + 软件时间门控
 *            - 获取计数值           getCount() → uint32_t
 *            - 阈值到达检测         isThresholdReached() → bool
 *            - 设置/获取阈值        setThreshold() / getThreshold()
 *            - 重置计数             resetCount()
 *            - 读取 DO 状态         readDO() / isBlocked()
 *            - 缓存读取             getDO()（不触发硬件读取）
 *          【预留接口（函数桩）】
 *            - 读取 AO 模拟值       readAO() → 声明 + 文档，不实现功能
 *            - 非阻塞轮询更新       update() → 声明 + 文档，不实现功能
 *
 *          ── 硬件规格 ─────────────────────────────────────
 *            模块类型:  对射式红外传感器（槽型光电开关）
 *            工作电压:  3.3V / 5V
 *            DO 输出:   数字开关量
 *                         无遮挡 → DO = HIGH
 *                         有遮挡 → DO = LOW  → 触发计数
 *            AO 输出:   模拟电压（本模块仅做函数桩，不实现功能）
 *
 *          ── 接线方式 ─────────────────────────────────────
 *          VCC → 3.3V        GND → GND
 *          DO  → GPIO18      AO  → GPIO11
 *
 *          ── 基本用法 ─────────────────────────────────────
 *          @code
 *          #include "countsensor.h"
 *
 *          CountSensor cs(18, 11);          // DO=GPIO18, AO=GPIO11
 *
 *          void setup() {
 *              Serial.begin(115200);
 *              cs.begin();
 *              cs.setThreshold(10);          // 每 10 次触发阈值
 *          }
 *
 *          void loop() {
 *              if (cs.isBlocked()) {         // 检测到遮挡
 *                  Serial.print("Count: ");
 *                  Serial.println(cs.getCount());
 *              }
 *              if (cs.isThresholdReached()) {
 *                  Serial.println("Threshold reached!");
 *              }
 *          }
 *          @endcode
 *
 *          ── 多传感器示例 ─────────────────────────────────
 *          @code
 *          CountSensor cs1(18, 255);    // 传感器 1: DO=18, AO=未使用
 *          CountSensor cs2(19, 255);    // 传感器 2: DO=19, AO=未使用
 *
 *          void setup() { cs1.begin(); cs2.begin(); }
 *          void loop() {
 *              Serial.print("CS1="); Serial.print(cs1.getCount());
 *              Serial.print(" CS2="); Serial.println(cs2.getCount());
 *              delay(500);
 *          }
 *          @endcode
 */

#ifndef __COUNTSENSOR_H
#define __COUNTSENSOR_H

#include <Arduino.h>

class CountSensor {
public:
    /* ================================================================
     * 硬件常量
     * ================================================================ */

    /** 默认阈值（计数到达此值触发阈值事件） */
    static const uint32_t DEFAULT_THRESHOLD = 10;

    /** 默认防抖时间（微秒），参照 STM32 参考代码中断防抖策略 */
    static const uint32_t DEFAULT_DEBOUNCE_US = 1000;

    /* ================================================================
     * 构造与初始化
     * ================================================================ */

    /**
     * @brief  构造 CountSensor 实例（绑定 DO/AO 两个 GPIO 引脚）
     *
     * @param  doPin  DO 数字输出引脚号（如 GPIO18）
     *                连接至模块 DO 引脚，通过中断下降沿触发计数。
     *                - 无遮挡: DO = HIGH（INPUT_PULLUP 上拉）
     *                - 有遮挡: DO = LOW（导通到 GND，触发中断+计数）
     *                参照 STM32 参考代码 PB14 外部中断模式。
     *
     * @param  aoPin  AO 模拟输出引脚号（如 GPIO11）
     *                连接至模块 AO 引脚（当前为函数桩，不实现功能）。
     *                传入 255 表示不使用 AO。
     *
     * @note   构造函数仅保存配置，不操作硬件。
     *         硬件初始化需在 setup() 中调用 begin()。
     *         同一 GPIO 不应被多个 CountSensor 实例绑定。
     */
    CountSensor(uint8_t doPin, uint8_t aoPin = 255);

    /**
     * @brief  析构函数 — 释放中断资源
     *
     * @note   调用 detachInterrupt() 解除硬件中断绑定。
     *         若在程序结束前析构，GPIO 保持 INPUT 模式。
     */
    ~CountSensor();

    /**
     * @brief  初始化硬件: GPIO 模式 + 硬件中断绑定
     *
     * @details 内部执行步骤:
     *          1. DO 引脚 → pinMode(_doPin, INPUT_PULLUP)
     *             参照 STM32 GPIO_Mode_IPU，内部上拉至高电平
     *          2. DO 引脚 → attachInterrupt(FALLING) + 时间门控防抖
     *             参照 STM32 EXTI_Trigger_Falling + 二次电平确认
     *          3. AO 引脚（若有效）→ pinMode(_aoPin, INPUT)
     *             函数桩，不启用 ADC
     *
     * @note   **必须且仅需调用一次**，通常在 setup() 中调用。
     *         中断回调在 ISR 中执行，耗时极短（micros() + digitalRead()）。
     *
     * @note   ESP32-S3 所有 GPIO 均支持硬件中断，
     *         无需像 STM32 那样配置 EXTI 线映射和 AFIO。
     */
    void begin();

    /* ================================================================
     * 计数操作
     * ================================================================ */

    /**
     * @brief  获取当前计数值
     *
     * @return uint32_t 计数值 0~4294967295
     *
     * @note   计数值在 ISR 中自增，此函数仅返回缓存值。
     *         在 loop() 中调用不会触发额外硬件操作。
     *
     * @see    resetCount(), isThresholdReached()
     */
    uint32_t getCount() const;

    /**
     * @brief  重置计数值为 0
     *
     * @note   同时重置阈值到达标记。
     *         通常在按钮回调或手动清零场景中调用。
     *
     * @see    getCount()
     */
    void resetCount();

    /* ================================================================
     * 阈值管理
     * ================================================================ */

    /**
     * @brief  设置计数阈值
     *
     * @param  threshold 目标计数值（当 count >= threshold 时触发）
     *
     * @note   默认阈值 = 10（DEFAULT_THRESHOLD）。
     *         设置为 0 表示禁用阈值检测。
     *
     * @see    getThreshold(), isThresholdReached()
     */
    void setThreshold(uint32_t threshold);

    /**
     * @brief  获取当前阈值设置
     *
     * @return uint32_t 阈值
     */
    uint32_t getThreshold() const;

    /**
     * @brief  检测计数是否达到阈值
     *
     * @return true=达到阈值（count >= threshold）, false=未达到
     *
     * @note   达到阈值后保持 true，直到调用 resetCount() 清零。
     *         如需周期性触发（如每 10 个触发一次），
     *         在检测到 true 后调用 resetCount() 即可。
     *
     * @see    setThreshold(), resetCount()
     */
    bool isThresholdReached() const;

    /* ================================================================
     * 传感器状态读取
     * ================================================================ */

    /**
     * @brief  读取 DO 数字量（触发硬件 digitalRead）
     *
     * @return bool DO 引脚电平状态
     *         - true  = LOW:  有遮挡（物体在传感器槽内）
     *         - false = HIGH: 无遮挡
     *
     * @details 调用 digitalRead() 直接读取模块 DO 引脚电平。
     *          参照 STM32 参考代码 GPIO_ReadInputDataBit。
     *
     * @note   **每次调用都会触发一次硬件 GPIO 读取**。
     *         读取后同时更新内部缓存 _doValue。
     *         计数不依赖此函数（由中断驱动），
     *         此函数用于主动查询当前遮挡状态。
     *
     * @see    getDO(), isBlocked()
     */
    bool readDO();

    /**
     * @brief  获取最近一次 readDO() 的缓存值（不触发硬件读取）
     *
     * @return bool 缓存的 DO 状态
     *         - true  = LOW:  有遮挡
     *         - false = HIGH: 无遮挡
     *         - 若从未调用 readDO()，返回 false（初始化默认值）
     *
     * @see    readDO()
     */
    bool getDO() const;

    /**
     * @brief  判断当前是否有物体遮挡（基于 DO 电平）
     *
     * @return true=有遮挡（DO=LOW）, false=无遮挡（DO=HIGH）
     *
     * @note   内部调用 readDO() 触发硬件读取并更新缓存。
     *         等价于 readDO() == true。
     *
     * @see    readDO(), isClear()
     */
    bool isBlocked();

    /**
     * @brief  判断当前是否无遮挡
     *
     * @return true=无遮挡（DO=HIGH）, false=有遮挡（DO=LOW）
     *
     * @see    readDO(), isBlocked()
     */
    bool isClear();

    /* ================================================================
     * 模拟读取 — 函数桩（预留接口，待后续实现）
     * ================================================================ */

    /**
     * @brief  读取 AO 模拟值（当前为函数桩，待实现）
     *
     * @return uint16_t 固定返回 0（函数桩）
     *
     * @note   **当前为函数桩，不执行硬件读取。**
     *         未来实现后返回 ADC 原始值 0~4095。
     *         如需实现:
     *           - pinMode(_aoPin, INPUT)
     *           - analogRead(_aoPin) + 缓存更新
     *
     * @see    update()
     */
    uint16_t readAO();

    /* ================================================================
     * 非阻塞更新 — 函数桩（预留接口，保持 API 一致性）
     * ================================================================ */

    /**
     * @brief  非阻塞轮询更新（当前为函数桩，待实现）
     *
     * @details 预期行为（未来实现）:
     *          在 loop() 中每次循环调用，自动完成:
     *            - 定时采样 AO 值（可配置采样间隔）
     *            - 自动均值滤波
     *            - DO 状态变化上报（isBlocked/isClear 边沿检测回调）
     *
     *          当前设计为函数桩的原因:
     *            - 计数核心功能已由硬件中断驱动，无需 loop() 内更新
     *            - 参照 LIGHTSENSOR 模块预留模式，保持 API 一致性
     *            - 用户可根据需要自行扩展
     *
     * @note   **当前为函数桩，调用后无实际效果。**
     *
     * @see    readAO()
     */
    void update();

    /* ================================================================
     * 友元 — 中断服务程序
     * ================================================================ */

    /**
     * @brief  中断服务程序回调函数
     *
     * @details 声明为友元以访问私有成员 _doPin/_lastIrqUs/_count。
     *          由 attachInterruptParam() 注册，ISR 上下文中执行。
     *          参照 STM32 EXTI15_10_IRQHandler 的中断处理模式。
     */
    friend void IRAM_ATTR _countSensorISR(void* p);

private:
    /* ================================================================
     * 实例成员 — 每个 CountSensor 实例独立维护
     * ================================================================ */

    uint8_t  _doPin;        ///< DO 数字输入引脚号
    uint8_t  _aoPin;        ///< AO 模拟输入引脚号，255=无效
    uint32_t _count;        ///< 当前计数值（在 ISR 中自增）
    uint32_t _threshold;    ///< 计数阈值
    uint32_t _lastIrqUs;    ///< 上次中断触发时间戳（micros），用于防抖
    bool     _doValue;      ///< 缓存的 DO 数字量
    bool     _thresholdFlag;///< 阈值到达标记（到达后保持，resetCount 时清除）
};

#endif /* __COUNTSENSOR_H */
