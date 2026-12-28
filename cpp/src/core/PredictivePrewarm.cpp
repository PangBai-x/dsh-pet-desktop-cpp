#include "core/PredictivePrewarm.h"

#include "core/Movement.h"
#include "core/PerfStats.h"

#include <QRandomGenerator>

#include <cmath>

namespace pet::predictive {

namespace {

int defaultBounded(int upper) {
    if (upper <= 0)
        return 0;
    return QRandomGenerator::global()->bounded(upper);
}

double defaultRandom() {
    return QRandomGenerator::global()->generateDouble();
}

}  // namespace

QString pickFromPool(const QStringList &pool, const QString &exclude,
                     const std::function<int(int)> &bounded) {
    QStringList entries;
    entries.reserve(pool.size());
    for (const QString &name : pool) {
        if (name != exclude)
            entries.append(name);
    }
    if (entries.isEmpty())
        entries = pool;
    if (entries.isEmpty())
        return QString();
    const int index = (bounded ? bounded : defaultBounded)(static_cast<int>(entries.size()));
    if (index < 0 || index >= entries.size())
        return entries.first();
    return entries.at(index);
}

QString rollNext(const Pools &pools, const QString &exclude,
                 const std::function<double()> &random,
                 const std::function<int(int)> &bounded) {
    const double roll = (random ? random : defaultRandom)();
    if (roll < movement::kProbIdle) {
        return !pools.idles.isEmpty() ? pickFromPool(pools.idles, exclude, bounded)
                                      : pickFromPool(pools.acts, exclude, bounded);
    }
    if (roll < movement::kProbTurn) {
        return !pools.turns.isEmpty() ? pickFromPool(pools.turns, exclude, bounded)
                                      : pickFromPool(pools.acts, exclude, bounded);
    }
    if (roll < movement::kProbAction)
        return pickFromPool(pools.acts, exclude, bounded);
    return !pools.moves.isEmpty() ? pickFromPool(pools.moves, QString(), bounded)
                                  : pickFromPool(pools.acts, exclude, bounded);
}

PredictivePrewarm::PredictivePrewarm(RollFn roll, WarmFn warm,
                                     ShouldPredictFn shouldPredict)
    : m_roll(std::move(roll)),
      m_warm(std::move(warm)),
      m_shouldPredict(std::move(shouldPredict)) {}

void PredictivePrewarm::beginAnim(const QString &name) {
    Q_UNUSED(name);
    ++m_gen;
}

void PredictivePrewarm::clear() {
    m_hasPrediction = false;
    m_predictionName.clear();
    m_contextAnim.clear();
    m_predictionGen = 0;
}

bool PredictivePrewarm::onFrame(const QString &name, int n, int frames, double fps,
                                int divisor, double leadSec, const QString &exclude) {
    if (m_hasPrediction && m_predictionGen == m_gen)
        return false;  // 本代次已预测
    if (fps <= 0.0 || frames <= 0 || n < 0)
        return false;  // 帧数/帧率未知：照旧现场掷骰
    divisor = qMax(1, divisor);
    const double effective = fps / divisor;
    if (effective <= 0.0 || !std::isfinite(effective))
        return false;
    const double wallRemaining = (frames - 1 - n) / effective;
    if (wallRemaining > leadSec)
        return false;
    const QString predicted = m_roll ? m_roll(exclude) : QString();
    if (predicted.isEmpty())
        return false;
    m_predictionName = predicted;
    m_contextAnim = name;
    m_predictionGen = m_gen;
    m_hasPrediction = true;
    if (m_shouldPredict && m_shouldPredict(predicted) && m_warm) {
        // 预热失败不致命，后续播放按需同步解码（最坏退化现状）。
        m_warm(predicted);
    }
    ++m_made;
    if (perfstats::enabled())
        perfstats::note(QStringLiteral("predict.made"));
    return true;
}

QString PredictivePrewarm::consume(const QString &contextAnim, const QString &exclude,
                                   bool gapActive, const QStringList &moves) {
    Q_UNUSED(gapActive);
    if (!m_hasPrediction)
        return QString();
    const QString name = m_predictionName;
    const QString context = m_contextAnim;
    const qint64 gen = m_predictionGen;
    m_hasPrediction = false;
    m_predictionName.clear();
    m_contextAnim.clear();
    m_predictionGen = 0;
    const bool valid = context == contextAnim && gen == m_gen
                       && (name != exclude || moves.contains(name));
    if (!valid) {
        ++m_missInvalid;
        if (perfstats::enabled())
            perfstats::note(QStringLiteral("predict.miss_invalid"));
        return QString();
    }
    ++m_hit;
    if (perfstats::enabled())
        perfstats::note(QStringLiteral("predict.hit"));
    return name;
}

}  // namespace pet::predictive
