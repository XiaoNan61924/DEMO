/**
 * @file    button.h
 * @brief   单按键控制封装 - ESP32-S3 UNO (WROOM-1-N16R8)
 *
 * @details 每个 Button 实例独立控制一个物理按键。
 *          支持消抖检测、边沿触发、阻塞/非阻塞读取。
 *          参照 STM32 参考代码 Key 模块设计模式。
 *
 *          ── 接线方式 ─────────────────────────────────────
 *          按键一端 → GPIO（INPUT_PULLUP）
 *          按键另一端 → GND
 *          未按下 = HIGH, 按下 = LOW
 *
 *          ── 基本用法 ─────────────────────────────────────
 *          @code
 *          #include "button.h"
 *
 *          Button btn(9);           // GPIO9
 *
 *          void setup() {
 *              btn.begin();
 *          }
 *
 *          void loop() {
 *              if (btn.isPressed()) {          // 非阻塞检测
 *                  Serial.println("按下");
 *              }
 *              btn.waitForPress();             // 阻塞等待
 *          }
 *          @endcode
 */

#ifndef __BUTTON_H
#define __BUTTON_H

#include <Arduino.h>

class Button {
public:
    /* ================================================================
     * 常量
     * ================================================================ */

    /** 默认消抖时间 (ms)，参照 STM32 参考代码 Key 模块 */
    static const uint8_t DEFAULT_DEBOUNCE_MS = 20;

    /* ================================================================
     * 构造与初始化
     * ================================================================ */

    /**
     * @brief  构造 Button 实例（保存 GPIO 配置，不操作硬件）
     *
     * @param  pin        GPIO 引脚号（如 GPIO9）
     * @param  debounceMs 消抖时间（毫秒），默认 20ms
     *                    参照 STM32 参考代码 Delay_ms(20) 消抖策略
     */
    Button(uint8_t pin, uint8_t debounceMs = DEFAULT_DEBOUNCE_MS);

    /**
     * @brief  初始化硬件: pinMode(pin, INPUT_PULLUP)
     *
     * @note   必须在 setup() 中调用。
     *          使用内部上拉 (INPUT_PULLUP):
     *            未按下 → digitalRead() = HIGH
     *            按下   → digitalRead() = LOW（导通到 GND）
     *          参照 STM32 参考代码 GPIO_Mode_IPU 模式。
     */
    void begin();

    /* ================================================================
     * 读取操作
     * ================================================================ */

    /**
     * @brief  读取原始电平（无消抖，无状态处理）
     *
     * @return true=按下(LOW), false=未按下(HIGH)
     *
     * @note   内部使用 digitalRead() 直接读取 GPIO。
     *         用于实时检测或用户自行处理消抖的场景。
     */
    bool raw() const;

    /**
     * @brief  消抖后检测按键是否**刚被按下**（下降沿检测，非阻塞）
     *
     * @return true=刚按下（本周期检测到的按下事件），false=未按下或按住中
     *
     * @note   每次按下只触发一次（边沿触发），不会在按住时重复触发。
     *         消抖逻辑:
     *           1. 读取当前电平
     *           2. 若电平变化 → 重置计时器
     *           3. 若稳定超过 debounceMs → 确认状态
     *           4. 检测 HIGH→LOW 下降沿 → 返回 true
     *
     * @see    isReleased(), waitForPress()
     */
    bool isPressed();

    /**
     * @brief  消抖后检测按键是否**刚被松开**（上升沿检测，非阻塞）
     *
     * @return true=刚松开，false=未松开或按住中
     *
     * @note   每次松手只触发一次（边沿触发）。
     *         常用于检测"短按"动作的结束时机。
     *
     * @see    isPressed(), waitForPress()
     */
    bool isReleased();

    /**
     * @brief  阻塞等待按键按下并松手
     *
     * @details 参照 STM32 参考代码 Key_GetNum 的阻塞模式:
     *          1. 检测到按下 (LOW) → 延时消抖
     *          2. 等待松手 (HIGH) → 延时消抖
     *          3. 返回
     *
     * @note   **阻塞函数**，会卡住程序直到松手。
     *         适用于简单场景（如设置模式、确认操作）。
     *         复杂场景请使用 isPressed() / isReleased() 非阻塞方法。
     *
     * @see    isPressed(), isReleased()
     */
    void waitForPress();

    /* ================================================================
     * 进阶查询
     * ================================================================ */

    /**
     * @brief  查询按键是否处于按住状态
     *
     * @return true=按住中, false=未按下
     *
     * @note   与 isPressed() 的区别:
     *           isHeld()     → 每帧都返回 true（持续触发）
     *           isPressed()  → 仅按下那帧返回 true（边沿触发）
     */
    bool isHeld() const;

    /**
     * @brief  查询按键处于按住状态的持续时间
     *
     * @return 按住持续时间（毫秒），0=未按下
     *
     * @note   可用于实现"长按"检测: if (btn.holdTime() > 1000) { }
     */
    uint32_t holdTime() const;

    /**
     * @brief  获取配置的消抖时间
     * @return 消抖时间（毫秒）
     */
    uint8_t getDebounceMs() const;

private:
    uint8_t  _pin;         ///< GPIO 引脚号
    uint8_t  _debounceMs;  ///< 消抖时间 (ms)
    bool     _reading;     ///< 当前读数 (HIGH=未按, LOW=按下)
    bool     _state;       ///< 消抖后稳定状态
    bool     _lastReading; ///< 上一帧读数（用于边沿检测）
    uint32_t _lastTime;    ///< 上次电平变化时间戳 (millis)
    uint32_t _pressTime;   ///< 按下起始时间戳 (0=未按下)
};

#endif /* __BUTTON_H */
