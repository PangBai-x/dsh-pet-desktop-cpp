#pragma once

#include <QString>
#include <QStringList>

#include <functional>

namespace pet::predictive {

/// 动画池名称快照（预测与现场掷骰共用；旧版 `window.PetWindow._roll_next` 口径）。
struct Pools {
    QStringList idles;
    QStringList turns;
    QStringList acts;
    QStringList moves;
};

/// 排除 exclude 后均匀采样，池空回退原池（旧版 `predictive_prewarm.pick_from_pool`）。
/// 可选注入 bounded/random 供测试固定随机流；默认走 QRandomGenerator。
QString pickFromPool(const QStringList &pool, const QString &exclude = QString(),
                     const std::function<int(int)> &bounded = {});

/// 按 30% 待机 / 10% 转向 / 40% 动作 / 20% 移动返回下一动画候选名（纯函数）。
/// idle/turn 分支对应池为空时回退动作池；move 分支不应用 exclude（与移动选择一致）；
/// 移动池空回退动作池；全部为空返回空串。
QString rollNext(const Pools &pools, const QString &exclude = QString(),
                 const std::function<double()> &random = {},
                 const std::function<int(int)> &bounded = {});

/// 单槽预测控制器（R60，移植旧版 `pet/predictive_prewarm.py::PredictivePrewarm`）：
/// - 帧驱动提前掷骰（按 decode_throttle_divisor 修正墙钟剩余；
///   `wall_remaining = (frames - 1 - n) / (fps / divisor)`）；
/// - 掷骰产物一律照存（含 idle/turn），`should_predict` 只闸预热不闸预测；
/// - 消费规则只有一条：context_anim 一致且代次未变；exclude 撞名作废，
///   但 move 产物豁免（移动池掷骰本就不排 exclude）；
/// - beginAnim 换代但不清记录；clear 仅用于隐藏/切角色/关闭。
class PredictivePrewarm {
public:
    using RollFn = std::function<QString(const QString &exclude)>;
    using WarmFn = std::function<void(const QString &name)>;
    using ShouldPredictFn = std::function<bool(const QString &name)>;

    PredictivePrewarm(RollFn roll, WarmFn warm, ShouldPredictFn shouldPredict);

    void beginAnim(const QString &name);
    void clear();

    bool onFrame(const QString &name, int n, int frames, double fps, int divisor,
                 double leadSec, const QString &exclude = QString());
    QString consume(const QString &contextAnim, const QString &exclude, bool gapActive,
                    const QStringList &moves = QStringList());

    bool hasPrediction() const { return m_hasPrediction; }
    QString predictedName() const { return m_hasPrediction ? m_predictionName : QString(); }
    qint64 generation() const { return m_gen; }

    int made() const { return m_made; }
    int hit() const { return m_hit; }
    int missInvalid() const { return m_missInvalid; }

private:
    RollFn m_roll;
    WarmFn m_warm;
    ShouldPredictFn m_shouldPredict;
    QString m_predictionName;
    QString m_contextAnim;
    qint64 m_predictionGen = 0;
    bool m_hasPrediction = false;
    qint64 m_gen = 0;
    int m_made = 0;
    int m_hit = 0;
    int m_missInvalid = 0;
};

}  // namespace pet::predictive
