#pragma once

#include <functional>
#include <optional>

namespace pet::tickgov {

/// 闲置降档档位（R64，移植旧版 `pet/tick_governor.py`）：
/// T0 ACTIVE -> T1 IDLE_ANIM(42ms 电池) / T2 IDLE_STILL(250ms) / T3 OCCLUDED(1000ms)。
constexpr int kTierActive = 0;
constexpr int kTierIdleAnim = 1;
constexpr int kTierIdleStill = 2;
constexpr int kTierOccluded = 3;

constexpr int kIdleAnimIntervalMs = 42;
constexpr int kIdleStillIntervalMs = 250;
constexpr int kOccludedIntervalMs = 1000;

constexpr double kActiveHoldMs = 400.0;
constexpr double kDowngradeHoldMs = 800.0;
constexpr double kAnimatingWindowSec = 0.5;
constexpr double kPowerCacheTtlSec = 5.0;

/// 固定档位间隔（T0 除外，按屏幕刷新率动态计算）。
int tierIntervalMs(int tier);

/// 平台电源读数：Windows `GetSystemPowerStatus` 的 `ACLineStatus`
/// （0=电池 / 1=AC / 255=未知）；非 Windows 或查询失败返回 nullopt。
std::optional<int> readSystemAcLineStatus();

/// 旧版口径：`ACLineStatus != 0` 即 AC（未知/失败一律按 AC，绝不误降档）。
bool acLineStatusToAc(std::optional<int> acLineStatus);

/// 当前是否 AC 供电；POSIX / 未知读数 / 查询失败一律视为 AC。
bool readPowerStatus();

/// T0 间隔公式（旧版 V-6）：rr<75 或无读数 -> 16ms；否则按刷新率取整并封顶 16ms
/// （170Hz→6ms、90Hz→11ms、60Hz→16ms）。
int tickIntervalMs(double refreshRate);

/// 该档是否按满速（刷新率 + PreciseTimer）跑：T0 恒是；AC 下 T1 也是。
bool fullSpeedForTier(int tier, bool onAc);

/// 档位实际间隔：满速档走 tickIntervalMs(refreshRate)，其余走固定档位间隔。
int effectiveIntervalMs(int tier, double refreshRate, bool onAc);

/// 四档闲置降档状态机（旧版 `TickGovernor`）。升档立即、降档需连续静默
/// `kDowngradeHoldMs` 滞回；运动/输入尾巴 `kActiveHoldMs` 内保持 T0；
/// 电源状态懒查询并缓存 `kPowerCacheTtlSec`，查询异常按 AC。
class TickGovernor {
public:
    using Clock = std::function<double()>;
    using PowerProbe = std::function<bool()>;

    explicit TickGovernor(Clock clock = {}, PowerProbe powerProbe = {});

    int tier() const { return m_tier; }
    bool kineticTail() const;
    bool onAcPower();

    /// 记录一次运动/输入（位移、velocity 写入、鼠标事件）。
    void notifyKinetic();

    /// 评估并返回当前档位。
    /// anyMotion: 任一 sprite 在运动或交互非 normal；
    /// animating: 最近 kAnimatingWindowSec 内有动画帧到达；
    /// visible: overlay 可见。
    int evaluate(bool anyMotion, bool animating, bool visible);

private:
    Clock m_clock;
    PowerProbe m_powerProbe;
    int m_tier = kTierActive;
    std::optional<double> m_lastKinetic;
    std::optional<double> m_quietSince;
    std::optional<bool> m_ac;
    std::optional<double> m_acCheckedAt;
};

}  // namespace pet::tickgov
