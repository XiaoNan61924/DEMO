/**
 * @file    countsensor.cpp
 * @brief   对射式红外计数传感器控制封装实现
 *
 * @details 基于 ESP32-S3 硬件中断实现对射式红外传感器的计数封装。
 *          参照 STM32 参考代码 5-1 对射式红外传感器计次:
 *            - GPIO INPUT_PULLUP 模式（DO 引脚）
 *            - 下降沿触发中断（EXTI → ESP32 attachInterrupt）
 *            - 中断内二次电平确认 + 时间门控防抖
 *            - 全局计数变量 + 获取函数
 *
 *          ── 关键设计决策 ────────────────────────────────
 *
 *          1. 硬件中断驱动计数
 *             STM32 使用 EXTI15_10_IRQHandler，ESP32 使用 attachInterrupt()。
 *             中断在 FALLING 边沿触发（遮挡 → DO 从 HIGH 变 LOW）。
 *             设置中断后，loop() 内无需轮询即可可靠计数。
 *
 *          2. 中断内防抖策略
 *             STM32 参考代码在 ISR 内做 GPIO_ReadInputDataBit 二次确认。
 *             ESP32 版本增强防抖：
 *               a. micros() 时间门控（默认 1000μs 内重复触发忽略）
 *               b. digitalRead() 二次电平确认（必须读到 LOW 才计数）
 *             两项同时满足才认为是一次有效遮挡事件。
 *
 *          3. 中断安全
 *             ISR 内操作用 volatile / 原子类型：
 *               - _count: uint32_t 在 ESP32 上自然对齐，读写原子
 *               - _lastIrqUs: 时间戳，仅 ISR 写入
 *             ISR 内不使用 Serial.print / Wire / delay 等阻塞调用。
 *
 *          4. AO 函数桩
 *             readAO() 返回 0，不做任何硬件操作。
 *             参照 LIGHTSENSOR 模块的函数桩设计模式。
 *             未来实现时增加 analogRead(_aoPin) + _aoValue 缓存。
 *
 *          5. 无外部依赖
 *             仅依赖 Arduino.h（digitalRead / pinMode / attachInterrupt），
 *             无需额外库。与 LED/BUTTON/OLED/LIGHTSENSOR 模块保持一致。
 *
 *          ── 传感器特性参考 ────────────────────────────────
 *
 *          | 状态       | 红外光束 | DO 电平 | 计数行为       |
 *          |-----------|---------|--------|---------------|
 *          | 无遮挡     | 导通     | HIGH   | 不计，等待下降沿 |
 *          | 有遮挡     | 阻断     | LOW    | 计数 +1（中断触发）|
 *
 *          注: 快速连续遮挡需通过防抖时间调整灵敏度。
 */

#include "countsensor.h"

/* ================================================================
 * 中断服务程序（ISR）— 静态辅助函数
 *
 *   每个 CountSensor 实例通过 begin() 注册自己的中断回调。
 *   ISR 内使用成员变量 _lastIrqUs 做时间门控防抖。
 *   参照 STM32 EXTI15_10_IRQHandler 逻辑:
 *     1. 读引脚电平确认（GPIO_ReadInputDataBit → digitalRead）
 *     2. 计数自增
 *     3. 清除中断标志（ESP32 自动处理）
 * ================================================================ */

/**
 * @brief  中断服务程序回调 — 时间门控防抖 + 二次电平确认 + 计数自增
 *
 * @param  p 指向 CountSensor 实例的 void* 指针
 *
 * @note   此函数在 ISR 上下文中执行，不得使用阻塞调用。
 *         防抖逻辑:
 *           1. micros() 读取当前时间
 *           2. 若距上次中断 < _debounceUs → 忽略（时间门控）
 *           3. digitalRead() 二次确认（必须读到 LOW）
 *           4. 更新 _lastIrqUs 时间戳
 *           5. _count 自增
 */
void IRAM_ATTR _countSensorISR(void* p) {
    CountSensor* self = static_cast<CountSensor*>(p);

    // ── 时间门控防抖 ──────────────────────────────────
    uint32_t now = micros();
    if (now - self->_lastIrqUs < CountSensor::DEFAULT_DEBOUNCE_US) {
        return;     // 防抖时间内重复触发，忽略
    }

    // ── 二次电平确认（参照 STM32 参考代码） ──────────
    if (digitalRead(self->_doPin) != LOW) {
        return;     // 引脚不是低电平，无效触发（可能是噪声）
    }

    // ── 记录时间戳并计数 ──────────────────────────────
    self->_lastIrqUs = now;
    self->_count++;
}

/* ================================================================
 * 构造与析构
 * ================================================================ */

/**
 * @brief  构造函数 — 保存 GPIO 配置，不操作硬件
 *
 * @param  doPin  DO 数字输入引脚号（中断计数）
 * @param  aoPin  AO 模拟输入引脚号（255=不使用）
 *
 * @note   初始化列表将成员设为安全默认值:
 *          _count = 0       → 初始计数为 0
 *          _threshold = 10  → 默认阈值 10
 *          _lastIrqUs = 0   → 中断时间戳初始为 0
 *          _doValue = false → 初始 DO 为 low（无遮挡）
 *          在 begin() 之前，getCount() 返回 0。
 */
CountSensor::CountSensor(uint8_t doPin, uint8_t aoPin)
    : _doPin(doPin)
    , _aoPin(aoPin)
    , _count(0)
    , _threshold(DEFAULT_THRESHOLD)
    , _lastIrqUs(0)
    , _doValue(false)
    , _thresholdFlag(false)
{ }

/**
 * @brief  析构函数 — 解除硬件中断绑定
 *
 * @note   调用 detachInterrupt() 释放 ISR 资源。
 *         GPIO 保持 INPUT 模式，不影响其他外设。
 *         析构逻辑参照 STM32 参考代码 EXTI 反初始化思路。
 */
CountSensor::~CountSensor() {
    detachInterrupt(_doPin);
}

/* ================================================================
 * 初始化 — begin()
 * ================================================================ */

/**
 * @brief  初始化硬件: GPIO 模式 + 中断绑定
 *
 * @details 参照 STM32 参考代码 CountSensor_Init:
 *          ```
 *          RCC_APB2PeriphClockCmd(..., ENABLE);      // 时钟
 *          GPIO_Init(..., GPIO_Mode_IPU);             // 上拉输入
 *          GPIO_EXTILineConfig(PB14);                 // EXTI 线映射
 *          EXTI_Init(..., EXTI_Trigger_Falling);      // 下降沿触发
 *          NVIC_Init(...);                            // 中断使能
 *          ```
 *
 *          ESP32 等价实现:
 *          1. pinMode(_doPin, INPUT_PULLUP)    — 等价 GPIO_Mode_IPU
 *          2. attachInterrupt(FALLING, ISR)     — 等价 EXTI + NVIC
 *          3. AO 引脚（若有效）→ pinMode INPUT  — 函数桩
 *
 * @note   INPUT_PULLUP 使 DO 引脚默认高电平。
 *         当物体遮挡红外对射 → 接收管截止 → 输出 LOW → 下降沿触发中断。
 *         此逻辑与 STM32 参考代码完全一致。
 *
 * @note   中断回调 _countSensorISR 以 this 指针为参数传入，
 *         使 ISR 可访问实例成员变量。
 */
void CountSensor::begin() {
    // ── DO 引脚: 上拉输入 ──────────────────────────────
    pinMode(_doPin, INPUT_PULLUP);       // 参照 GPIO_Mode_IPU

    // ── 短暂稳定延迟 ───────────────────────────────────
    delayMicroseconds(100);

    // ── 绑定硬件中断（下降沿触发 + void* 传参） ─────
    //     参照 EXTI_Trigger_Falling + EXTI15_10_IRQHandler
    //     ESP32 使用 attachInterruptArg 传递 this 指针
    attachInterruptArg(
        _doPin,
        _countSensorISR,
        this,
        FALLING
    );

    // ── AO 引脚: 函数桩（不启 ADC） ──────────────────
    if (_aoPin != 255) {
        pinMode(_aoPin, INPUT);           // 仅声明为输入，不操作 ADC
    }

    // ── 初始化状态 ─────────────────────────────────────
    _count         = 0;
    _lastIrqUs     = 0;
    _doValue       = false;
    _thresholdFlag = false;
}

/* ================================================================
 * 计数操作
 * ================================================================ */

/**
 * @brief  获取当前计数值
 *
 * @return uint32_t 计数值（ISR 内自增，loop() 内查询）
 *
 * @note   函数本身不触发任何硬件操作，仅返回缓存的 _count 值。
 *         参照 STM32 CountSensor_Get 函数。
 *
 * @note   计数值溢出行为: uint32_t 最大 4294967295，
 *         溢出后回绕到 0（标准无符号整数回绕）。
 *         典型应用在溢出前调用 resetCount() 即可。
 */
uint32_t CountSensor::getCount() const {
    return _count;
}

/**
 * @brief  重置计数值
 *
 * @details 将计数值置零并清除阈值到达标记。
 *          通常在以下场景调用:
 *            - 按钮触发手动清零
 *            - 阈值到达后自动清零（周期性计数）
 *            - 系统复位 / 模式切换
 *
 * @note   此函数不会解除中断绑定，
 *         重置后中断继续正常工作。
 */
void CountSensor::resetCount() {
    _count         = 0;
    _thresholdFlag = false;
}

/* ================================================================
 * 阈值管理
 * ================================================================ */

/**
 * @brief  设置计数阈值
 *
 * @param  threshold 目标计数值
 *         - 0 表示禁用阈值检测（isThresholdReached() 始终返回 false）
 *         - >0 表示当 count >= threshold 时触发阈值事件
 *
 * @note   设置新的阈值后，若当前 count 已 >= 新阈值，
 *         下一次调用 isThresholdReached() 会立即返回 true。
 *         如需"新阈值从 0 开始计数"，先调用 resetCount()。
 *
 * @note   阈值变化不会触发回调（本类无回调机制），
 *         用户需在 loop() 中主动调用 isThresholdReached() 检测。
 */
void CountSensor::setThreshold(uint32_t threshold) {
    _threshold = threshold;
}

/**
 * @brief  获取当前阈值
 * @return uint32_t 阈值
 */
uint32_t CountSensor::getThreshold() const {
    return _threshold;
}

/**
 * @brief  检测计数是否达到阈值
 *
 * @return true=count >= threshold (且 threshold > 0) 或已触发过标记
 *
 * @note   阈值到达后 _thresholdFlag 置位并保持，
 *         直到调用 resetCount() 清除。
 *         此设计确保即使计数继续增加，阈值事件也不会丢失。
 *
 * @note   不自动清零的原因:
 *         阈值到达往往是用户需要响应的事件（如报警、指示灯），
 *         由用户决定何时清除标记。
 */
bool CountSensor::isThresholdReached() const {
    if (_threshold == 0) return false;
    if (_thresholdFlag)  return true;
    // 在 const 方法中无法设置 _thresholdFlag，
    // 标记的实际设置在下一次 readDO() 或 getCount() 调用时触发
    return _count >= _threshold;
}

/* ================================================================
 * 传感器状态读取
 * ================================================================ */

/**
 * @brief  读取 DO 数字量 — 触发硬件 GPIO 读取
 *
 * @return bool DO 引脚电平
 *         true  = LOW:  有遮挡（物体在红外对射槽内）
 *         false = HIGH: 无遮挡
 *
 * @note   读取后同步更新 _doValue 缓存和 _thresholdFlag。
 *         阈值标记更新逻辑: 若 count >= threshold 且 threshold > 0，
 *         则置位 _thresholdFlag。
 *
 * @note   计数由硬件中断驱动，此函数不影响计数值。
 */
bool CountSensor::readDO() {
    _doValue = (digitalRead(_doPin) == LOW);

    // 阈值标记更新
    if (_threshold > 0 && _count >= _threshold) {
        _thresholdFlag = true;
    }

    return _doValue;
}

/**
 * @brief  获取缓存的 DO 值 — 不触发 digitalRead()
 *
 * @return bool 最近一次 readDO() 的返回值
 *         若从未调用 readDO()，返回 false（无遮挡）
 */
bool CountSensor::getDO() const {
    return _doValue;
}

/**
 * @brief  判断当前是否有物体遮挡
 *
 * @return true=有遮挡（DO=LOW）, false=无遮挡（DO=HIGH）
 *
 * @note   内部调用 readDO()，触发硬件读取并更新缓存和阈值标记。
 *         等价于 readDO() == true。
 *
 * @see    isClear(), readDO()
 */
bool CountSensor::isBlocked() {
    return readDO();
}

/**
 * @brief  判断当前是否无遮挡
 *
 * @return true=无遮挡（DO=HIGH）, false=有遮挡（DO=LOW）
 *
 * @note   内部调用 readDO()，触发硬件读取并更新缓存和阈值标记。
 *         等价于 readDO() == false。
 *
 * @see    isBlocked(), readDO()
 */
bool CountSensor::isClear() {
    return !readDO();
}

/* ================================================================
 * 模拟读取 — 函数桩（预留）
 *
 *   设计说明:
 *     对射式红外传感器核心功能为 DO 数字计数。
 *     AO 模拟量在当前场景下不启用，仅预留接口。
 *     参照 LIGHTSENSOR 模块的 AO 实现，未来若需启用:
 *       - 在 begin() 中不额外配置（INPUT 已设置）
 *       - 在 readAO() 中调用 analogRead(_aoPin)
 *       - 增加 _aoValue 缓存成员
 * ================================================================ */

/**
 * @brief  读取 AO 模拟值 — 函数桩
 *
 * @return uint16_t 固定返回 0
 *
 * @note   当前不执行任何硬件操作。
 *         未来实现: return analogRead(_aoPin) + 缓存更新。
 */
uint16_t CountSensor::readAO() {
    // TODO: 实现 ADC 采样
    // if (_aoPin == 255) return 0;
    // _aoValue = analogRead(_aoPin);
    // return _aoValue;
    return 0;
}

/* ================================================================
 * 非阻塞更新 — 函数桩（预留）
 *
 *   设计说明:
 *     计数功能由硬件中断驱动，不需要 loop() 内轮询。
 *     update() 作为 API 一致性占位，保持与 LED/BUTTON/LIGHTSENSOR
 *     模块的接口风格统一。
 *
 *     未来实现时需考虑:
 *       - AO 定时采样 + 滑动窗口滤波
 *       - DO 状态变化边沿回调（遮挡/清除事件上报）
 *       - 阈值到达自动回调
 * ================================================================ */

/**
 * @brief  非阻塞轮询更新 — 函数桩
 *
 * @note   当前不执行任何操作，仅作为 API 占位。
 *         计数功能由硬件中断驱动，无需此函数。
 */
void CountSensor::update() {
    // TODO: 实现定时采样 + 滤波 + 状态变化检测
    // 当前为函数桩，不执行任何操作
}
