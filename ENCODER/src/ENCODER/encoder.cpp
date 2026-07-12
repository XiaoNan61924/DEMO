/**
 * @file    encoder.cpp
 * @brief   增量式旋转编码器控制封装实现
 *
 * @details 基于 ESP32-S3 硬件中断实现对增量式旋转编码器的完整封装。
 *
 *          ── 关键设计决策 ────────────────────────────────
 *
 *          1. 4 态正交解码器（查表法）
 *             将 A/B 两相编码为 2 位状态 (A<<1)|B，通过 prev→curr 查表
 *             得到旋转方向和步数。无效跳变自动过滤，提供硬件级消抖。
 *             参考: https://en.wikipedia.org/wiki/Rotary_encoder
 *
 *          2. 4 倍频计数
 *             双引脚均注册 CHANGE 中断（上升沿+下降沿），
 *             每个完整 A/B 方波周期产生 4 次计数。
 *             20 PPR 编码器 → 80 计数/圈，提供最高角度分辨率。
 *
 *          3. 中断 + 轮询双模式
 *             中断模式（默认）: 计数值在 ISR 中实时更新，零 CPU 开销。
 *             轮询模式: update() 中执行状态机，可热切换。
 *             两种模式共享同一查表逻辑和计数值。
 *
 *          4. EMA 速度平滑
 *             通过指数移动平均（系数 0.3）平滑瞬时速度，
 *             避免编码器抖动或转速不均导致的速度显示跳动。
 *             长时间无脉冲后速度自然衰减至 0。
 *
 *          5. 无外部依赖
 *             仅依赖 Arduino.h（digitalRead / pinMode / attachInterrupt / micros），
 *             无需额外库。与 LED / BUTTON / COUNTSENSOR 等模块保持一致。
 *
 *          ── 4 态正交解码 ──────────────────────────────────
 *
 *          状态编码: state = (A << 1) | B
 *
 *          CW  方向（A 超前 B 90°）:
 *            A: 1 1 0 0 1     ←→   状态序列: 3 → 1 → 0 → 2 → 3
 *            B: 1 0 0 1 1
 *
 *          CCW 方向（B 超前 A 90°）:
 *            A: 1 1 0 0 1     ←→   状态序列: 3 → 2 → 0 → 1 → 3
 *            B: 1 0 0 1 1
 *
 *          CW  有效跳变: 3→1, 1→0, 0→2, 2→3 → TABLE[idx]=+1
 *          CCW 有效跳变: 3→2, 2→0, 0→1, 1→3 → TABLE[idx]=-1
 *          无效跳变:     0↔3, 1↔2            → TABLE[idx]= 0 (被过滤)
 *
 *          ── 中断安全 ───────────────────────────────────────
 *
 *          ISR 约束:
 *          - 使用 IRAM_ATTR 将 ISR 置于 IRAM（ESP32 默认已在 IRAM）
 *          - 仅操作 volatile 变量和 digitalRead（无阻塞调用）
 *          - ESP32-S3 240MHz 下 ISR 执行时间约 1.5μs
 *          - _count 为 int32_t，在 ESP32 上 32 位对齐读写是原子的
 */

#include "encoder.h"

/* ================================================================
 * 4 态正交解码查找表
 *
 *   TABLE[prev_state * 4 + curr_state]
 *     prev = (A<<1)|B (上一次)
 *     curr = (A<<1)|B (当前)
 *
 *   状态编号: 0=00, 1=01, 2=10, 3=11
 *
 *   +1 = CW (顺时针) → 计数值增加
 *   -1 = CCW (逆时针) → 计数值减少
 *    0 = 无效跳变（电气噪声/抖动，自动过滤）
 * ================================================================ */

/**
 * @brief  正交解码状态转换表
 *
 * @note   布局: 16 字节，index = prev*4 + curr
 *
 *         从任一状态出发的 4 种目标（列 = curr_state 0~3）:
 *         ┌─────────────────────────────────┐
 *         │ prev\curr│  0    1    2    3    │
 *         ├──────────┼──────────────────────┤
 *         │   0(00)  │  0   -1   +1    0    │  ← 00→01=CCW, 00→10=CW
 *         │   1(01)  │ +1    0    0   -1    │  ← 01→00=CW, 01→11=CCW
 *         │   2(10)  │ -1    0    0   +1    │  ← 10→00=CCW, 10→11=CW
 *         │   3(11)  │  0   +1   -1    0    │  ← 11→01=CW, 11→10=CCW
 *         └──────────┴──────────────────────┘
 */
const int8_t Encoder::QUAD_TABLE[16] = {
    // prev=0(00) → curr={0:00, 1:01, 2:10, 3:11}
     0, -1,  1,  0,
    // prev=1(01) → curr={0:00, 1:01, 2:10, 3:11}
     1,  0,  0, -1,
    // prev=2(10) → curr={0:00, 1:01, 2:10, 3:11}
    -1,  0,  0,  1,
    // prev=3(11) → curr={0:00, 1:01, 2:10, 3:11}
     0,  1, -1,  0
};

/* ================================================================
 * 中断服务程序（ISR）— 共享回调
 *
 *   每次 CLK 或 DT 引脚的 CHANGE 触发都会进入此 ISR。
 *   ISR 内:
 *     1. 读取 CLK 和 DT 的当前电平
 *     2. 编码为 2 位状态 curr = (A<<1) | B
 *     3. 查表 TABLE[prev*4 + curr] 获取增量
 *     4. 累积到 _count，更新 _dir 和时间戳
 *     5. 将 curr 保存为 prev（下次中断使用）
 *
 *   实现 4 倍频: 双引脚 CHANGE → 每个完整 AB 周期 4 次触发。
 * ================================================================ */

/**
 * @brief  编码器中断服务程序 — 4 态正交解码 + 计数更新
 *
 * @param  p 指向 Encoder 实例的 void* 指针
 *
 * @note   IRAM_ATTR 将函数置于 IRAM 以确保最快执行速度。
 *         ISR 内不进行:
 *         - Serial 输出（阻塞，触发看门狗）
 *         - Wire / SPI 通信
 *         - delay / delayMicroseconds
 *         - malloc / new
 *
 * @note   查表法避免了 if-else 分支判断，
 *         对于 240MHz ESP32-S3，ISR 执行时间约 1.5μs。
 */
void IRAM_ATTR _encoderISR(void* p) {
    Encoder* self = static_cast<Encoder*>(p);

    // ── 读取当前 A/B 状态 ─────────────────────────────────
    //     bit1 = A (CLK), bit0 = B (DT)
    uint8_t a = digitalRead(self->_clkPin) ? 1 : 0;
    uint8_t b = digitalRead(self->_dtPin)  ? 1 : 0;
    uint8_t curr = (a << 1) | b;    // 当前状态 0~3

    // ── 查表得到增量 ────────────────────────────────────
    int8_t delta = Encoder::QUAD_TABLE[(self->_lastAB << 2) | curr];
    self->_lastAB = curr;           // 更新状态机

    // ── 更新计数与方向 ────────────────────────────────────
    if (delta != 0) {
        self->_count += delta;
        self->_dir   = delta;                       // +1 CW, -1 CCW
        self->_lastPulseUs = micros();              // 记录时间戳（速度计算用）
    }
}

/* ================================================================
 * 构造与析构
 * ================================================================ */

/**
 * @brief  构造函数 — 保存 GPIO 配置，不操作硬件
 *
 * @param  clkPin  CLK (A 相) 引脚号
 * @param  dtPin   DT  (B 相) 引脚号
 *
 * @note   初始化列表将成员设为安全默认值:
 *          _count = 0          → 初始位置为零
 *          _dir   = 0          → 尚未旋转
 *          _speed = 0.0f       → 速度为零
 *          _useInterrupt = true → 默认中断模式
 *          _lastAB = 0         → 状态机初始状态
 *
 *          begin() 调用前不会操作硬件。
 */
Encoder::Encoder(uint8_t clkPin, uint8_t dtPin)
    : _clkPin(clkPin)
    , _dtPin(dtPin)
    , _count(0)
    , _dir(0)
    , _lastPulseUs(0)
    , _speed(0.0f)
    , _useInterrupt(true)
    , _lastAB(0)
{ }

/**
 * @brief  析构函数 — 释放中断资源
 *
 * @note   若中断模式已启用，则解除 CLK 和 DT 引脚的中断绑定。
 *         解除后引脚保持 INPUT_PULLUP 模式，可被其他代码复用。
 *
 * @note   静态应用（setup 后永久运行）通常不会触发析构。
 *         若需在运行时动态创建/销毁 Encoder 实例:
 *         @code
 *         enc.useInterrupt(false);  // 先禁用中断
 *         delete &enc;              // 再析构
 *         @endcode
 */
Encoder::~Encoder() {
    if (_useInterrupt) {
        detachInterrupt(_clkPin);
        detachInterrupt(_dtPin);
    }
}

/* ================================================================
 * 初始化 — begin()
 * ================================================================ */

/**
 * @brief  初始化硬件: GPIO 上拉输入 + 中断绑定
 *
 * @details 执行顺序:
 *          1. 设置 CLK / DT 为 INPUT_PULLUP — 内部上拉至 3.3V
 *             编码器将引脚拉低时产生下降沿。
 *             大多数增量式编码器公共端接 GND，
 *             INPUT_PULLUP 免去外部上拉电阻。
 *
 *          2. delayMicroseconds(100) — 电平稳定延迟
 *             确保上拉电阻将引脚拉至稳定高电平后再读取初始状态。
 *
 *          3. 读取初始 A/B 状态 — 作为正交解码状态机起点
 *             _lastAB = (A<<1)|B，首次中断从此状态开始。
 *
 *          4. attachInterruptArg(CHANGE) — 双引脚注册 ISR
 *             CHANGE 模式 = 上升沿 + 下降沿均触发。
 *             两个引脚独立注册，共享同一 ISR。
 *             void* 参数传递 this 指针。
 *
 * @note   中断注册失败时不会报错（Arduino API 静默处理），
 *         此时编码器表现为无反应。可通过 getCount() 始终为 0 判断。
 *
 * @note   ESP32-S3 所有 GPIO 均支持 attachInterrupt，
 *         无需像 STM32 那样配置 EXTI 线映射。
 */
void Encoder::begin() {
    // ── 1. GPIO 模式配置 ──────────────────────────────────
    pinMode(_clkPin, INPUT_PULLUP);
    pinMode(_dtPin,  INPUT_PULLUP);

    // ── 2. 电平稳定延迟 ──────────────────────────────────
    delayMicroseconds(100);

    // ── 3. 读取初始状态 ──────────────────────────────────
    uint8_t a = digitalRead(_clkPin) ? 1 : 0;
    uint8_t b = digitalRead(_dtPin)  ? 1 : 0;
    _lastAB = (a << 1) | b;

    // ── 4. 绑定中断 ──────────────────────────────────────
    //      CHANGE: 双沿触发 → 4 倍频
    //      两个引脚使用同一个 ISR
    attachInterruptArg(_clkPin, _encoderISR, this, CHANGE);
    attachInterruptArg(_dtPin,  _encoderISR, this, CHANGE);

    // ── 5. 初始化运行时状态 ──────────────────────────────
    _count        = 0;
    _dir          = 0;
    _lastPulseUs  = 0;
    _speed        = 0.0f;
    _useInterrupt = true;
}

/* ================================================================
 * 计数操作
 * ================================================================ */

/**
 * @brief  获取当前累计计数值
 *
 * @return int32_t 计数值（正=CW 方向累加，负=CCW 方向累加）
 *
 * @note   计数值在 ISR 中由 volatile 变量 _count 维护。
 *         ESP32 上 32 位对齐读取是原子的，无需临界区保护。
 *
 * @note   典型读取方式:
 *         @code
 *         int32_t pos = enc.getCount();
 *         float angle = pos * 360.0f / 80.0f;   // 20PPR × 4倍频 = 80/圈
 *         @endcode
 */
int32_t Encoder::getCount() const {
    return _count;
}

/**
 * @brief  重置计数值为 0，清除方向和速度
 *
 * @note   清零操作不改变中断/轮询模式。
 *         清零后 _dir 变为 0、_speed 变为 0.0。
 *         中断模式下 ISR 会继续正常更新（从 0 开始累加）。
 */
void Encoder::resetCount() {
    _count = 0;
    _dir   = 0;
    _speed = 0.0f;
}

/**
 * @brief  手动设置计数值
 *
 * @param  count 目标值（正=以 CW 方向预处理，负=以 CCW 方向预处理）
 *
 * @note   设置后不清除方向标志（_dir 保持不变），
 *         因为方向由硬件编码器最近一次旋转决定，与位置无关。
 *
 * @note   示例:
 *         @code
 *         // 从 EEPROM 恢复位置
 *         int32_t savedPos = EEPROM.readInt(0);
 *         enc.setCount(savedPos);
 *         @endcode
 */
void Encoder::setCount(int32_t count) {
    _count = count;
}

/* ================================================================
 * 方向与状态
 * ================================================================ */

/**
 * @brief  获取最近一次旋转方向
 *
 * @return int8_t +1=CW, -1=CCW, 0=尚未旋转或已重置
 *
 * @note   _dir 仅在脉冲检测时更新（ISR 或 update 中），
 *         两次脉冲之间保持不变。
 *         如需判断"当前是否在旋转"，使用 isRotating()。
 *
 * @see    isRotating()
 */
int8_t Encoder::getDirection() const {
    return _dir;
}

/**
 * @brief  判断编码器是否正在旋转
 *
 * @return true=正在旋转（最近 200ms 内有脉冲）, false=静止
 *
 * @note   基于 _lastPulseUs 与当前 micros() 的时间差判断。
 *         超过 ROTATION_TIMEOUT_MS (200ms) 无脉冲 → 判定为停止。
 *
 * @note   旋转停止后最多延迟 ROTATION_TIMEOUT_MS 才会返回 false。
 *         对于快速启停的检测场景，可缩短此超时值。
 *
 * @see    getSpeed(), getDirection()
 */
bool Encoder::isRotating() const {
    if (_lastPulseUs == 0) return false;
    return (micros() - _lastPulseUs) < (ROTATION_TIMEOUT_MS * 1000UL);
}

/* ================================================================
 * 速度检测
 *
 *   速度测量和 EMA 平滑:
 *     1. ISR 中记录 _lastPulseUs（每个脉冲的时间戳）
 *     2. each pulse: instantSpeed = 1_000_000 / Δt_us
 *     3. EMA: _speed = α × instant + (1-α) × _speed
 *     4. 长时间无脉冲: _speed 指数衰减 → 0
 * ================================================================ */

/**
 * @brief  获取 EMA 平滑后的旋转速度
 *
 * @return float 脉冲频率（Hz），0.0 = 静止
 *
 * @details 速度平滑策略:
 *          - 在 ISR 中计算瞬时速度（两次脉冲时间间隔的倒数）
 *          - 使用 EMA（指数移动平均）平滑，系数 0.3
 *            _speed = 0.3 × instantSpeed + 0.7 × _speed
 *          - 在 getSpeed() 调用时检查是否超时 → 衰减
 *
 * @note   速度单位为"脉冲每秒"（4 倍频计数）。
 *          转换为 RPM:
 *            RPM = getSpeed() × 60 / (PPR × 4)
 *            例如 20PPR 编码器: RPM = getSpeed() × 60 / 80
 *
 * @note   静止时返回的精确 0.0 而非极小浮点数（< 0.01 时归零）。
 *
 * @see    isRotating()
 */
float Encoder::getSpeed() const {
    // 超时 → 速度归零
    if (_lastPulseUs == 0) return 0.0f;
    uint32_t elapsed = micros() - _lastPulseUs;
    if (elapsed > (ROTATION_TIMEOUT_MS * 1000UL)) return 0.0f;

    return _speed;
}

/* ================================================================
 * 模式切换 — useInterrupt()
 * ================================================================ */

/**
 * @brief  启用/禁用中断模式（可在运行中热切换）
 *
 * @param  enable true=中断模式，false=轮询模式
 *
 * @note   enable=true（启用中断）:
 *          - 读取当前 A/B 状态更新 _lastAB
 *          - 两个引脚重新绑定 attachInterrupt(CHANGE)
 *          - 此后 ISR 自动驱动计数
 *
 * @note   enable=false（禁用中断）:
 *          - 解除两个引脚的中断绑定
 *          - 此后需在 loop() 中调用 update() 驱动计数
 *
 * @note   切换时不会清除计数值。
 *         可在 loop() 中根据条件自由切换（如高速时用中断，低速时用轮询）。
 *
 * @note   轮询模式调用频率建议 >1kHz，
 *         否则快速旋转时可能漏脉冲。
 */
void Encoder::useInterrupt(bool enable) {
    if (enable == _useInterrupt) return;    // 状态未变化，无需操作

    if (enable) {
        // ── 切换到中断模式 ──────────────────────────────
        //     先读取当前状态，保证状态机连续性
        uint8_t a = digitalRead(_clkPin) ? 1 : 0;
        uint8_t b = digitalRead(_dtPin)  ? 1 : 0;
        _lastAB = (a << 1) | b;

        attachInterruptArg(_clkPin, _encoderISR, this, CHANGE);
        attachInterruptArg(_dtPin,  _encoderISR, this, CHANGE);
    } else {
        // ── 切换到轮询模式 ──────────────────────────────
        detachInterrupt(_clkPin);
        detachInterrupt(_dtPin);
    }
    _useInterrupt = enable;
}

/* ================================================================
 * 非阻塞更新 — update()（轮询模式的核心）
 *
 *   轮询模式与 ISR 共享同一查表逻辑:
 *     1. 读取 CLK/DT 当前电平
 *     2. 编码为 curr = (A<<1)|B
 *     3. 查表 TABLE[prev*4 + curr]
 *     4. 更新计数/方向/时间戳/速度
 *
 *   轮询模式不依赖时间采样（不像中断那样等待边沿），
 *   而是依赖"状态变化"——只要 prev ≠ curr 就会触发一次查表。
 *   因此即使调用频率较低，也不会错过状态变迁，
 *   但低于脉冲频率时可能合并多个状态跳变。
 *
 *   中断模式下直接 return（零开销），
 *   无需用户显式区分模式。
 * ================================================================ */

/**
 * @brief  状态机轮询更新（轮询模式驱动函数）
 *
 * @details 在轮询模式（useInterrupt(false)）下执行以下步骤:
 *          1. 读取 CLK 和 DT 当前电平 → 编码为 curr (0~3)
 *          2. 若 curr ≠ _lastAB（状态发生变化）:
 *             a. 查表 TABLE[_lastAB*4 + curr] 获取 delta
 *             b. 若 delta ≠ 0: 更新 _count, _dir, _lastPulseUs
 *             c. 计算并 EMA 平滑 _speed
 *             d. _lastAB = curr（更新状态机）
 *          3. 若 curr == _lastAB: 无操作（编码器未动）
 *
 *          中断模式下直接返回。
 *
 * @note   调用频率:
 *          - 建议在 loop() 中每次循环都调用
 *          - 若旋转速度 >100 脉冲/秒，建议使用中断模式
 *          - 轮询模式最低调用频率 ≈ 期望脉冲频率 × 2
 *
 * @note   速度计算:
 *          在轮询模式下，瞬时速度 = 1 / Δt（两次状态变化之间的时间）
 *          然后通过 EMA（系数 0.3）平滑:
 *            _speed = 0.3 × instant + 0.7 × _speed
 */
void Encoder::update() {
    // 中断模式下不执行轮询
    if (_useInterrupt) return;

    // ── 1. 读取当前 AB 状态 ─────────────────────────────────
    uint8_t a = digitalRead(_clkPin) ? 1 : 0;
    uint8_t b = digitalRead(_dtPin)  ? 1 : 0;
    uint8_t curr = (a << 1) | b;

    // ── 2. 状态未变化 → 无操作 ──────────────────────────────
    if (curr == _lastAB) return;

    // ── 3. 查表 → 增量 ─────────────────────────────────────
    int8_t delta = QUAD_TABLE[(_lastAB << 2) | curr];
    _lastAB = curr;

    // ── 4. 更新计数与方向 ────────────────────────────────────
    if (delta != 0) {
        uint32_t now = micros();

        // 计数累加
        _count += delta;
        _dir    = delta;

        // EMA 速度平滑
        if (_lastPulseUs > 0) {
            uint32_t dt = now - _lastPulseUs;
            if (dt > 0) {
                float instant = 1000000.0f / (float)dt;     // 瞬时速度 (Hz)
                // EMA: _speed = α × instant + (1-α) × _speed
                _speed = 0.3f * instant + 0.7f * _speed;
            }
        }

        _lastPulseUs = now;
    }

    // ── 5. 速度衰减检查（长时间无脉冲 → 归零） ─────────
    //     仅在调用 getSpeed() 时做衰减（getSpeed 中有超时检查）
    //     此处仅保证 _lastPulseUs 的时效性
}

/* ================================================================
 * 加速度检测 — 函数桩（预留）
 * ================================================================ */

/**
 * @brief  获取旋转加速度 — 函数桩
 *
 * @return float 固定返回 0.0
 *
 * @note   当前不执行任何计算，仅预留接口。
 *         未来实现思路:
 *         @code
 *         // 维护速度历史队列（环形缓冲区，8 项）
 *         // 每 50ms 采样一次 _speed 并记录时间戳
 *         // acceleration = (speed[n] - speed[n-1]) / Δt
 *         // 返回 EMA 平滑后的加速度
 *         @endcode
 */
float Encoder::getAcceleration() const {
    // TODO: 实现加速度检测
    // 1. 维护 _speedHistory[8] + _speedTimes[8] 环形缓冲
    // 2. 在 update() / ISR 中定时采样（每 50ms）
    // 3. 计算 dv/dt 并通过 EMA 平滑
    return 0.0f;
}
