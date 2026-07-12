/**
 * @file    encoder.h
 * @brief   增量式旋转编码器控制封装 - ESP32-S3 UNO (WROOM-1-N16R8)
 *
 * @details 每个 Encoder 实例独立控制一个增量式旋转编码器。
 *          内置 4 态正交解码器（查表法），支持中断和轮询两种模式。
 *
 *          ── 功能总览 ─────────────────────────────────────
 *          【已实现】
 *            - 旋转计数           getCount() → int32_t（正=CW, 负=CCW）
 *            - 方向检测           getDirection() → +1(CW) / -1(CCW) / 0(停)
 *            - 旋转状态            isRotating() → bool
 *            - 计数管理           resetCount() / setCount()
 *            - 速度检测           getSpeed() → 脉冲/秒（EMA 平滑）
 *            - 中断模式（默认）    begin() → 双引脚 CHANGE 中断（4 倍频）
 *            - 轮询模式           update() → 状态机驱动（可热切换）
 *            - 模式切换           useInterrupt(bool)
 *          【预留接口（函数桩）】
 *            - 加速度检测         getAcceleration()
 *
 *          ── 核心解码原理 ─────────────────────────────────
 *          4 态正交解码器（查表法）:
 *            将 A/B 两相编码为 2 位状态 (A<<1)|B，共 4 种状态。
 *            通过 prev_state → curr_state 查表得到 +1(CW) / -1(CCW) / 0(无效)。
 *            无效跳变（如 00↔11、01↔10）自动过滤，提供硬件级消抖。
 *
 *            4 倍频: 双引脚 CHANGE 触发 → 每个 AB 完整周期产生 4 次计数。
 *                     20 PPR 编码器 → 80 计数/圈。
 *
 *          ── 接线方式 ─────────────────────────────────────
 *          VCC → 3.3V            GND → GND
 *          CLK (A 相) → GPIO4   DT (B 相) → GPIO20
 *          按键 SW → 不使用
 *
 *          ── 基本用法 ─────────────────────────────────────
 *          @code
 *          #include "encoder.h"
 *
 *          Encoder enc(4, 20);            // CLK=GPIO4, DT=GPIO20
 *
 *          void setup() {
 *              Serial.begin(115200);
 *              enc.begin();                // 默认中断模式（ISR 自动计数）
 *          }
 *
 *          void loop() {
 *              // 读取计数（ISR 已自动更新，无需 update()）
 *              Serial.print("Count: ");
 *              Serial.print(enc.getCount());
 *              Serial.print(" Dir: ");
 *              Serial.println(enc.getDirection());
 *              delay(100);
 *          }
 *          @endcode
 */

#ifndef __ENCODER_H
#define __ENCODER_H

#include <Arduino.h>

class Encoder {
public:
    /* ================================================================
     * 常量
     * ================================================================ */

    /** 旋转超时时间（毫秒）
     *  超过此时间无脉冲则认为编码器已停止旋转。
     *  isRotating() 和 getSpeed() 均依赖此超时判定。 */
    static const uint32_t ROTATION_TIMEOUT_MS = 200;

    /* ================================================================
     * 构造与析构
     * ================================================================ */

    /**
     * @brief  构造 Encoder 实例（绑定 CLK / DT 两个 GPIO 引脚）
     *
     * @param  clkPin  CLK（A 相）引脚号，如 GPIO4
     *                 旋转编码器的 A 相输出，顺时针时 A 超前 B 90°
     *
     * @param  dtPin   DT（B 相）引脚号，如 GPIO20
     *                 旋转编码器的 B 相输出，逆时针时 B 超前 A 90°
     *
     * @note   构造函数仅保存配置，不操作硬件。
     *          硬件初始化需在 setup() 中调用 begin()。
     *          同一 GPIO 不应被多个 Encoder 实例绑定。
     *
     * @note   输入模式为 INPUT_PULLUP（内部上拉），
     *          编码器公共端接 GND 即可，无需外部上拉电阻。
     */
    Encoder(uint8_t clkPin, uint8_t dtPin);

    /**
     * @brief  析构函数 — 释放中断资源
     *
     * @note   调用 detachInterrupt() 解除 CLK 和 DT 引脚的中断绑定。
     *         若中断未启用则不执行任何操作。
     */
    ~Encoder();

    /**
     * @brief  初始化硬件: GPIO 模式 + 中断绑定 + 初始状态读取
     *
     * @details 内部执行步骤:
     *          1. CLK / DT 引脚 → pinMode(INPUT_PULLUP)
     *             内置上拉，编码器公共端接 GND
     *          2. 读取初始 AB 电平作为正交解码状态机起点
     *          3. CLK / DT 引脚 → attachInterrupt(CHANGE, _encoderISR, this)
     *             双引脚均触发 CHANGE（上升沿+下降沿），实现 4 倍频
     *
     * @note   **必须且仅需调用一次**，通常在 setup() 中调用。
     *         中断模式下计数在 ISR 中自动更新，无需在 loop() 中调用 update()。
     *         如需切换到纯轮询模式，调用 useInterrupt(false)。
     *
     * @note   4 倍频说明:
     *         每个完整的 A/B 方波周期产生 4 次中断 → 4 次计数。
     *         对于 20 PPR 编码器，每圈 80 次计数。
     *         若需 2 倍频（每周期 2 次），可修改 begin() 中仅对 CLK 启用中断。
     *
     * @see    useInterrupt(), update()
     */
    void begin();

    /* ================================================================
     * 计数操作
     * ================================================================ */

    /**
     * @brief  获取当前累计计数值
     *
     * @return int32_t 计数值
     *         - 正数 = 顺时针累计步数（CW 方向）
     *         - 负数 = 逆时针累计步数（CCW 方向）
     *         - 0    = 初始位置或已归零
     *
     * @note   计数值在 ISR 或 update() 中更新，
     *          此函数仅返回 volatile int32_t 变量，无硬件开销。
     *
     * @note   范围: int32_t（-2147483648 ~ 2147483647）。
     *         典型应用中手动调用 resetCount() 避免溢出。
     *
     * @see    resetCount(), setCount()
     */
    int32_t getCount() const;

    /**
     * @brief  重置计数值为 0
     *
     * @note   同时清除方向标志和速度数据。
     *          适用于手动"归零"操作。
     *          不改变中断/轮询模式状态。
     *
     * @see    setCount(), getCount()
     */
    void resetCount();

    /**
     * @brief  手动设置计数值
     *
     * @param  count 目标计数值（任意 int32_t 值）
     *
     * @note   应用场景:
     *          - 开机从 EEPROM/Flash 恢复上次保存的位置
     *          - 与其他系统同步位置基准
     *          - 校准后设为零位
     *
     * @see    resetCount(), getCount()
     */
    void setCount(int32_t count);

    /* ================================================================
     * 方向与状态
     * ================================================================ */

    /**
     * @brief  获取最近一次旋转方向
     *
     * @return int8_t 方向指示
     *         - +1 = 顺时针 (CW)
     *         - -1 = 逆时针 (CCW)
     *         -  0 = 停止 / 尚未旋转
     *
     * @note   方向值来自最近一次有效脉冲检测时的判定。
     *          两次脉冲之间（编码器静止时）保持不变，
     *          超时后配合 isRotating() 判断实际状态。
     *
     * @see    isRotating()
     */
    int8_t getDirection() const;

    /**
     * @brief  判断编码器是否正在旋转
     *
     * @return true=正在旋转（ROTATION_TIMEOUT_MS 内有脉冲）, false=静止
     *
     * @note   基于最近一次脉冲时间戳与 ROTATION_TIMEOUT_MS 比较。
     *         旋转停止后最多延迟一个超时周期才会返回 false。
     *
     * @see    getSpeed(), getDirection()
     */
    bool isRotating() const;

    /* ================================================================
     * 速度检测
     * ================================================================ */

    /**
     * @brief  获取旋转速度（脉冲每秒）
     *
     * @return float 瞬时脉冲频率（Hz），0.0 = 静止
     *
     * @details 通过测量相邻两次脉冲的时间间隔计算瞬时速度，
     *          再通过 EMA（指数移动平均）平滑输出，减少抖动。
     *
     *          EMA 平滑系数 = 0.3，越小越平滑但响应越慢。
     *
     * @note   长时间无脉冲后自动衰减至 0.0。
     *         4 倍频模式下的脉冲频率 = 4 × A/B 方波频率。
     *         转换为 RPM: RPM = getSpeed() × 60 / PPR / 4
     *
     * @see    isRotating()
     */
    float getSpeed() const;

    /* ================================================================
     * 模式切换
     * ================================================================ */

    /**
     * @brief  启用/禁用中断模式
     *
     * @param  enable true=中断模式（默认，ISR 驱动）, false=纯轮询模式
     *
     * @note   中断模式: 计数值在 ISR 中实时更新，loop() 内无需任何操作。
     *         轮询模式: 需在 loop() 中调用 update()，适合低频应用或调试。
     *
     *         切换模式时:
     *         - 不清除计数值（无缝过渡）
     *         - 中断→轮询: detachInterrupt() 解除两个引脚的中断
     *         - 轮询→中断: attachInterrupt() 重新绑定两个引脚
     *         - 可在运行中随时热切换
     *
     * @note   轮询模式调用频率建议 >1kHz（即每 ms 一次），
     *         以免漏掉快速旋转时的脉冲。
     *         若编码器旋转速度 >50 脉冲/秒，强烈建议使用中断模式。
     *
     * @see    update(), begin()
     */
    void useInterrupt(bool enable);

    /* ================================================================
     * 非阻塞更新 — 轮询模式驱动
     * ================================================================ */

    /**
     * @brief  状态机更新函数（轮询模式的核心驱动）
     *
     * @details 在轮询模式（useInterrupt(false)）下，
     *          此函数每次调用时读取 CLK/DT 电平，
     *          通过 4 态正交解码查表更新计数值。
     *
     *          中断模式下（默认）此函数直接返回，零开销。
     *
     *          轮询基于状态变化（非时间采样），
     *          因此即使调用频率较低也不会丢步，
     *          但低于脉冲频率时可能漏计数。
     *
     * @note   必须在 loop() 中**每次循环都调用**。
     *         中断模式下调用无开销（第一行即 return）。
     *
     * @see    useInterrupt(), begin()
     */
    void update();

    /* ================================================================
     * 加速度检测 — 函数桩（预留接口，待后续实现）
     * ================================================================ */

    /**
     * @brief  获取旋转加速度（当前为函数桩，待实现）
     *
     * @return float 固定返回 0.0（函数桩）
     *
     * @note   **当前为函数桩，调用后无实际效果。**
     *         未来实现思路:
     *          - 维护速度历史环形缓冲区
     *          - 计算 dv/dt 得到加速度
     *          - 可用于检测"快转/慢转/急停"手势
     *
     * @see    getSpeed()
     */
    float getAcceleration() const;

    /* ================================================================
     * 友元 — 中断服务程序
     * ================================================================ */

    /**
     * @brief  中断服务程序回调函数（CLK 和 DT 引脚共享）
     *
     * @details 声明为友元以访问私有成员。
     *          由 attachInterruptArg() 注册，ISR 上下文中执行。
     *          ISR 内读取 A/B 电平 → 查表 → 更新计数/方向/时间戳。
     *
     * @note   ISR 约束:
     *          - 不使用 Serial / Wire / delay 等阻塞调用
     *          - 不分配动态内存
     *          - 仅操作 volatile 成员变量和 digitalRead
     *          - ESP32-S3 240MHz 下执行时间 < 2μs
     */
    friend void IRAM_ATTR _encoderISR(void* p);

private:
    /* ================================================================
     * 4 态正交解码器 — 查找表
     * ================================================================ */

    /**
     * @brief  正交解码状态转换表
     *
     * @details index = (prev_state << 2) | curr_state
     *          其中 state = (A << 1) | B  （2 位编码，0~3）
     *
     *          value: +1=CW(顺时针), -1=CCW(逆时针), 0=无效跳变
     *
     *          状态转换图:
     *                CW:   00 → 10 → 11 → 01 → 00 ...
     *                CCW:  00 → 01 → 11 → 10 → 00 ...
     *
     *          无效跳变（如 00↔11 或 01↔10）自动返回 0 过滤，
     *          提供硬件级消抖，无需额外的延时消抖逻辑。
     */
    static const int8_t QUAD_TABLE[16];

    /* ================================================================
     * 实例成员
     * ================================================================ */

    uint8_t _clkPin;               ///< CLK（A 相）引脚号
    uint8_t _dtPin;                ///< DT（B 相）引脚号
    volatile int32_t _count;       ///< 累计计数值（ISR / update 中更新）
    volatile int8_t  _dir;         ///< 最近一次方向 +1/-1/0
    volatile uint32_t _lastPulseUs;///< 最近一次脉冲时间戳（micros，ISR 写入）
    float _speed;                  ///< EMA 平滑速度值（脉冲/秒）
    bool  _useInterrupt;           ///< 是否启用中断模式

    // ── 轮询模式状态（仅轮询模式使用） ─────────────────
    uint8_t  _lastAB;              ///< 上一次 AB 编码（轮询模式状态机状态）
};

#endif /* __ENCODER_H */
