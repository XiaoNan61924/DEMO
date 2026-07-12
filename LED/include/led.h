/**
 * @file    led.h
 * @brief   单 LED 控制封装 - ESP32-S3 UNO (WROOM-1-N16R8)
 *
 * @details 每个 Led 实例独立控制一个物理 LED，互不影响。
 *
 *          ── 功能总览 ─────────────────────────────────────
 *          【已实现】
 *            - 数字开关   on() / off() / toggle() / write()
 *            - 状态查询   read() / getBrightness()
 *            - PWM 调光   setBrightness(0~255)
 *            - 呼吸灯     breath(渐变周期, 等待时间) + update()
 *          【预留接口（函数桩）】
 *            - 非阻塞闪烁 blink(间隔)
 *
 *          ── 接线方式 ─────────────────────────────────────
 *            低有效 (默认): VCC→3.3V, GND→GPIO  → Led(pin)
 *            高有效:        VCC→GPIO,  GND→GND  → Led(pin, false)
 *
 *          ── 基本用法 ─────────────────────────────────────
 *          @code
 *          #include "led.h"
 *
 *          // 创建 5 路 LED 实例（低电平有效，GPIO1/7/6/5/4）
 *          Led led1(1), led2(7), led3(6), led4(5), led5(4);
 *
 *          void setup() {
 *              led1.begin();           // 初始化（分配 LEDC 通道）
 *              led1.on();              // 点亮
 *              led1.setBrightness(128); // 半亮
 *              led1.breath(5000, 5000); // 5s 渐变 + 5s 等待
 *          }
 *
 *          void loop() {
 *              led1.update();          // 驱动呼吸状态机（必须循环调用）
 *          }
 *          @endcode
 */

#ifndef __LED_H
#define __LED_H

#include <Arduino.h>

class Led {
public:
    /* ================================================================
     * 构造与析构
     * ================================================================ */

    /**
     * @brief  构造 Led 实例（绑定一个 GPIO 引脚，尚未初始化硬件）
     *
     * @param  pin       GPIO 引脚号（如 1, 7, 6, 5, 4）
     *                   取值范围：ESP32-S3 可用 GPIO
     *
     * @param  activeLow 有效电平极性，默认 true（低电平有效）
     *                   - true : 低电平有效 → VCC→3.3V, GND→GPIO
     *                             GPIO=LOW 时 LED 亮，GPIO=HIGH 时 LED 灭
     *                   - false: 高电平有效 → VCC→GPIO, GND→GND
     *                             GPIO=HIGH 时 LED 亮，GPIO=LOW 时 LED 灭
     *
     * @note   构造函数仅保存配置，不操作硬件。
     *          硬件初始化需在 setup() 中调用 begin()。
     *          同一 GPIO 不应被多个 Led 实例绑定（LEDC 冲突会导致异常）。
     */
    Led(uint8_t pin, bool activeLow = true);

    /**
     * @brief  析构函数
     *
     * @note   当前实现不做 LEDC 通道回收。
     *          如需在运行时动态创建/销毁 Led 实例，建议手动调用
     *          ledcDetachPin() 释放通道后再析构。
     */
    ~Led();

    /**
     * @brief  初始化硬件资源（LEDC PWM 通道 + GPIO 绑定）
     *
     * @details 内部执行步骤:
     *          1. 自动分配一个空闲的 LEDC 通道（从 0 递增，最多 8 个）
     *          2. 调用 ledcSetup() 配置 PWM 参数（5000Hz / 8bit）
     *          3. 调用 ledcAttachPin() 将 GPIO 绑定到该 LEDC 通道
     *          4. 输出初始状态：LED 熄灭
     *
     * @note   **必须且仅需调用一次**，通常在 setup() 中调用。
     *          每个 Led 实例占用一个 LEDC 通道（ESP32-S3 共 8 个高速通道），
     *          超出 8 个实例时后续 begin() 将静默失败（LED 不受控制）。
     *          绑定 LEDC 后该 GPIO 只能通过 ledcWrite() 控制，
     *          不能再使用 digitalWrite()。
     *
     * @see    ESP32-S3 Technical Reference Manual — LEDC 章节
     */
    void begin();

    /* ================================================================
     * 基础功能 — 数字开关（已完整实现）
     * ================================================================ */

    /**
     * @brief  点亮 LED（最大亮度 255）
     *
     * @details 等效于 setBrightness(255)。
     *          内部通过 LEDC PWM 输出最小占空比（低有效时 duty=0），
     *          使 GPIO 输出有效电平，LED 以最大亮度点亮。
     *
     * @note   - 可在 setup() 或 loop() 中随时调用
     *         - 调用后将退出呼吸灯/闪烁模式，切回手动控制
     *         - 若需恢复呼吸灯，需重新调用 breath()
     *
     * @see    off(), toggle(), setBrightness()
     */
    void on();

    /**
     * @brief  熄灭 LED（亮度 0）
     *
     * @details 等效于 setBrightness(0)。
     *          内部通过 LEDC PWM 输出最大占空比（低有效时 duty=255），
     *          使 GPIO 输出无效电平，LED 完全熄灭。
     *
     * @note   - 调用后将退出呼吸灯/闪烁模式，切回手动控制
     *
     * @see    on(), toggle(), setBrightness()
     */
    void off();

    /**
     * @brief  翻转 LED 亮灭状态
     *
     * @details 若当前为亮 → 调用 off()；若当前为灭 → 调用 on()。
     *          翻转后的亮度始终为 255（全亮）或 0（全灭），
     *          不会保留之前 setBrightness() 设置的中间亮度值。
     *
     * @note   - 调用后将退出呼吸灯/闪烁模式，切回手动控制
     *
     * @see    on(), off()
     */
    void toggle();

    /**
     * @brief  直接设置 LED 亮灭状态
     *
     * @param  state true=点亮（亮度 255）, false=熄灭（亮度 0）
     *
     * @note   - write(true)  等效于 on()
     *         - write(false) 等效于 off()
     *         - 调用后将退出呼吸灯/闪烁模式，切回手动控制
     *         - 适合在需要传入 bool 变量的场景使用
     *
     * @see    on(), off(), read()
     */
    void write(bool state);

    /**
     * @brief  读取 LED 当前亮灭状态（软件记录值）
     *
     * @return true=亮（_brightness > 0），false=灭（_brightness == 0）
     *
     * @note   返回值来自类内部维护的软件状态变量 _state，
     *          而非直接读取 GPIO 电平。
     *          在呼吸灯模式下，亮度会随时间变化，read() 反映当前时刻的真实状态。
     *
     * @see    write(), getBrightness()
     */
    bool read() const;

    /* ================================================================
     * PWM 调光 — 无极亮度控制（已实现，基于 LEDC 硬件 PWM）
     * ================================================================ */

    /**
     * @brief  设置 LED 亮度（PWM 无极调光）
     *
     * @details 通过 LEDC 硬件 PWM 输出对应占空比，实现 0~255 共 256 级亮度。
     *          内部自动根据 _activeLow 极性计算占空比：
     *            - 低有效: duty = 255 - brightness（duty 越小 LED 越亮）
     *            - 高有效: duty = brightness     （duty 越大 LED 越亮）
     *
     * @param  brightness 亮度值，取值范围 0~255
     *                     -   0: LED 完全熄灭
     *                     - 128: LED 半亮（约 50% 占空比）
     *                     - 255: LED 最大亮度
     *
     * @note   - 调用后将退出呼吸灯/闪烁模式，切回手动控制
     *         - 亮度 > 0 时 read() 返回 true，亮度 = 0 时返回 false
     *         - 人眼对亮度感知非线性的，128 并非视觉上的"一半亮度"，
     *           如需视觉线性可在此函数上层做 gamma 校正
     *
     * @see    getBrightness(), on(), off(), breath()
     */
    void setBrightness(uint8_t brightness);

    /**
     * @brief  查询当前亮度设定值
     *
     * @return uint8_t 当前亮度值，范围 0~255
     *         - 手动模式下：返回最后一次 setBrightness() / on() / off() 设定的值
     *         - 呼吸模式下：返回当前呼吸曲线计算出的实时亮度值
     *
     * @note   返回值来自软件变量 _brightness，不通过硬件回读。
     *          若 LEDC 通道未初始化（_ledcChannel < 0），仍返回软件值。
     *
     * @see    setBrightness(), read()
     */
    uint8_t getBrightness() const;

    /* ================================================================
     * 呼吸灯 — 非阻塞 sin 曲线渐变（已完整实现）
     * ================================================================ */

    /**
     * @brief  启动呼吸灯效果（非阻塞，sin 曲线）
     *
     * @details 调用后 LED 进入 BREATH 模式，自动循环执行:
     *          ┌──────────────┬──────────────┐
     *          │  渐变阶段     │  等待阶段     │  循环...
     *          │  灭→亮→灭     │  LED 保持熄灭 │
     *          │  sin 曲线    │              │
     *          └─ cycleTime ──┴─ waitTime  ──┘
     *
     *          亮度曲线公式:
     *            brightness = (sin(phase × 2π - π/2) + 1) / 2 × 255
     *
     *          此公式保证:
     *            phase=0   → 亮度=0   (灭)
     *            phase=0.5 → 亮度=255 (最亮)
     *            phase=1   → 亮度=0   (灭，平滑衔接下一周期)
     *
     * @param  cycleTime 一个完整渐变周期时长，单位 毫秒
     *                   - 该时间内 LED 完成 灭→亮→灭 一次完整渐变
     *                   - 推荐的实用值：2000~10000（2s~10s）
     *                   - 传入 0 表示停止呼吸灯，等效于 breath(0, 0) → off()
     *
     * @param  waitTime  渐变结束后的等待时间，单位 毫秒，默认 0
     *                   - 等待期间 LED 保持熄灭
     *                   - 设为 0 表示无等待，上一个周期结束后立即开始下一个周期
     *                   - 结合 cycleTime 可创造出"呼吸→停顿→呼吸"的节奏感
     *
     * @note   **必须配合 update() 使用**
     *          调用 breath() 只是设置参数和模式，
     *          真正的亮度更新在 update() 中每帧计算。
     *          若 loop() 中未调用 update()，LED 状态不会变化。
     *
     * @note   调用 on() / off() / toggle() / write() / setBrightness()
     *          会立即退出呼吸模式，切换为手动控制。
     *          如需恢复呼吸，需重新调用 breath()。
     *
     * @note   调用 breath(0, 0) 可手动停止呼吸灯并熄灭 LED。
     *
     *          ── 使用示例 ─────────────────────────────────
     *          @code
     *          // 单灯呼吸
     *          Led led(1);
     *          void setup() {
     *              led.begin();
     *              led.breath(5000, 3000);  // 5s 渐变 + 3s 等待
     *          }
     *          void loop() { led.update(); }
     *
     *          // 5 灯依次波浪呼吸（各间隔 2s 启动）
     *          Led leds[5] = {Led(1), Led(7), Led(6), Led(5), Led(4)};
     *          void setup() {
     *              for (auto& l : leds) l.begin();
     *              for (auto& l : leds) { l.breath(5000, 5000); delay(2000); }
     *          }
     *          void loop() { for (auto& l : leds) l.update(); }
     *          @endcode
     *
     * @see    update(), setBrightness(), on(), off()
     */
    void breath(uint32_t cycleTime, uint32_t waitTime = 0);

    /* ================================================================
     * 非阻塞闪烁 — 函数桩（预留接口，待后续实现）
     * ================================================================ */

    /**
     * @brief  启动非阻塞闪烁（当前为函数桩，待实现）
     *
     * @details 预期行为：LED 以固定频率在亮/灭之间自动切换。
     *          非阻塞实现，需配合 update() 使用。
     *
     * @param  interval 闪烁间隔，单位 毫秒
     *                  - LED 每隔 interval ms 翻转一次亮灭状态
     *                  - 传入 0 表示停止闪烁，回到手动模式
     *
     * @note   **当前为函数桩，调用后无实际效果。**
     *          实现要点：
     *          1. 新增成员 _blinkInterval 和 _lastToggleTime
     *          2. 在 update() 的 BLINK 分支中比对 millis() 并翻转
     *
     * @see    update(), breath()
     */
    void blink(uint32_t interval);

    /**
     * @brief  状态机更新函数（驱动呼吸灯 / 闪烁等非阻塞功能）
     *
     * @details 此函数是所有自动模式的"心脏"，必须在 loop() 中**每次循环都调用**。
     *          内部根据当前 _mode 执行对应逻辑：
     *
     *          - BREATH: 计算 sin 曲线亮度 → 写入 LEDC PWM
     *          - BLINK:  (预留) 检查时间 → 翻转状态
     *          - NORMAL: 不做任何操作（手动模式）
     *
     *          调用频率越高，呼吸灯动画越平滑。
     *          建议不要在 loop() 中使用长时间 delay()，否则动画会卡顿。
     *
     * @note   - 必须在 begin() 之后调用
     *         - 在 NORMAL 模式下调用无开销（直接 return）
     *         - 每个 Led 实例需独立调用自己的 update()
     *         - 不要在多个 Led 实例之间共享 update() 调用
     *
     * @see    breath(), blink(), setBrightness()
     */
    void update();

private:
    /* ================================================================
     * 运行模式枚举
     * ================================================================ */

    /**
     * @brief  LED 工作模式
     *
     *         模式切换规则:
     *         - NORMAL: 默认模式，由 on/off/setBrightness 控制
     *         - BLINK:  (预留) 由 blink() 进入，update() 驱动
     *         - BREATH: 由 breath() 进入，update() 驱动
     *
     *         用户调用 on/off/setBrightness 等手动控制函数时，
     *         自动从 BLINK/BREATH 切回 NORMAL。
     */
    enum Mode {
        NORMAL,   ///< 手动控制模式（默认），on/off/setBrightness 直接生效
        BLINK,    ///< 闪烁模式（预留），由 update() 驱动
        BREATH    ///< 呼吸灯模式（已实现），由 update() 驱动 sin 曲线
    };

    /* ================================================================
     * 静态成员 — LEDC PWM 硬件参数（所有实例共享）
     * ================================================================ */

    /**
     * @brief  下一个可分配的 LEDC 通道号
     *
     *         从 0 开始自动递增，每个 Led 实例在 begin() 时占用一个通道。
     *         ESP32-S3 共有 8 个高速 LEDC 通道（CH0~CH7），
     *         因此最多支持 8 个 Led 实例同时工作。
     */
    static int8_t _nextChannel;

    /**
     * @brief  LEDC PWM 频率，单位 Hz
     *
     *         5000Hz（5kHz）是人眼无法察觉闪烁的最低实用频率。
     *         频率越高 PWM 越平滑，但会轻微增加功耗。
     *         所有 Led 实例共用此频率（底层自动合并定时器）。
     */
    static const uint16_t LEDC_FREQ = 5000;

    /**
     * @brief  LEDC PWM 分辨率，单位 bit
     *
     *         8 bit = 256 级占空比（0~255），与 setBrightness(0~255) 直接对应。
     *         ESP32-S3 支持最高 15 bit，但 8 bit 对 LED 调光已足够。
     */
    static const uint8_t LEDC_RES = 8;

    /* ================================================================
     * 实例成员 — 每个 Led 实例独立维护
     * ================================================================ */

    uint8_t _pin;            ///< GPIO 引脚号（构造时指定，不可变）
    bool    _activeLow;      ///< 有效电平极性（构造时指定，不可变）
    int8_t  _ledcChannel;    ///< 绑定的 LEDC 通道号，-1=尚未 begin() 或分配失败
    bool    _state;          ///< 当前亮灭状态，true=亮(brightness>0), false=灭
    uint8_t _brightness;     ///< 当前亮度值 0~255，setBrightness() / update() 写入

    // ── 模式与呼吸灯参数 ──────────────────────────────────

    Mode     _mode;              ///< 当前工作模式（NORMAL / BLINK / BREATH）
    uint32_t _breathCycleTime;   ///< 呼吸渐变周期 ms（breath() 设置，0=未设置）
    uint32_t _breathWaitTime;    ///< 呼吸等待时间 ms（breath() 设置，0=无等待）
    uint32_t _breathStartTime;   ///< 当前呼吸周期起始时间戳（millis() 值）

    /* ================================================================
     * 私有方法
     * ================================================================ */

    /**
     * @brief  将内部软件状态同步到 LEDC 硬件寄存器
     *
     * @details 根据 _brightness 和 _activeLow 计算 LEDC 占空比并写入硬件。
     *          此函数是本类中**唯一直接操作硬件的函数**，
     *          所有亮度变化最终都通过它生效。
     *
     *          占空比计算:
     *            _activeLow=true  → duty = 255 - _brightness
     *            _activeLow=false → duty = _brightness
     *
     * @note   若 _ledcChannel < 0（未初始化），直接返回不操作硬件。
     */
    void _applyPwm();

    /**
     * @brief  退出自动模式（BREATH / BLINK），回到手动控制（NORMAL）
     *
     * @details 当用户主动调用 on/off/setBrightness 等手动函数时调用。
     *          仅切换 _mode 标志，不改变 _brightness / _state 值，
     *          不操作硬件（硬件更新由调用方在之后执行）。
     *
     * @note   已在 NORMAL 模式下调用无副作用（重复切换无害）。
     *          不清理呼吸参数，如需恢复呼吸可重新调用 breath()。
     */
    void _exitAutoMode();
};

#endif /* __LED_H */
