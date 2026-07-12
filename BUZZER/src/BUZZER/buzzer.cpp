/**
 * @file    buzzer.cpp
 * @brief   有源蜂鸣器控制封装实现
 *
 * @details 基于 ESP32-S3 LEDC 硬件 PWM 外设，实现有源蜂鸣器的:
 *          - 数字开关控制（on / off / toggle / write）
 *          - 无极音量调节（setVolume 0%~100%，PWM 占空比控制）
 *          - 非阻塞间歇蜂鸣（beep + update，基于 millis() 状态机）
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
 *             ESP32-S3 有 8 个高速通道，最多同时驱动 8 个 Buzzer 实例。
 *
 *          3. 音量 = PWM 占空比:
 *             有源蜂鸣器通过 PWM 占空比控制音量。
 *             duty 越大 → 蜂鸣器振膜振幅越大 → 声音越响。
 *             volume 1% → duty≈2.5, volume 100% → duty=255。
 *             频率固定 2000Hz（有源蜂鸣器自带振荡 ~2~4kHz）。
 *
 *          4. 有效电平抽象:
 *             通过 _activeHigh 标志在 _applyPwm() 中统一处理极性反转，
 *             上层逻辑（on/off/setVolume/beep）只需关心音量百分比，
 *             无需感知底层电平极性。
 *
 *          5. 模式状态机:
 *             Mode 枚举 + update() 轮询，实现非阻塞蜂鸣。
 *             手动函数调用时通过 _exitAutoMode() 切回 NORMAL，
 *             避免手动操作与自动模式互相覆盖。
 *
 *          ── 极性映射表 ──────────────────────────────────
 *
 *          | 接线方式  | I/O→GPIO4, VCC→3.3V, GND→GND                         |
 *          |----------|-------------------------------------------------------|
 *          | 有效电平  | 低有效 (LOW=发声): GPIO输出LOW时蜂鸣器两端有压差导通发声 |
 *          | duty公式  | 255 - volume×255/100 (占空比越小=发声时间越久=越响)     |
 */

#include "buzzer.h"

/* ================================================================
 * 静态成员初始化
 * ================================================================ */

// 从 LEDC 通道 0 开始分配。
// ESP32-S3 有 8 个高速通道（CH0~CH7），每实例占用一个。
int8_t Buzzer::_nextChannel = 0;

/* ================================================================
 * 构造与析构
 * ================================================================ */

/**
 * @brief  构造函数 — 保存用户配置，不操作硬件
 *
 * @param  pin        GPIO 引脚号，由调用方指定
 * @param  activeHigh 有效电平极性
 *                    false = 低有效 (I/O→GPIO, VCC→3.3V, GND→GND, 默认)
 *                    true  = 高有效 (VCC→GPIO, GND→GND)
 *
 * @note   初始化列表将以下成员设为安全的默认值:
 *          _state      = false  → read() 返回"静音"
 *          _volume     = 50     → 默认 50% 音量
 *          _mode       = NORMAL → 默认手动控制
 *          _ledcChannel = -1    → 标记未初始化（begin() 前不操作硬件）
 */
Buzzer::Buzzer(uint8_t pin, bool activeHigh)
    : _pin(pin)
    , _activeHigh(activeHigh)
    , _ledcChannel(-1)              // -1: 尚未初始化，_applyPwm() 检查此值跳过硬件操作
    , _state(false)                 // 默认静音
    , _volume(VOLUME_DEFAULT)       // 默认 50% 音量
    , _mode(NORMAL)                 // 手动控制模式
    , _beepOnTime(0)                // 蜂鸣参数未设置
    , _beepOffTime(0)
    , _beepLastToggle(0)
    , _beepInOnPhase(false)
{ }

/**
 * @brief  析构函数 — 当前不做通道回收
 *
 * @note   实现考量:
 *          如果析构时回收 LEDC 通道（调用 ledcDetachPin），
 *          通道号可能被后续创建的 Buzzer 实例复用。
 *          但这需要维护一个"空闲通道池"或引用计数，
 *          对于固定数量的蜂鸣器项目而言过度设计。
 *
 *          如需在运行时动态销毁 Buzzer 实例并确保 GPIO 释放:
 *          @code
 *          ledcDetachPin(buzzer._pin);   // 解除 GPIO 绑定
 *          pinMode(buzzer._pin, INPUT);  // 恢复为输入（高阻态）
 *          @endcode
 */
Buzzer::~Buzzer() {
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
 *          - 频率 2000Hz: 有源蜂鸣器内部振荡电路通常在 2~4kHz，
 *            PWM 频率与之匹配可获得稳定响亮的发声效果
 *          - 分辨率 8bit: 对应 0~255 占空比，与 setVolume(1~100) 通过乘法映射
 *
 * @note   ledcAttachPin() 的副作用:
 *          一旦 GPIO 绑定到 LEDC 通道，该引脚的输出将完全由 LEDC 控制器接管。
 *          此后对此引脚调用 digitalWrite() 将无效或行为未定义。
 *          所有控制必须通过 ledcWrite() 进行，这也是本类全 PWM 驱动的原因。
 *
 * @note   初始输出:
 *          _state=false, _volume=50 → duty=0 → 蜂鸣器静音
 *          确保上电瞬间蜂鸣器不会意外鸣叫。
 */
void Buzzer::begin() {
    if (_nextChannel >= 8) {
        // 8 个 LEDC 高速通道已全部占用，后续实例无法工作
        return;
    }
    _ledcChannel = _nextChannel++;      // 分配通道后自增，为下一个实例做准备

    /*
     * ledcSetup(channel, freq, resolution):
     *   将指定通道配置为 2000Hz / 8bit PWM 输出。
     *   同频同分辨率的多个通道会自动合并到同一硬件定时器（ESP32-S3 有 4 个定时器）。
     */
    ledcSetup(_ledcChannel, LEDC_FREQ, LEDC_RES);

    /*
     * ledcAttachPin(pin, channel):
     *   将 GPIO 引脚连接到指定 LEDC 通道的输出。
     *   此后该 GPIO 的输出 = LEDC 通道的 PWM 波形。
     */
    ledcAttachPin(_pin, _ledcChannel);

    // 输出初始状态: 蜂鸣器静音
    _state  = false;
    _volume = VOLUME_DEFAULT;
    _mode   = NORMAL;
    _applyPwm();
}

/* ================================================================
 * 基础功能 — 数字开关
 *
 *   设计说明:
 *     所有手动控制函数（on/off/toggle/write/setVolume）
 *     在修改状态前都调用 _exitAutoMode()，确保:
 *       1. 蜂鸣模式下用户可随时手动接管
 *       2. 手动设定后不会被 update() 覆盖
 *       3. 无需用户记忆"先停止蜂鸣再调音量"的操作顺序
 * ================================================================ */

/**
 * @brief  蜂鸣器开始鸣叫 — 以当前音量发声
 *
 * @note   调用链: on() → _exitAutoMode() → _state=true → _applyPwm() → LEDC
 */
void Buzzer::on() {
    _exitAutoMode();        // 若在蜂鸣/旋律中 → 退出
    _state = true;
    _applyPwm();
}

/**
 * @brief  蜂鸣器停止鸣叫 — 完全静音
 *
 * @note   调用链: off() → _exitAutoMode() → _state=false → _applyPwm() → LEDC
 */
void Buzzer::off() {
    _exitAutoMode();        // 若在蜂鸣/旋律中 → 退出
    _state = false;
    _applyPwm();
}

/**
 * @brief  翻转鸣叫状态
 *
 * @note   翻转逻辑基于 _state（软件标志）而非 GPIO 电平。
 *          翻转后音量保持当前 _volume 设定值不变。
 */
void Buzzer::toggle() {
    _exitAutoMode();
    if (_state) {
        off();
    } else {
        on();
    }
}

/**
 * @brief  直接设置鸣叫状态
 *
 * @param  state true=鸣叫, false=静音
 *
 * @note   write() 是 on()/off() 的参数化版本，
 *          更适合在需要传入 bool 变量的场景使用。
 */
void Buzzer::write(bool state) {
    if (state) {
        on();
    } else {
        off();
    }
}

/**
 * @brief  查询当前鸣叫状态
 *
 * @return true=鸣叫中(_state=true), false=静音(_state=false)
 *
 * @note   返回软件变量 _state，不是 GPIO 电平。
 *          此设计的优点:
 *          - 无需 digitalRead()（节省一次 GPIO 读取）
 *          - 不受 GPIO 外部拉低/干扰影响
 *          - 在蜂鸣模式下反映当前阶段的真实状态
 */
bool Buzzer::read() const {
    return _state;
}

/* ================================================================
 * 音量控制 — 百分比音量 0%~100%
 *
 *   设计说明:
 *     音量调节通过改变 PWM 占空比实现。
 *     音量 0% → 完全静音（不改变 _state，但 _applyPwm 输出无效电平）
 *     音量 1% → 极小音量
 *     音量 50%→ duty=127  → 中等音量
 *     音量 100%→duty=255 → 最大音量
 *
 *     有源蜂鸣器音量与占空比近似线性关系（非精确），
 *     如需精确 SPL 控制需外接 D 类功放 + 分贝计校准。
 * ================================================================ */

/**
 * @brief  设置蜂鸣器音量（百分比 0~100）
 *
 * @param  percent 目标音量百分比
 *                 - 参数自动钳位到 [0, VOLUME_MAX=100]
 *                 - 传入 >100 处理为 100
 *
 * @note   调用后将退出蜂鸣/旋律模式。
 *         音量修改在 _applyPwm() 中立即生效，
 *         若当前 _state=true（鸣叫中），音量变化可直接听到。
 *
 * @note   人耳对音量感知是对数关系:
 *          volume=50 物理上是 50% 占空比，
 *          但人耳感知的音量变化并非线性减半。
 *          如需感知线性音量，可在调用前做对数校正:
 *          @code
 *          // 对数音量校正示例（人耳感知更线性）
 *          float perceived = perceptualPercent / 100.0f;
 *          uint8_t pwm = (uint8_t)(pow(10, perceived * 2) / 100 * 255);
 *          buzzer.setVolume(map(pwm, 0, 255, 1, 100));
 *          @endcode
 */
void Buzzer::setVolume(uint8_t percent) {
    _exitAutoMode();                    // 退出蜂鸣/旋律

    // 钳位到 [0, 100]
    if (percent > VOLUME_MAX) {
        _volume = VOLUME_MAX;
    } else {
        _volume = percent;
    }

    // 若当前正在鸣叫，立即更新硬件音量
    //   volume=0 时 rawDuty=0 → 低有效时 duty=255 → 蜂鸣器无声
    if (_state) {
        _applyPwm();
    }
}

/**
 * @brief  查询当前音量设定值
 *
 * @return 1~100 百分比值
 *
 * @note   返回值来源:
 *          - 手动模式: 最后一次 setVolume/volumeUp/volumeDown 的设定值
 *          - 蜂鸣模式: 蜂鸣期间保持不变（除非手动调整）
 *          无论哪种模式，返回值都是当前设定的音量百分比。
 */
uint8_t Buzzer::getVolume() const {
    return _volume;
}

/**
 * @brief  音量 +1%（上限 100%）
 *
 * @note   - 调用后将退出蜂鸣/旋律模式
 *         - 到达 100% 后不再增加（无回绕至 1%）
 *         - 适用于按键增加音量场景
 *
 * @see    volumeDown(), setVolume()
 */
void Buzzer::volumeUp() {
    _exitAutoMode();
    if (_volume < VOLUME_MAX) {
        _volume++;
        if (_state) {
            _applyPwm();
        }
    }
}

/**
 * @brief  音量 -1%（下限 0%）
 *
 * @note   - 调用后将退出蜂鸣/旋律模式
 *         - 到达 0% 后不再减少（无回绕至 100%）
 *         - 0% = 完全静音（蜂鸣器不发声）
 *         - 适用于按键减少音量场景
 *
 * @see    volumeUp(), setVolume()
 */
void Buzzer::volumeDown() {
    _exitAutoMode();
    if (_volume > 0) {
        _volume--;
        if (_state) {
            _applyPwm();        // volume=0 时 rawDuty=0 → 蜂鸣器无声
        }
    }
}

/* ================================================================
 * 非阻塞蜂鸣 — 间歇鸣叫
 *
 *   设计说明:
 *     间歇蜂鸣（如报警声 "滴—滴—滴"）是最常用的蜂鸣器动态效果。
 *     实现采用"参数设置 + 状态机轮询"的经典模式:
 *       1. beep()    — 设置 onTime/offTime，进入 BEEP 模式
 *       2. update()  — 每帧检查时间并翻转 _state
 *
 *     选择间歇式而非连续蜂鸣的理由:
 *       间歇蜂鸣比连续蜂鸣更引人注意（报警效果更好），
 *       且功耗更低（占空比降低 50% 以上）。
 *
 *     非阻塞是必须的:
 *       阻塞式蜂鸣（for + delay）会导致按键扫描、OLED 刷新等
 *       功能完全停止响应。
 *       基于 millis() 的非阻塞实现允许多个外设同时工作。
 * ================================================================ */

/**
 * @brief  启动非阻塞间歇蜂鸣
 *
 * @param  onTime   鸣叫时长 ms（蜂鸣器发声的持续时间）
 * @param  offTime  静音时长 ms（蜂鸣器停止的持续时间），默认 0
 *                  0 = 持续鸣叫不停止
 *
 * @note   onTime=0 的语义:
 *          传入 onTime=0 视为"停止蜂鸣"。
 *          内部处理: _exitAutoMode() → off() → 回到手动控制、蜂鸣器静音。
 *
 * @note   _beepLastToggle:
 *          记录上一次状态翻转的时刻（millis()）。
 *          update() 据此判断是否到达翻转时机。
 *
 * @note   初始阶段:
 *          进入 BEEP 模式时立即开始鸣叫（_beepInOnPhase=true），
 *          让用户第一时间听到反馈。
 */
void Buzzer::beep(uint32_t onTime, uint32_t offTime) {
    if (onTime == 0) {
        // 停止蜂鸣: 退出自动模式并静音
        _exitAutoMode();
        off();
        return;
    }

    _mode            = BEEP;
    _beepOnTime      = onTime;
    _beepOffTime     = offTime;
    _beepLastToggle  = millis();
    _beepInOnPhase   = true;      // 立即开始鸣叫阶段

    // 若 offTime==0 → 持续鸣叫
    if (offTime == 0) {
        _state = true;
    } else {
        _state = true;            // 鸣叫阶段，开始发声
    }
    _applyPwm();
}

/* ================================================================
 * 非阻塞旋律播放 — 函数桩（预留）
 * ================================================================ */

/**
 * @brief  启动非阻塞旋律播放（当前为函数桩）
 *
 * @param  notes   音符数组指针（待定义格式）
 * @param  length  数组长度
 *
 * @note   当前为函数桩，实现后需在 update() 的 MELODY 分支添加对应逻辑。
 *         设计考量:
 *         旋律播放需要定义音符频率（如 C4=262Hz, D4=294Hz 等），
 *         以及每个音符的时值（全音符/二分音符/四分音符等）。
 *         有源蜂鸣器只能控制开关，频率由内部振荡电路决定，
 *         因此旋律功能实际上是通过快速开关模拟不同音高，
 *         效果不如无源蜂鸣器，但仍可播放简单旋律。
 */
void Buzzer::playMelody(const uint16_t* notes, uint8_t length) {
    (void)notes;
    (void)length;
}

/* ================================================================
 * 状态机 — update()
 *
 *   设计说明:
 *     update() 是所有自动模式（BEEP、MELODY）的驱动核心。
 *     必须在 loop() 中每次循环都调用，调用频率 = 状态检查刷新率。
 *
 *     为什么不在定时器中断中更新:
 *       LEDC PWM 本身由硬件定时器驱动，不需要软件中断。
 *       在 loop() 中更新的优点:
 *       - 简单可控，不会与 Arduino 其他中断冲突
 *       - 调用频率由用户代码控制，可随时暂停（不调用 update()）
 *       - 多个 Buzzer 实例的 update() 可在同一帧内顺序执行
 * ================================================================ */

/**
 * @brief  状态机主循环 — 根据 _mode 执行对应逻辑
 *
 * @note   BEEP 分支逻辑:
 *         1. 计算 elapsed = now - lastToggle
 *         2. 若在鸣叫阶段且 elapsed >= onTime → 切换到静音阶段
 *         3. 若在静音阶段且 elapsed >= offTime → 切换回鸣叫阶段
 *         4. 若 offTime == 0 → 持续鸣叫，不翻转
 *
 * @note   初始状态:
 *         进入 BEEP 时 _beepInOnPhase=true, _state=true。
 *         首次 update() 若 onTime 已过，立即切到静音阶段。
 */
void Buzzer::update() {
    switch (_mode) {

    case BEEP: {
        // 若 offTime==0，持续鸣叫，不需翻转
        if (_beepOffTime == 0) break;

        uint32_t now     = millis();
        uint32_t elapsed = now - _beepLastToggle;

        if (_beepInOnPhase) {
            // ── 鸣叫阶段: 等待 onTime 到期 ──────────────────
            if (elapsed >= _beepOnTime) {
                _beepInOnPhase = false;
                _state         = false;      // 切换到静音
                _beepLastToggle = now;
                _applyPwm();
            }
        } else {
            // ── 静音阶段: 等待 offTime 到期 ──────────────────
            if (elapsed >= _beepOffTime) {
                _beepInOnPhase  = true;
                _state          = true;      // 切换回鸣叫
                _beepLastToggle = now;
                _applyPwm();
            }
        }
        break;
    }

    case MELODY:
        /*
         * TODO: MELODY 状态机（预留）
         *
         * 实现思路:
         *   if (_noteIndex < _notesLen) {
         *       uint32_t elapsed = millis() - _noteStartTime;
         *       if (elapsed >= _notes[_noteIndex].duration) {
         *           _noteIndex++;
         *           if (_noteIndex < _notesLen) {
         *               _noteStartTime = millis();
         *               // 设置新频率并鸣叫
         *               ledcWriteTone(_ledcChannel, _notes[_noteIndex].frequency);
         *           } else {
         *               _exitAutoMode();
         *               off();
         *           }
         *       }
         *   }
         *
         * 注意: 有源蜂鸣器频率固定，旋律功能受限。
         */
        break;

    case NORMAL:
    default:
        // 手动控制模式: 不做任何自动操作
        // 音量/状态由 on/off/setVolume 直接控制
        break;
    }
}

/* ================================================================
 * 私有方法
 * ================================================================ */

/**
 * @brief  将软件状态同步到 LEDC 硬件寄存器
 *
 * @details 这是本类中**唯一直接操作硬件的函数**。
 *          所有音量/状态修改（on/off/setVolume/beep/update）
 *          最终都通过此函数写入 LEDC 硬件。
 *
 *          占空比计算规则:
 *          ┌─────────────┬──────────────────────┬───────────────────────────┐
 *          │ _activeHigh │ _state=false (静音)    │ _state=true (鸣叫)          │
 *          ├─────────────┼──────────────────────┼───────────────────────────┤
 *          │ false(默认)  │ duty=255 (全高,关)    │ duty=255-vol×255/100     │
 *          │ true        │ duty=0 (全低,关)      │ duty=vol×255/100         │
 *          └─────────────┴──────────────────────┴───────────────────────────┘
 *
 *          当 _state=false 时，输出"无效电平"（低有效时输出 HIGH，高有效时输出 LOW），
 *          蜂鸣器两端无压差，完全不发声。
 *          当 _state=true 时，duty 由 _volume 和 _activeHigh 共同决定：
 *            volume=100 → 有效电平占比最大 → 最响
 *            volume=0   → 有效电平占比为0 → 无声（等效于 off，但不改变 _state）
 *
 * @note   _ledcChannel < 0 的保护:
 *          若 begin() 未调用或通道分配失败，_ledcChannel 保持 -1。
 *          _applyPwm() 检测到此状态后直接返回，避免操作无效硬件。
 *
 * @note   整数除法:
 *          (_volume * 255) / 100 采用整数运算。
 *          volume=0   → rawDuty=0 → 静音
 *          volume=1   → rawDuty=2   (约 0.8%)
 *          volume=50  → rawDuty=127 (约 49.8%)
 *          volume=100 → rawDuty=255 (100%)
 *          精度误差 <1 个 duty 单位（<0.4%），对音量控制无实际影响。
 */
void Buzzer::_applyPwm() {
    if (_ledcChannel < 0) return;   // 未初始化，跳过硬件操作

    uint8_t duty;

    if (!_state) {
        // 静音状态: 输出"关闭电平"
        //   低有效 → duty=255 (全高，蜂鸣器两端无压差，不发声)
        //   高有效 → duty=0   (全低，蜂鸣器两端无压差，不发声)
        duty = _activeHigh ? 0 : 255;
    } else {
        // 鸣叫状态: 根据当前音量计算"有效电平"占空比
        //   volume=0   → no active time  → silent
        //   volume=100 → max active time → loudest
        //
        // rawDuty = 有效电平占空比（volume 越大 → rawDuty 越大）
        //   高有效: duty = rawDuty           (rawDuty 越大 → HIGH 占比越高 → 越响)
        //   低有效: duty = 255 - rawDuty     (rawDuty 越大 → LOW占比越高 → 越响)
        uint8_t rawDuty = (uint8_t)(((uint16_t)_volume * 255) / 100);
        if (_activeHigh) {
            duty = rawDuty;
        } else {
            duty = 255 - rawDuty;
        }
    }

    ledcWrite(_ledcChannel, duty);
}

/**
 * @brief  退出自动模式（BEEP / MELODY），回到 NORMAL
 *
 * @details 被 on() / off() / toggle() / write() / setVolume()
 *          / volumeUp() / volumeDown() 调用。
 *          设计为幂等操作:
 *          - 若当前已在 NORMAL → 不执行任何操作
 *          - 若当前在 BEEP/MELODY → 切换为 NORMAL
 *
 *          不清理蜂鸣参数（_beepOnTime 等）的原因:
 *          保留参数方便调试时查询"之前设置的蜂鸣速度是多少"。
 *          如需彻底清理，调用 beep(0, 0) 即可。
 *
 * @note   仅修改 _mode 标志，不操作硬件。
 *         硬件更新由调用方在 _exitAutoMode() 后执行。
 */
void Buzzer::_exitAutoMode() {
    if (_mode != NORMAL) {
        _mode = NORMAL;
    }
}
