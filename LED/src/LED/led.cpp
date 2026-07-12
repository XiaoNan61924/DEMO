/**
 * @file    led.cpp
 * @brief   单 LED 控制封装实现
 *
 * @details 基于 ESP32-S3 LEDC 硬件 PWM 外设，实现单 LED 的:
 *          - 数字开关控制（on / off / toggle / write）
 *          - 无极 PWM 调光（setBrightness 0~255）
 *          - 非阻塞呼吸灯（breath + update，sin 曲线渐变）
 *
 *          ── 关键设计决策 ────────────────────────────────
 *
 *          1. 全 PWM 驱动:
 *             所有操作均通过 ledcWrite() 控制，不使用 digitalWrite()。
 *             原因: 一旦 GPIO 通过 ledcAttachPin() 绑定到 LEDC 通道，
 *             digitalWrite() 即失效。统一走 PWM 保证行为一致。
 *
 *          2. LEDC 通道自动分配:
 *             静态计数器 _nextChannel 从 0 递增，每个实例占用一个通道。
 *             ESP32-S3 有 8 个高速通道，最多同时驱动 8 个 Led 实例。
 *
 *          3. 有效电平抽象:
 *             通过 _activeLow 标志在 _applyPwm() 中统一处理极性反转，
 *             上层逻辑（on/off/setBrightness/breath）只需关心 0~255 亮度值，
 *             无需感知底层电平极性。
 *
 *          4. 模式状态机:
 *             Mode 枚举 + update() 轮询，实现非阻塞呼吸/闪烁。
 *             手动函数调用时通过 _exitAutoMode() 切回 NORMAL，
 *             避免手动操作与自动模式互相覆盖。
 *
 *          ── 极性映射表 ──────────────────────────────────
 *
 *          | _activeLow | LED 接线              | 亮条件      | duty 公式        |
 *          |-----------|----------------------|------------|-----------------|
 *          | true      | VCC→3.3V, GND→GPIO   | GPIO=LOW   | 255-brightness  |
 *          | false     | VCC→GPIO,  GND→GND   | GPIO=HIGH  | brightness      |
 */

#include "led.h"
#include <math.h>   // sin(), PI（呼吸灯曲线计算）

/* ================================================================
 * 静态成员初始化
 * ================================================================ */

// 从 LEDC 通道 0 开始分配。
// ESP32-S3 有 8 个高速通道（CH0~CH7），每实例占用一个。
int8_t Led::_nextChannel = 0;

/* ================================================================
 * 构造与析构
 * ================================================================ */

/**
 * @brief  构造函数 — 保存用户配置，不操作硬件
 *
 * @param  pin       GPIO 引脚号，由调用方指定
 * @param  activeLow 有效电平极性
 *                   true  = 低有效 (VCC→3.3V, GND→GPIO)
 *                   false = 高有效 (VCC→GPIO, GND→GND)
 *
 * @note   初始化列表将以下成员设为安全的默认值:
 *          _state      = false    → read() 返回"灭"
 *          _brightness = 0        → 亮度归零
 *          _mode       = NORMAL   → 默认手动控制
 *          _ledcChannel = -1      → 标记未初始化（begin() 前不操作硬件）
 */
Led::Led(uint8_t pin, bool activeLow)
    : _pin(pin)
    , _activeLow(activeLow)
    , _ledcChannel(-1)              // -1: 尚未初始化，_applyPwm() 检查此值跳过硬件操作
    , _state(false)                 // 默认熄灭，与 _brightness=0 一致
    , _brightness(0)                // 亮度归零
    , _mode(NORMAL)                 // 手动控制模式
    , _breathCycleTime(0)           // 呼吸参数未设置
    , _breathWaitTime(0)
    , _breathStartTime(0)
{ }

/**
 * @brief  析构函数 — 当前不做通道回收
 *
 * @note   实现考量:
 *          如果析构时回收 LEDC 通道（调用 ledcDetachPin），
 *          通道号可能被后续创建的 Led 实例复用。
 *          但这需要维护一个"空闲通道池"或引用计数，
 *          对于固定数量的 LED 项目而言过度设计。
 *          因此当前保持简单: 析构不回收通道。
 *
 *          如需在运行时动态销毁 Led 实例并确保 GPIO 释放:
 *          @code
 *          ledcDetachPin(led._pin);   // 解除 GPIO 绑定
 *          pinMode(led._pin, INPUT);  // 恢复为输入（高阻态）
 *          @endcode
 */
Led::~Led() {
    // 通道不回收，保持简单
}

/* ================================================================
 * 初始化 — begin()
 * ================================================================ */

/**
 * @brief  初始化硬件: 分配 LEDC 通道 → 配置 PWM → 绑定 GPIO → 输出初始状态
 *
 * @note   调用前检查:
 *          - _nextChannel < 8  → 正常分配
 *          - _nextChannel >= 8 → 通道耗尽，本实例将不受控制（静默失败）
 *
 * @note   LEDC 参数选择说明:
 *          - 频率 5000Hz: 高于人眼闪烁感知阈值（~60Hz），PWM 视觉平滑
 *          - 分辨率 8bit: 对应 0~255 亮度范围，与 setBrightness() 参数直接映射
 *
 * @note   ledcAttachPin() 的副作用:
 *          一旦 GPIO 绑定到 LEDC 通道，该引脚的输出将完全由 LEDC 控制器接管。
 *          此后对此引脚调用 digitalWrite() 将无效或行为未定义。
 *          所有控制必须通过 ledcWrite() 进行，这也是本类全 PWM 驱动的原因。
 *
 * @note   初始输出:
 *          _brightness=0, _activeLow=true → duty=255 → GPIO=HIGH → LED 灭
 *          确保上电瞬间 LED 不会意外闪烁。
 */
void Led::begin() {
    if (_nextChannel >= 8) {
        // 8 个 LEDC 高速通道已全部占用，后续实例无法工作
        return;
    }
    _ledcChannel = _nextChannel++;      // 分配通道后自增，为下一个实例做准备

    /*
     * ledcSetup(channel, freq, resolution):
     *   将指定通道配置为 5000Hz / 8bit PWM 输出。
     *   同频同分辨率的多个通道会自动合并到同一硬件定时器（ESP32-S3 有 4 个定时器）。
     *   5 个 Led 实例共用 1 个定时器即可，剩余 3 个留给其他外设。
     */
    ledcSetup(_ledcChannel, LEDC_FREQ, LEDC_RES);

    /*
     * ledcAttachPin(pin, channel):
     *   将 GPIO 引脚连接到指定 LEDC 通道的输出。
     *   此后该 GPIO 的输出 = LEDC 通道的 PWM 波形。
     */
    ledcAttachPin(_pin, _ledcChannel);

    // 输出初始状态: LED 熄灭
    _state      = false;
    _brightness = 0;
    _mode       = NORMAL;
    _applyPwm();
}

/* ================================================================
 * 基础功能 — 数字开关
 *
 *   设计说明:
 *     所有手动控制函数（on/off/toggle/write/setBrightness）
 *     在修改状态前都调用 _exitAutoMode()，确保:
 *       1. 呼吸灯/闪烁模式下用户可随时手动接管
 *       2. 手动设定后不会被 update() 覆盖
 *       3. 无需用户记忆"先停止呼吸再调亮度"的操作顺序
 * ================================================================ */

/**
 * @brief  点亮 LED — 亮度设为最大值 255
 *
 * @note   调用链: on() → _exitAutoMode() → _brightness=255 → _applyPwm() → LEDC
 */
void Led::on() {
    _exitAutoMode();        // 若在呼吸中 → 退出呼吸
    _state      = true;
    _brightness = 255;      // 最大亮度
    _applyPwm();
}

/**
 * @brief  熄灭 LED — 亮度设为最小值 0
 *
 * @note   调用链: off() → _exitAutoMode() → _brightness=0 → _applyPwm() → LEDC
 */
void Led::off() {
    _exitAutoMode();        // 若在呼吸中 → 退出呼吸
    _state      = false;
    _brightness = 0;        // 完全熄灭
    _applyPwm();
}

/**
 * @brief  翻转亮灭状态
 *
 * @note   翻转逻辑基于 _state（软件标志）而非 GPIO 电平。
 *          翻转后亮度始终为 255 或 0，不保留中间亮度值。
 *          如需保留亮度后翻转，可使用 write(!read())。
 */
void Led::toggle() {
    _exitAutoMode();
    if (_state) {
        off();
    } else {
        on();
    }
}

/**
 * @brief  直接设置亮灭状态
 *
 * @param  state true=亮(亮度255), false=灭(亮度0)
 *
 * @note   write() 是 on()/off() 的参数化版本，
 *          更适合在需要传入 bool 变量的场景使用。
 */
void Led::write(bool state) {
    if (state) {
        on();
    } else {
        off();
    }
}

/**
 * @brief  查询当前亮灭状态
 *
 * @return true=亮(_brightness > 0), false=灭(_brightness == 0)
 *
 * @note   返回软件变量 _state，不是 GPIO 电平。
 *          此设计的优点:
 *          - 无需 digitalRead()（节省一次 GPIO 读取）
 *          - 不受 GPIO 外部拉低/干扰影响
 *          - 在呼吸灯模式下反映当前帧的真实状态
 */
bool Led::read() const {
    return _state;
}

/* ================================================================
 * PWM 调光 — 无极亮度
 * ================================================================ */

/**
 * @brief  设置 LED 亮度（PWM 无极调光）
 *
 * @param  brightness 目标亮度 0~255
 *                    0   = 完全熄灭（等效 off()）
 *                    128 = 约 50% 占空比
 *                    255 = 最大亮度（等效 on()）
 *
 * @note   人眼亮度感知是近似对数关系:
 *          brightness=128 在物理上是 50% 占空比，
 *          但人眼感知的亮度约为最大亮度的 70%~80%。
 *          如需视觉线性亮度，可在调用前做 gamma 校正:
 *          @code
 *          // gamma 2.2 校正示例
 *          float linear = perceptualBrightness / 255.0f;   // 0.0~1.0
 *          uint8_t pwm = (uint8_t)(pow(linear, 2.2f) * 255);
 *          led.setBrightness(pwm);
 *          @endcode
 *
 * @note   退出自动模式:
 *          调用此函数会退出呼吸灯/闪烁模式。
 *          若需在呼吸灯运行中仅调整最大亮度（而非退出呼吸），
 *          目前不支持，需先停止呼吸再重新设置。
 */
void Led::setBrightness(uint8_t brightness) {
    _exitAutoMode();                    // 退出呼吸/闪烁
    _brightness = brightness;
    _state      = (brightness > 0);     // 亮度>0 即视为"亮"
    _applyPwm();
}

/**
 * @brief  查询当前亮度设定值
 *
 * @return 0~255 亮度值
 *
 * @note   返回值来源:
 *          - 手动模式: 最后一次 setBrightness/on/off 的设定值
 *          - 呼吸模式: update() 中实时计算的亮度值
 *          无论哪种模式，返回值都是当前实际输出到 LEDC 的值。
 */
uint8_t Led::getBrightness() const {
    return _brightness;
}

/* ================================================================
 * 呼吸灯 — 非阻塞 sin 曲线渐变
 *
 *   设计说明:
 *     呼吸灯是最常用的 LED 动态效果之一。
 *     实现采用"参数设置 + 状态机轮询"的经典模式:
 *       1. breath()  — 设置参数，进入 BREATH 模式
 *       2. update()  — 每帧计算亮度并写入硬件
 *
 *     选择 sin 曲线而非线性渐变的理由:
 *       sin 曲线在亮部和暗部的亮度变化速度较慢（斜率小），
 *       中间亮度区域变化较快（斜率大），
 *       视觉上比线性渐变更柔和自然（类似自然界的光线变化）。
 *
 *     非阻塞是必须的:
 *       阻塞式呼吸（for + delay）会导致其他 LED 和其他功能
 *       （如按钮扫描、串口通信）完全停止响应。
 *       基于 millis() 的非阻塞实现允许多个 LED 同时独立呼吸。
 * ================================================================ */

/**
 * @brief  启动呼吸灯效果
 *
 * @param  cycleTime 渐变周期 ms（0→255→0 的完整时间）
 * @param  waitTime  等待时间 ms（渐变结束后 LED 保持熄灭），默认 0
 *
 * @note   cycleTime=0 的语义:
 *          传入 cycleTime=0 视为"停止呼吸"。
 *          内部处理: _exitAutoMode() → off() → 回到手动控制、LED 熄灭。
 *
 * @note   _breathStartTime:
 *          记录"当前周期"的起始时刻。
 *          每个周期结束（elapsed >= totalPeriod）后通过取模自动循环，
 *          无需重置此时间戳。
 *
 * @note   _state 的设定:
 *          呼吸期间 _state=true，表示 LED 处于"活动"状态。
 *          read() 在呼吸中可能返回 true 或 false（取决于当前亮度是否为 0）。
 */
void Led::breath(uint32_t cycleTime, uint32_t waitTime) {
    if (cycleTime == 0) {
        // 停止呼吸: 退出自动模式并熄灭
        _exitAutoMode();
        off();
        return;
    }

    _mode             = BREATH;
    _breathCycleTime  = cycleTime;
    _breathWaitTime   = waitTime;
    _breathStartTime  = millis();     // 记录起始时间戳，用于后续相位计算
    _state            = true;         // 呼吸期间视为活动状态
}

/* ================================================================
 * 状态机 — update()
 *
 *   设计说明:
 *     update() 是所有自动模式（呼吸、闪烁）的驱动核心。
 *     必须在 loop() 中每次循环都调用，调用频率 = 动画刷新率。
 *
 *     为什么不在定时器中断中更新:
 *       LEDC PWM 本身由硬件定时器驱动，不需要软件中断。
 *       在 loop() 中更新的优点:
 *       - 简单可控，不会与 Arduino 其他中断冲突
 *       - 调用频率由用户代码控制，可随时暂停（不调用 update()）
 *       - 多个 Led 实例的 update() 可在同一帧内顺序执行，时序一致
 * ================================================================ */

/**
 * @brief  状态机主循环 — 根据 _mode 执行对应逻辑
 *
 * @note   BREATH 分支逻辑:
 *         1. 计算 totalPeriod = cycleTime + waitTime
 *         2. 用 millis() 计算 elapsed = (now - start) % totalPeriod
 *         3. 若 elapsed < cycleTime → 呼吸阶段，sin 映射亮度
 *         4. 若 elapsed >= cycleTime → 等待阶段，亮度保持 0
 *
 * @note   取模运算的作用:
 *         elapsed = (now - start) % totalPeriod
 *         这行代码实现了"无限循环"——每个 totalPeriod 结束后，
 *         elapsed 自动归 0，开始下一个周期，无需手动重置任何变量。
 *
 * @note   等待阶段的优化:
 *         检查 `if (_brightness != 0)` 避免每帧都重复写入相同的 duty=255，
 *         减少不必要的 LEDC 寄存器写入。
 */
void Led::update() {
    switch (_mode) {

    case BREATH: {
        uint32_t now         = millis();
        uint32_t totalPeriod = _breathCycleTime + _breathWaitTime;

        // 防御: 如果周期为 0（未正确初始化），跳过计算
        if (totalPeriod == 0) break;

        // 计算当前在总周期内的位置（自动循环，溢出后归零）
        uint32_t elapsed = (now - _breathStartTime) % totalPeriod;

        if (elapsed < _breathCycleTime) {
            /*
             * ── 呼吸阶段: sin 曲线映射亮度 ─────────────────
             *
             * phase 从 0.0 线性变化到 1.0（对应 cycleTime 时长）
             *
             * 亮度公式推导:
             *   sin(θ) 在 θ∈[-π/2, 3π/2] 范围内从 -1 上升到 1 再降回 -1
             *
             *   θ = phase×2π - π/2  →  θ 范围 [-π/2, 3π/2]
             *
             *   sin(-π/2) = -1  →  (-1+1)/2 = 0.0  → 亮度=0     (phase=0, 灭)
             *   sin(π/2)  =  1  →  ( 1+1)/2 = 1.0  → 亮度=255   (phase=0.5, 峰值)
             *   sin(3π/2) = -1  →  (-1+1)/2 = 0.0  → 亮度=0     (phase=1, 灭)
             *
             * 使用 float 计算而非整数 LUT（查找表）:
             *   5 个 LED × 每帧 1 次 sin() 调用 = 每帧 5 次浮点运算。
             *   ESP32-S3 主频 240MHz，浮点运算开销可忽略（<1μs/次）。
             */
            float phase = (float)elapsed / (float)_breathCycleTime;
            float val   = (sin(phase * 2.0f * PI - PI / 2.0f) + 1.0f) / 2.0f;

            // 将 [0.0, 1.0] 映射到 [0, 255]
            _brightness = (uint8_t)(val * 255.0f);
            _state      = (_brightness > 0);
            _applyPwm();
        } else {
            /*
             * ── 等待阶段: LED 保持熄灭 ────────────────────
             *
             * 仅在亮度尚未归零时才写入硬件（避免重复操作）。
             * _brightness 保持为 0 直到下一个周期的呼吸阶段开始。
             */
            if (_brightness != 0) {
                _brightness = 0;
                _state      = false;
                _applyPwm();
            }
        }
        break;
    }

    case BLINK:
        /*
         * TODO: BLINK 状态机（预留）
         *
         * 实现思路:
         *   if (_blinkInterval > 0 &&
         *       millis() - _lastToggleTime >= _blinkInterval) {
         *       toggle();          // 内部调用 _exitAutoMode，需注意
         *       _lastToggleTime = millis();
         *   }
         *
         * 注意: toggle() 会调用 _exitAutoMode() 切回 NORMAL，
         * 因此 BLINK 分支不能直接调用 toggle()，
         * 需要在内部维护翻转逻辑而不切换模式。
         */
        break;

    case NORMAL:
    default:
        // 手动控制模式: 不做任何自动操作
        // 亮度由 on/off/setBrightness 直接控制
        break;
    }
}

/* ================================================================
 * 非阻塞闪烁 — 函数桩（预留）
 * ================================================================ */

/**
 * @brief  启动非阻塞闪烁（当前为函数桩）
 *
 * @param  interval 闪烁间隔 ms，LED 每 interval ms 翻转一次
 *                  0 = 停止闪烁
 *
 * @note   当前为函数桩，实现后需在 update() 的 BLINK 分支添加对应逻辑。
 *         设计考量:
 *         闪烁模式下 LED 在"亮（亮度255）"和"灭（亮度0）"之间切换，
 *         不考虑中间亮度。如需柔和的闪烁效果，应使用 breath()。
 */
void Led::blink(uint32_t interval) {
    (void)interval;     // 抑制"未使用参数"编译警告
}

/* ================================================================
 * 私有方法
 * ================================================================ */

/**
 * @brief  将软件状态同步到 LEDC 硬件寄存器
 *
 * @details 这是本类中**唯一直接操作硬件的函数**。
 *          所有亮度修改（on/off/setBrightness/breath/update）
 *          最终都通过此函数写入 LEDC 硬件。
 *
 *          占空比计算规则:
 *          ┌───────────┬──────────────────────┬──────────────────────┐
 *          │ _activeLow │ brightness=0 (灭)     │ brightness=255 (亮)   │
 *          ├───────────┼──────────────────────┼──────────────────────┤
 *          │ true      │ duty=255-0=255 (HIGH) │ duty=255-255=0 (LOW) │
 *          │ false     │ duty=0 (LOW)          │ duty=255 (HIGH)      │
 *          └───────────┴──────────────────────┴──────────────────────┘
 *
 * @note   _ledcChannel < 0 的保护:
 *          若 begin() 未调用或通道分配失败，_ledcChannel 保持 -1。
 *          _applyPwm() 检测到此状态后直接返回，避免操作无效硬件。
 */
void Led::_applyPwm() {
    if (_ledcChannel < 0) return;   // 未初始化，跳过硬件操作

    uint8_t duty;
    if (_activeLow) {
        // 低有效: brightness 越大 → duty 越小 → LED 越亮
        duty = 255 - _brightness;
    } else {
        // 高有效: brightness 越大 → duty 越大 → LED 越亮
        duty = _brightness;
    }

    ledcWrite(_ledcChannel, duty);
}

/**
 * @brief  退出自动模式（BREATH / BLINK），回到 NORMAL
 *
 * @details 被 on() / off() / toggle() / write() / setBrightness() 调用。
 *          设计为幂等操作:
 *          - 若当前已在 NORMAL → 不执行任何操作
 *          - 若当前在 BREATH/BLINK → 切换为 NORMAL
 *
 *          不清理呼吸参数（_breathCycleTime 等）的原因:
 *          保留参数方便调试时查询"之前设置的呼吸速度是多少"。
 *          如需彻底清理，调用 breath(0, 0) 即可。
 *
 * @note   仅修改 _mode 标志，不操作硬件。
 *         硬件更新由调用方（on/off/setBrightness）在 _exitAutoMode() 后执行。
 */
void Led::_exitAutoMode() {
    if (_mode != NORMAL) {
        _mode = NORMAL;
    }
}
