#include "core/TickGovernor.h"

#include <QtGlobal>

#include <chrono>
#include <cmath>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace pet::tickgov {

namespace {

double steadyNow() {
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}

}  // namespace

int tierIntervalMs(int tier) {
    switch (tier) {
    case kTierIdleAnim:
        return kIdleAnimIntervalMs;
    case kTierIdleStill:
        return kIdleStillIntervalMs;
    case kTierOccluded:
        return kOccludedIntervalMs;
    default:
        return 0;
    }
}

std::optional<int> readSystemAcLineStatus() {
#ifdef Q_OS_WIN
    SYSTEM_POWER_STATUS status{};
    if (!GetSystemPowerStatus(&status))
        return std::nullopt;
    return static_cast<int>(status.ACLineStatus);
#else
    return std::nullopt;
#endif
}

bool acLineStatusToAc(std::optional<int> acLineStatus) {
    return acLineStatus.value_or(1) != 0;
}

bool readPowerStatus() {
    return acLineStatusToAc(readSystemAcLineStatus());
}

int tickIntervalMs(double refreshRate) {
    if (!(refreshRate >= 75.0) || !std::isfinite(refreshRate))
        return 16;
    const int rounded = static_cast<int>(std::nearbyint(1000.0 / refreshRate));
    return qBound(1, rounded, 16);
}

bool fullSpeedForTier(int tier, bool onAc) {
    if (tier == kTierActive)
        return true;
    return tier == kTierIdleAnim && onAc;
}

int effectiveIntervalMs(int tier, double refreshRate, bool onAc) {
    if (fullSpeedForTier(tier, onAc))
        return tickIntervalMs(refreshRate);
    return tierIntervalMs(tier);
}

TickGovernor::TickGovernor(Clock clock, PowerProbe powerProbe)
    : m_clock(clock ? std::move(clock) : Clock(steadyNow)),
      m_powerProbe(powerProbe ? std::move(powerProbe) : PowerProbe(readPowerStatus)) {}

bool TickGovernor::kineticTail() const {
    if (!m_lastKinetic.has_value())
        return false;
    return (m_clock() - *m_lastKinetic) * 1000.0 < kActiveHoldMs;
}

bool TickGovernor::onAcPower() {
    const double now = m_clock();
    if (!m_ac.has_value() || !m_acCheckedAt.has_value()
        || (now - *m_acCheckedAt) >= kPowerCacheTtlSec) {
        bool ac = true;
        try {
            ac = static_cast<bool>(m_powerProbe());
        } catch (...) {
            ac = true;  // 探针异常按 AC：升档只花 CPU，误降档才是可见流畅度损失
        }
        m_ac = ac;
        m_acCheckedAt = now;
    }
    return *m_ac;
}

void TickGovernor::notifyKinetic() {
    m_lastKinetic = m_clock();
}

int TickGovernor::evaluate(bool anyMotion, bool animating, bool visible) {
    const double now = m_clock();
    const bool recentKinetic = m_lastKinetic.has_value()
                               && (now - *m_lastKinetic) * 1000.0 < kActiveHoldMs;
    int desired = kTierIdleStill;
    if (anyMotion || recentKinetic)
        desired = kTierActive;
    else if (!visible)
        desired = kTierOccluded;
    else if (animating)
        desired = kTierIdleAnim;
    else
        desired = kTierIdleStill;

    if (desired <= m_tier) {
        // 升档（或平档）：立即生效，静默计时作废。
        m_tier = desired;
        m_quietSince.reset();
    } else {
        // 降档（含遮挡）：要求条件连续成立 kDowngradeHoldMs 滞回。
        if (!m_quietSince.has_value()) {
            m_quietSince = now;
        } else if ((now - *m_quietSince) * 1000.0 >= kDowngradeHoldMs) {
            m_tier = desired;
            m_quietSince.reset();
        }
    }
    return m_tier;
}

}  // namespace pet::tickgov
