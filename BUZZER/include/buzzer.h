/**
 * @file    buzzer.h
 * @brief   有源蜂鸣器控制封装 - ESP32-S3 UNO (WROOM-1-N16R8)
 *
 * @details 每个 Buzzer 实例独立控制一个有源蜂鸣器。
 *          有源蜂鸣器内部自带振荡电路，只需 GPIO 输出 HIGH/LOW 即可发声。
 *          通过 LEDC PWM 实现 1%~100% 无极音量调节。
 *
 *          ── 功能总览 ─────────────────────────────────────
 *          【已实现】
 *            - 数字开关   on() / off() / toggle() / write()
 *            - 状态查询   read() / getVolume()
 *            - 音量调节   setVolume(1~100) / volumeUp() / volumeDown()
 *            - 非阻塞蜂鸣 beep(onTime, offTime) + update()
 *          【预留接口（函数桩）】
 *            - 旋律播放   playMelody() （音符数组 + update 驱动）
 *
 *          ── 接线方式 ─────────────────────────────────────
 *            I/O→GPIO, VCC→3.3V, GND→GND  → Buzzer(pin)
 *            （GPIO=LOW 时蜂鸣器两端有压差，导通发声）
 *            如接线方式不同可传入 activeHigh 参数:
 *            VCC→GPIO, GND→GND, I/O→3.3V  → Buzzer(pin, true)
 *
 *          ── 基本用法 ─────────────────────────────────────
 *          @code
 *          #include "buzzer.h"
 *
 *          Buzzer buzzer(4);            // I/O→GPIO4
 *
 *          void setup() {
 *              buzzer.begin();
 *              buzzer.setVolume(50);    // 音量 50%
 *              buzzer.on();             // 鸣叫
 *              delay(1000);
 *              buzzer.off();            // 停止
 *              buzzer.beep(200, 800);   // 间歇蜂鸣: 200ms 响 + 800ms 停
 *          }
 *
 *          void loop() {
 *              buzzer.update();         // 驱动蜂鸣状态机
 *          }
 *          @endcode
 */

#ifndef __BUZZER_H
#define __BUZZER_H

#include <Arduino.h>

class Buzzer {
public:
    /* ================================================================
     * 硬件常量
     * ================================================================ */

    /** 最小音量（百分比），0% = 完全静音 */
    static const uint8_t VOLUME_MIN = 0;

    /** 最大音量（百分比） */
    static const uint8_t VOLUME_MAX = 100;

    /** 默认音量（百分比） */
    static const uint8_t VOLUME_DEFAULT = 50;

    /* ================================================================
     * 构造与析构
     * ================================================================ */

    /**
     * @brief  构造 Buzzer 实例（绑定一个 GPIO 引脚，尚未初始化硬件）
     *
     * @param  pin       GPIO 引脚号（如 GPIO4）
     *                   取值范围：ESP32-S3 可用 GPIO
     *
     * @param  activeHigh 有效电平极性，默认 false（低电平有效）
     *                    - false: 低电平有效 → I/O→GPIO, VCC→3.3V, GND→GND
     *                              GPIO=LOW 时蜂鸣器两端有压差，导通发声
     *                    - true : 高电平有效 → VCC→GPIO, GND→GND
     *                              GPIO=HIGH 时蜂鸣器发声
     *
     * @note   构造函数仅保存配置，不操作硬件。
     *          硬件初始化需在 setup() 中调用 begin()。
     */
    Buzzer(uint8_t pin, bool activeHigh = false);

    /**
     * @brief  析构函数
     *
     * @note   当前实现不做 LEDC 通道回收。
     *          如需在运行时动态创建/销毁 Buzzer 实例，建议手动调用
     *          ledcDetachPin() 释放通道后再析构。
     */
    ~Buzzer();

    /**
     * @brief  初始化硬件资源（LEDC PWM 通道 + GPIO 绑定）
     *
     * @details 内部执行步骤:
     *          1. 自动分配一个空闲的 LEDC 通道（从 0 递增，最多 8 个）
     *          2. 调用 ledcSetup() 配置 PWM 参数（2000Hz / 8bit）
     *          3. 调用 ledcAttachPin() 将 GPIO 绑定到该 LEDC 通道
     *          4. 输出初始状态：蜂鸣器关闭
     *
     * @note   **必须且仅需调用一次**，通常在 setup() 中调用。
     *          绑定 LEDC 后该 GPIO 只能通过 ledcWrite() 控制，
     *          不能再使用 digitalWrite()。
     */
    void begin();

    /* ================================================================
     * 基础功能 — 数字开关（已完整实现）
     * ================================================================ */

    /**
     * @brief  蜂鸣器开始鸣叫（以当前音量）
     *
     * @details 内部通过 LEDC PWM 输出使蜂鸣器发声。
     *          音量由上一次 setVolume() 设定，默认为 50%。
     *
     * @note   - 可在 setup() 或 loop() 中随时调用
     *         - 调用后将退出蜂鸣/旋律模式，切回手动控制
     *
     * @see    off(), toggle(), setVolume()
     */
    void on();

    /**
     * @brief  蜂鸣器停止鸣叫
     *
     * @details 内部通过 LEDC PWM 输出 0 占空比，蜂鸣器完全静音。
     *
     * @note   - 调用后将退出蜂鸣/旋律模式，切回手动控制
     *
     * @see    on(), toggle()
     */
    void off();

    /**
     * @brief  翻转蜂鸣器鸣叫状态
     *
     * @details 若当前为响 → 调用 off()；若当前为静音 → 调用 on()。
     *
     * @note   - 调用后将退出蜂鸣/旋律模式，切回手动控制
     *
     * @see    on(), off()
     */
    void toggle();

    /**
     * @brief  直接设置蜂鸣器鸣叫状态
     *
     * @param  state true=鸣叫, false=静音
     *
     * @note   - write(true)  等效于 on()
     *         - write(false) 等效于 off()
     *         - 调用后将退出蜂鸣/旋律模式，切回手动控制
     *
     * @see    on(), off(), read()
     */
    void write(bool state);

    /**
     * @brief  读取蜂鸣器当前鸣叫状态（软件记录值）
     *
     * @return true=鸣叫中, false=静音
     *
     * @note   返回值来自类内部维护的软件状态变量 _state，
     *          而非直接读取 GPIO 电平。
     *
     * @see    write(), getVolume()
     */
    bool read() const;

    /* ================================================================
     * 音量控制 — 百分比音量（0%~100%），基于 LEDC PWM
     * ================================================================ */

    /**
     * @brief  设置蜂鸣器音量（百分比）
     *
     * @details 通过 LEDC 硬件 PWM 输出对应占空比，实现 0%~100% 无极音量。
     *          内部自动根据 _activeHigh 极性计算占空比：
     *            - 高有效: duty = volumePercent × 255 / 100
     *            - 低有效: duty = 255 - volumePercent × 255 / 100
     *
     * @param  percent 音量百分比，取值范围 0~100
     *                 -   0: 完全静音（蜂鸣器不发声）
     *                 -  50: 中等音量
     *                 - 100: 最大音量
     *                 超出范围自动钳位到 [0, 100]
     *
     * @note   - 调用后将退出蜂鸣/旋律模式，切回手动控制
     *         - 仅修改音量参数，不改变 on/off 状态
     *         - 若当前正在鸣叫，音量变化立即生效
     *         - volume=0 时 _state 不会改变，但 _applyPwm() 输出 duty=0（静音）
     *
     * @see    getVolume(), volumeUp(), volumeDown()
     */
    void setVolume(uint8_t percent);

    /**
     * @brief  查询当前音量设定值
     *
     * @return uint8_t 当前音量百分比，范围 0~100
     *
     * @see    setVolume(), volumeUp(), volumeDown()
     */
    uint8_t getVolume() const;

    /**
     * @brief  音量 +1%（上限 100%）
     *
     * @note   - 调用后将退出蜂鸣/旋律模式，切回手动控制
     *         - 到达 100% 后不再增加（无回绕）
     *
     * @see    volumeDown(), setVolume()
     */
    void volumeUp();

    /**
     * @brief  音量 -1%（下限 0%）
     *
     * @note   - 调用后将退出蜂鸣/旋律模式，切回手动控制
     *         - 到达 0% 后不再减少（0% = 完全静音）
     *
     * @see    volumeUp(), setVolume()
     */
    void volumeDown();

    /* ================================================================
     * 非阻塞蜂鸣 — 间歇鸣叫（已完整实现）
     *
     *   设计说明:
     *     非阻塞蜂鸣是最常用的蜂鸣器动态效果（如报警声）。
     *     实现采用"参数设置 + 状态机轮询"的经典模式:
     *       1. beep()    — 设置参数，进入 BEEP 模式
     *       2. update()  — 每帧检查时间并翻转鸣叫状态
     *
     *     非阻塞是必须的:
     *       阻塞式蜂鸣（for + delay）会导致按键扫描、OLED 刷新等
     *       功能完全停止响应。
     *       基于 millis() 的非阻塞实现允许蜂鸣器和其他功能同时运行。
     * ================================================================ */

    /**
     * @brief  启动非阻塞间歇蜂鸣
     *
     * @details 调用后蜂鸣器进入 BEEP 模式，自动循环执行:
     *          ┌──────────┬──────────┐
     *          │  鸣叫阶段  │  静音阶段  │  循环...
     *          └─ onTime ─┴─ offTime ─┘
     *
     * @param  onTime   鸣叫持续时长，单位 毫秒
     *                  - 推荐的实用值：50~1000
     *                  - 传入 0 表示停止蜂鸣，等效于 off()
     *
     * @param  offTime  静音持续时长，单位 毫秒，默认 0
     *                  - 设为 0 表示持续鸣叫不停止
     *                  - 与 onTime 配合可创造"滴—滴—滴"的节奏感
     *
     * @note   **必须配合 update() 使用**
     *          调用 beep() 只是设置参数和模式，
     *          真正的状态翻转在 update() 中每帧计算。
     *
     * @note   调用 on() / off() / toggle() / write() / setVolume()
     *          会立即退出 BEEP 模式，切换为手动控制。
     *
     *          ── 使用示例 ─────────────────────────────────
     *          @code
     *          // 报警声: 200ms 响 + 800ms 停
     *          Buzzer buzzer(4);
     *          void setup() {
     *              buzzer.begin();
     *              buzzer.beep(200, 800);
     *          }
     *          void loop() { buzzer.update(); }
     *          @endcode
     *
     * @see    update(), on(), off()
     */
    void beep(uint32_t onTime, uint32_t offTime = 0);

    /* ================================================================
     * 非阻塞旋律播放 — 函数桩（预留接口，待后续实现）
     * ================================================================ */

    /**
     * @brief  启动非阻塞旋律播放（当前为函数桩，待实现）
     *
     * @details 预期行为：按音符数组依次播放旋律。
     *          非阻塞实现，需配合 update() 使用。
     *
     * @param  notes   音符数组指针
     * @param  length  数组长度
     *
     * @note   **当前为函数桩，调用后无实际效果。**
     *          实现要点：
     *          1. 定义音符频率常量（如 NOTE_C4=262Hz）
     *          2. 新增 _notes/_notesLen/_noteIndex 成员
     *          3. 在 update() 的 MELODY 分支中按节拍切换频率
     *
     * @see    update(), beep()
     */
    void playMelody(const uint16_t* notes, uint8_t length);

    /**
     * @brief  状态机更新函数（驱动非阻塞蜂鸣 / 旋律播放）
     *
     * @details 此函数是所有自动模式的"心脏"，必须在 loop() 中**每次循环都调用**。
     *          内部根据当前 _mode 执行对应逻辑：
     *
     *          - BEEP:   检查时间 → 翻转鸣叫状态
     *          - MELODY: (预留) 按音符切换频率
     *          - NORMAL: 不做任何操作（手动模式）
     *
     *          调用频率越高，蜂鸣切换越精准。
     *          建议不要在 loop() 中使用长时间 delay()。
     *
     * @note   - 必须在 begin() 之后调用
     *         - 在 NORMAL 模式下调用无开销（直接 return）
     *
     * @see    beep(), playMelody()
     */
    void update();

private:
    /* ================================================================
     * 运行模式枚举
     * ================================================================ */

    /**
     * @brief  蜂鸣器工作模式
     *
     *         模式切换规则:
     *         - NORMAL: 默认模式，由 on/off/setVolume 控制
     *         - BEEP:   由 beep() 进入，update() 驱动间歇鸣叫
     *         - MELODY: (预留) 由 playMelody() 进入，update() 驱动旋律
     *
     *         用户调用 on/off/setVolume 等手动控制函数时，
     *         自动从 BEEP/MELODY 切回 NORMAL。
     */
    enum Mode {
        NORMAL,   ///< 手动控制模式（默认），on/off/setVolume 直接生效
        BEEP,     ///< 间歇蜂鸣模式（已实现），由 update() 驱动
        MELODY    ///< 旋律播放模式（预留），由 update() 驱动
    };

    /* ================================================================
     * 静态成员 — LEDC PWM 硬件参数（所有实例共享）
     * ================================================================ */

    /**
     * @brief  下一个可分配的 LEDC 通道号
     *
     *         从 0 开始自动递增，每个 Buzzer 实例在 begin() 时占用一个通道。
     *         ESP32-S3 共有 8 个高速 LEDC 通道（CH0~CH7），
     *         因此最多支持 8 个 Buzzer 实例同时工作。
     */
    static int8_t _nextChannel;

    /**
     * @brief  LEDC PWM 频率，单位 Hz
     *
     *         2000Hz（2kHz）是有源蜂鸣器的推荐驱动频率。
     *         有源蜂鸣器内部自带振荡电路（通常 2~4kHz），
     *         PWM 频率与之匹配可获得稳定响亮的发声效果。
     *         频率太低 → 蜂鸣器振膜无法正常起振
     *         频率太高 → 超出蜂鸣器机械响应范围
     */
    static const uint16_t LEDC_FREQ = 2000;

    /**
     * @brief  LEDC PWM 分辨率，单位 bit
     *
     *         8 bit = 256 级占空比（0~255），对应 1%~100% 音量。
     *         ESP32-S3 支持最高 15 bit，但 8 bit 对音量调节已足够。
     */
    static const uint8_t LEDC_RES = 8;

    /* ================================================================
     * 实例成员 — 每个 Buzzer 实例独立维护
     * ================================================================ */

    uint8_t  _pin;            ///< GPIO 引脚号（构造时指定，不可变）
    bool     _activeHigh;     ///< 有效电平极性（构造时指定，不可变）
    int8_t   _ledcChannel;    ///< 绑定的 LEDC 通道号，-1=尚未 begin() 或分配失败
    bool     _state;          ///< 当前鸣叫状态，true=响, false=静音
    uint8_t  _volume;         ///< 当前音量百分比 0~100（0=静音, setVolume() 设置）

    // ── 模式与蜂鸣参数 ──────────────────────────────────

    Mode     _mode;              ///< 当前工作模式（NORMAL / BEEP / MELODY）
    uint32_t _beepOnTime;        ///< 蜂鸣鸣叫时长 ms（beep() 设置）
    uint32_t _beepOffTime;       ///< 蜂鸣静音时长 ms（beep() 设置）
    uint32_t _beepLastToggle;    ///< 上次翻转时间戳（millis() 值）
    bool     _beepInOnPhase;     ///< 当前是否在鸣叫阶段（true=鸣叫中, false=静音中）

    /* ================================================================
     * 私有方法
     * ================================================================ */

    /**
     * @brief  将内部软件状态同步到 LEDC 硬件寄存器
     *
     * @details 根据 _state、_volume 和 _activeHigh 计算 LEDC 占空比并写入硬件。
     *          此函数是本类中**唯一直接操作硬件的函数**，
     *          所有音量/状态变化最终都通过它生效。
     *
     *          占空比计算:
     *            _state=false → duty=255(低有效时关) or 0(高有效时关)
     *            _state=true  → rawDuty=volume×255/100
     *              _activeHigh=false → duty=255-rawDuty (LOW占比越高越响)
     *              _activeHigh=true  → duty=rawDuty   (HIGH占比越高越响)
     *
     * @note   若 _ledcChannel < 0（未初始化），直接返回不操作硬件。
     */
    void _applyPwm();

    /**
     * @brief  退出自动模式（BEEP / MELODY），回到手动控制（NORMAL）
     *
     * @details 当用户主动调用 on/off/setVolume 等手动函数时调用。
     *          仅切换 _mode 标志，不改变 _state / _volume 值，
     *          不操作硬件（硬件更新由调用方在之后执行）。
     *
     * @note   已在 NORMAL 模式下调用无副作用（重复切换无害）。
     */
    void _exitAutoMode();
};

#endif /* __BUZZER_H */
