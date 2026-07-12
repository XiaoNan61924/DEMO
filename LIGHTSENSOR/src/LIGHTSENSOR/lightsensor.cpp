/**
 * @file    lightsensor.cpp
 * @brief   光敏电阻传感器控制封装实现
 *
 * @details 基于 ESP32-S3 的 analogRead() / digitalRead() 实现对
 *          4 线制光敏电阻传感器模块的读取封装。
 *          参照 STM32 参考代码中光敏电阻传感器的读取模式:
 *            - AO 模拟量: ADC 采样（ESP32-S3 12 bit ADC）
 *            - DO 数字量: GPIO 数字输入（模块 LM393 比较器输出）
 *
 *          ── 关键设计决策 ────────────────────────────────
 *
 *          1. 硬件直读模式
 *             每次 readAO() / readDO() 直接调用 Arduino 硬件 API。
 *             不引入中间缓冲或采样中断，保持最简单、最可控的行为。
 *             原因: 光敏电阻为慢速变化信号（光照变化以秒/分钟计），
 *             无需高速连续采样。用户在主循环中控制采样频率即可。
 *
 *          2. 缓存机制
 *             每次 readAO() / readDO() 同时更新内部 _aoValue / _doValue。
 *             getAO() / getDO() 仅返回缓存值，不触发硬件读取。
 *             适用场景: 同一帧内多处引用同一采样值，避免重复 ADC 转换。
 *
 *          3. DO 逻辑同步参考例程
 *             模块 LM393 比较器输出:
 *               - 光敏电阻阻值大（暗）→ 同相输入端电压 < 反相输入端
 *                 → 比较器输出 HIGH → isDark() = true
 *               - 光敏电阻阻值小（亮）→ 同相输入端电压 > 反相输入端
 *                 → 比较器输出 LOW  → isBright() = true
 *             与参考例程的 DO 判断逻辑完全一致。
 *
 *          4. 引脚有效性检查
 *             构造时传入 255 的引脚视为"不使用"。
 *             readAO(255) → 跳过 analogRead(), 返回 0
 *             readDO(255) → 跳过 digitalRead(), 返回 false
 *             允许用户只使用 AO 或只使用 DO，灵活适配场景。
 *
 *          5. 无外部依赖
 *             仅依赖 Arduino.h（analogRead / digitalRead / pinMode），
 *             无需额外库。与 LED/BUTTON/OLED 模块保持一致。
 *
 *          ── 传感器特性参考 ────────────────────────────────
 *
 *          | 光照条件   | 光敏电阻阻值 | AO 电压  | ADC 值 (0~4095) |
 *          |-----------|------------|---------|-----------------|
 *          | 极暗（夜）  | >1MΩ       | ≈0.0V   | ≈0             |
 *          | 室内灯光   | 10~100kΩ   | ≈1.5V   | ≈1800          |
 *          | 明亮（日光）| <1kΩ       | ≈3.3V   | ≈4095          |
 *
 *          注: 实际值因模块个体差异和环境光线而异，以上为典型参考。
 */

#include "lightsensor.h"

/* ================================================================
 * 构造与析构
 * ================================================================ */

/**
 * @brief  构造函数 — 保存 GPIO 配置，不操作硬件
 *
 * @param  aoPin  AO 模拟输入引脚号（255=不使用）
 * @param  doPin  DO 数字输入引脚号（255=不使用）
 *
 * @note   初始化列表将以下成员设为安全的默认值:
 *          _aoValue = 0  → 初始模拟值为 0（最暗）
 *          _doValue = false → 初始数字量为 LOW（亮）
 *          在 begin() 之前，getAO()/getDO() 返回初始值。
 */
LightSensor::LightSensor(uint8_t aoPin, uint8_t doPin)
    : _aoPin(aoPin)
    , _doPin(doPin)
    , _aoValue(0)
    , _doValue(false)
{ }

/**
 * @brief  析构函数 — 不做 GPIO 资源回收
 *
 * @note   光敏传感器无状态外设（无 I2C/SPI/UART），
 *         析构后 GPIO 保持 INPUT 模式。
 *         GPIO 引脚不回收的原因:
 *           光敏传感器模块通常在整个程序生命周期内持续使用，
 *           无需动态销毁实例。
 *         如需释放 GPIO 并设为高阻态:
 *          @code
 *          pinMode(ls._aoPin, INPUT);  // 恢复默认高阻输入
 *          pinMode(ls._doPin, INPUT);
 *          @endcode
 */
LightSensor::~LightSensor() {
    // 不做 GPIO 回收，保持简单
}

/* ================================================================
 * 初始化 — begin()
 * ================================================================ */

/**
 * @brief  初始化硬件 GPIO 模式
 *
 * @note   AO 引脚设置为 INPUT（无上下拉）:
 *          模块 AO 为模拟电压输出，启用内部上下拉（~45kΩ）会与
 *          光敏电阻分压网络并联，影响 ADC 读数准确性。
 *
 * @note   DO 引脚设置为 INPUT（无上下拉）:
 *          模块 DO 为 LM393 比较器推挽输出，驱动能力足够，
 *          无需上下拉。若模块 DO 为开漏输出，需外部上拉电阻（模块已集成）。
 *
 * @note   引脚有效性:
 *         255 为哨兵值，表示"不使用此引脚"。
 *         只有 != 255 的引脚才会执行 pinMode()。
 */
void LightSensor::begin() {
    if (_aoPin != 255) {
        pinMode(_aoPin, INPUT);     // 模拟输入，无上下拉
    }
    if (_doPin != 255) {
        pinMode(_doPin, INPUT);     // 数字输入，模块推挽输出
    }

    // 初始缓存置零
    _aoValue = 0;
    _doValue = false;
}

/* ================================================================
 * 数据读取 — 直接硬件读取
 * ================================================================ */

/**
 * @brief  读取 AO 模拟值 — 触发硬件 ADC 转换
 *
 * @return uint16_t 12 bit ADC 值 0~4095
 *
 * @note   ESP32-S3 ADC 特性:
 *          - 分辨率: 12 bit (0~4095)
 *          - 参考电压: 3.3V（近似值，实际约 3.0~3.3V 范围）
 *          - 采样时间: 默认 SAR ADC 采样周期
 *          - ADC 衰减: 默认 0dB（输入范围 0~1.1V 时需要衰减器）
 *            光敏模块 AO 输出 0~3.3V，需设置 analogRead 对应的衰减
 *            （Arduino 框架下 analogRead 默认 0~3.3V 量程）
 *
 * @note   读取后同步更新 _aoValue 缓存。
 *
 * @note   _aoPin == 255 的保护:
 *          若用户未使用 AO，直接返回缓存值（初始为 0），
 *          避免对无效引脚调用 analogRead()。
 */
uint16_t LightSensor::readAO() {
    if (_aoPin == 255) {
        return _aoValue;        // AO 未使用，返回缓存值（0）
    }
    _aoValue = analogRead(_aoPin);
    return _aoValue;
}

/**
 * @brief  读取 DO 数字量 — 触发硬件 GPIO 读取
 *
 * @return bool DO 引脚电平
 *         true  = HIGH: 暗（低于阈值）
 *         false = LOW:  亮（高于阈值）
 *
 * @note   模块 LM393 比较器工作原理:
 *          LM393 同相输入端 = 光敏电阻分压（光照越强→阻值越小→电压越低）
 *          LM393 反相输入端 = 电位器设定参考电压
 *
 *          当光敏电阻分压 < 参考电压（暗）:
 *            比较器输出 HIGH → digitalRead() = HIGH → 返回 true (暗)
 *
 *          当光敏电阻分压 > 参考电压（亮）:
 *            比较器输出 LOW  → digitalRead() = LOW  → 返回 false (亮)
 *
 *          此逻辑与参考例程 arduino 测试程序中:
 *            val = digitalRead(buttonpin)
 *            if (val == LOW) { LED亮 }  // 检测到光
 *          完全一致。
 *
 * @note   读取后同步更新 _doValue 缓存。
 *
 * @note   _doPin == 255 的保护:
 *          若用户未使用 DO，直接返回缓存值（初始为 false），
 *          避免对无效引脚调用 digitalRead()。
 *
 * @see    isDark(), isBright()
 */
bool LightSensor::readDO() {
    if (_doPin == 255) {
        return _doValue;        // DO 未使用，返回缓存值（false）
    }
    _doValue = (digitalRead(_doPin) == HIGH);
    return _doValue;
}

/* ================================================================
 * 缓存读取 — 无硬件触发
 * ================================================================ */

/**
 * @brief  获取缓存的 AO 值 — 不触发 analogRead()
 *
 * @return uint16_t 最近一次 readAO() 的返回值
 *         若从未调用 readAO()，返回 0
 */
uint16_t LightSensor::getAO() const {
    return _aoValue;
}

/**
 * @brief  获取缓存的 DO 值 — 不触发 digitalRead()
 *
 * @return bool 最近一次 readDO() 的返回值
 *         若从未调用 readDO()，返回 false
 */
bool LightSensor::getDO() const {
    return _doValue;
}

/* ================================================================
 * 光照状态判断 — 基于 DO 数字阈值
 *
 *   设计说明:
 *     isDark() 和 isBright() 直接调用 readDO()，
 *     内部会触发硬件读取并更新 _doValue 缓存。
 *
 *     isDark() 和 isBright() 是互斥的:
 *       光线暗 → DO=HIGH → isDark()=true,  isBright()=false
 *       光线亮 → DO=LOW  → isDark()=false, isBright()=true
 *
 *     边界情况: 光线恰好处于阈值临界点时，DO 可能抖动。
 *     模块 LM393 比较器具有少量迟滞（~10mV），可一定程度上抑制抖动。
 *     如需更强的抗抖动，可在应用层做消抖处理（如连续 N 次采样相同才确认）。
 * ================================================================ */

/**
 * @brief  判断是否光线暗（DO=HIGH）
 * @return true=暗, false=亮/未知（DO 引脚无效时返回 false）
 */
bool LightSensor::isDark() {
    return readDO();        // DO=HIGH → 暗 → true
}

/**
 * @brief  判断是否光线亮（DO=LOW）
 * @return true=亮, false=暗/未知（DO 引脚无效时返回 false）
 */
bool LightSensor::isBright() {
    return !readDO();       // DO=LOW → 亮 → true
}

/* ================================================================
 * 亮度换算
 * ================================================================ */

/**
 * @brief  AO → 百分比换算
 *
 * @return uint8_t 0~100 百分比值
 *
 * @details 公式: percent = aoValue * 100 / 4095
 *          纯整数运算，截断取整（非四舍五入）。
 *          例如: AO=2047 → 2047*100/4095 = 50%（向下取整）
 *
 * @note   使用缓存的 _aoValue，不触发硬件读取。
 *         需先调用 readAO() 获取最新值后再调用此函数。
 *
 * @note   百分比是线性映射。人眼对低光照更敏感，
 *         50% 物理亮度可能感知为 ~70% 视觉亮度。
 *         如需视觉线性，可做 gamma 校正（本类不做，保持简单）。
 */
uint8_t LightSensor::getBrightnessPercent() const {
    // 整数运算: value * 100 / 4095
    // 使用 uint32_t 中间值防止溢出（4095 * 100 = 409500，在 uint16_t 范围外）
    return (uint8_t)(((uint32_t)_aoValue * 100) / ADC_MAX);
}

/* ================================================================
 * 非阻塞更新 — 函数桩（预留）
 *
 *   设计说明:
 *     光敏电阻传感器本身为被动读取设备，不需要像 LED 呼吸灯那样
 *     每帧更新状态机。update() 作为 API 一致性占位，保持与 LED/BUTTON
 *     模块的接口风格统一。
 *
 *     未来实现时需考虑:
 *       - 采样间隔配置（避免过于频繁的 ADC 读取）
 *       - 滑动窗口均值滤波（降低 ADC 噪声）
 *       - DO 状态变化边沿检测（isPressed 风格的 onDark/onBright 事件）
 * ================================================================ */

/**
 * @brief  非阻塞轮询更新 — 函数桩
 *
 * @note   当前不执行任何操作，仅作为 API 占位。
 *         如需周期性自动采样，在此函数内添加定时逻辑。
 */
void LightSensor::update() {
    // TODO: 实现定时采样 + 滤波 + 状态变化检测
    // 当前为函数桩，不执行任何操作
}
