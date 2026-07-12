/**
 * @file    button.cpp
 * @brief   单按键控制封装实现
 *
 * @details 消抖策略参照 STM32 参考代码 Key 模块:
 *            - 20ms 消抖延迟
 *            - INPUT_PULLUP 模式 (按下=LOW, 未按=HIGH)
 *            - 边沿检测 (下降沿=按下, 上升沿=松开)
 *            - 阻塞等待模式 (waitForPress)
 */

#include "button.h"

/* ================================================================
 * 构造与初始化
 * ================================================================ */

/**
 * @brief  构造函数 — 保存 GPIO 和消抖参数
 *
 * @param  pin        GPIO 引脚号
 * @param  debounceMs 消抖时间 ms，默认 20
 */
Button::Button(uint8_t pin, uint8_t debounceMs)
    : _pin(pin)
    , _debounceMs(debounceMs)
    , _reading(HIGH)        // 默认高电平（未按下）
    , _state(HIGH)
    , _lastReading(HIGH)
    , _lastTime(0)
    , _pressTime(0)
{ }

/**
 * @brief  初始化 GPIO — 内部上拉输入
 *
 * @note   参照 STM32 GPIO_Mode_IPU:
 *           按键一端→GPIO, 另一端→GND
 *           内部上拉至高电平, 按下时导通到 GND 拉低
 */
void Button::begin() {
    pinMode(_pin, INPUT_PULLUP);
}

/* ================================================================
 * 读取操作
 * ================================================================ */

/**
 * @brief  读取原始电平（无消抖）
 *
 * @return true=按下(读到LOW), false=未按下(读到HIGH)
 */
bool Button::raw() const {
    return digitalRead(_pin) == LOW;
}

/**
 * @brief  消抖 + 下降沿检测 — 按键按下检测（非阻塞）
 *
 * @details 消抖状态机:
 *           1. 每次调用读取当前 GPIO 电平
 *           2. 若电平与上次不同 → 记录变化时间
 *           3. 等待 debounceMs 后确认稳定状态
 *           4. 稳定态从 HIGH 变为 LOW → 触发按下事件
 *
 *          此方法每帧应调用一次以维持消抖状态。
 *
 * @return true=本帧检测到按下, false=未按下或按住中
 */
bool Button::isPressed() {
    bool pressed = false;

    // 读取当前 GPIO 电平
    _reading = digitalRead(_pin);

    // 电平变化 → 重置消抖计时器
    if (_reading != _lastReading) {
        _lastTime = millis();
    }

    // 消抖时间到 → 确认稳定状态
    if ((millis() - _lastTime) > _debounceMs) {
        // HIGH → LOW: 下降沿 → 按下
        if (_reading == LOW && _state == HIGH) {
            pressed     = true;
            _pressTime  = millis();     // 记录按下时间戳
        }
        // LOW → HIGH: 上升沿 → 松开
        if (_reading == HIGH && _state == LOW) {
            _pressTime  = 0;            // 清零按住计时
        }
        _state = _reading;
    }

    _lastReading = _reading;
    return pressed;
}

/**
 * @brief  消抖 + 上升沿检测 — 按键松开检测（非阻塞）
 *
 * @return true=本帧检测到松开, false=未松开或按住中
 */
bool Button::isReleased() {
    bool released = false;
    _reading = digitalRead(_pin);

    if (_reading != _lastReading) {
        _lastTime = millis();
    }

    if ((millis() - _lastTime) > _debounceMs) {
        // LOW → HIGH: 上升沿 → 松开
        if (_reading == HIGH && _state == LOW) {
            released    = true;
            _pressTime  = 0;
        }
        _state = _reading;
    }

    _lastReading = _reading;
    return released;
}

/**
 * @brief  阻塞等待按键按下并松手
 *
 * @details 参照 STM32 参考代码 Key_GetNum:
 *           1. 循环等待 GPIO 变 LOW（按下）
 *           2. 消抖延时 debounceMs
 *           3. 循环等待 GPIO 变 HIGH（松手）
 *           4. 消抖延时 debounceMs
 *           5. 返回
 *
 * @note   **阻塞函数** — 按下并松手前不会返回。
 *         不响应其他事件，适用于配置/确认场景。
 *         循环中需响应其他事件时应使用 isPressed()/isReleased()。
 */
void Button::waitForPress() {
    // ── 1. 等待按下 ──────────────────────────────────────
    while (digitalRead(_pin) == HIGH) {
        delay(1);   // 极短延迟，避免占满 CPU
    }

    // ── 2. 消抖 ──────────────────────────────────────────
    delay(_debounceMs);

    // ── 3. 等待松手 ──────────────────────────────────────
    while (digitalRead(_pin) == LOW) {
        delay(1);
    }

    // ── 4. 消抖 ──────────────────────────────────────────
    delay(_debounceMs);
}

/**
 * @brief  查询按键是否处于按住状态（稳定后）
 *
 * @return true=按住中, false=未按下
 */
bool Button::isHeld() const {
    return _state == LOW;
}

/**
 * @brief  查询按住持续时间
 *
 * @return 按住时间 (ms)，0=未按下
 */
uint32_t Button::holdTime() const {
    if (_pressTime == 0) return 0;
    return millis() - _pressTime;
}

/**
 * @brief  获取消抖时间配置
 *
 * @return 消抖时间 (ms)
 */
uint8_t Button::getDebounceMs() const {
    return _debounceMs;
}
