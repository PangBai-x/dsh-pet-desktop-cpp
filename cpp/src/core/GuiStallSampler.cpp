#include "core/GuiStallSampler.h"

#include <QDebug>
#include <QtGlobal>
#include <QMetaObject>
#include <QMutex>
#include <QMutexLocker>
#include <QObject>

#include <algorithm>
#include <cstdlib>
#include <chrono>
#include <cmath>
#include <memory>

namespace pet::guistall {

namespace {

struct ActivityState {
    QMutex mutex;
    QString activity = QStringLiteral("event-loop");
};

ActivityState &activityState() {
    static ActivityState *s = new ActivityState();
    return *s;
}

struct AttachedState {
    std::unique_ptr<GuiStallSampler> sampler;
    QMetaObject::Connection destroyedConnection;
    bool atexitRegistered = false;
};

AttachedState &attachedState() {
    static AttachedState *s = new AttachedState();
    return *s;
}

void ensureAtexit() {
    AttachedState &s = attachedState();
    if (s.atexitRegistered)
        return;
    s.atexitRegistered = true;
    std::atexit([]() { detach(); });
}

}  // namespace

double clock() {
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}

void setActivity(const QString &activity) {
    ActivityState &s = activityState();
    QMutexLocker locker(&s.mutex);
    s.activity = activity;
}

QString currentActivity() {
    ActivityState &s = activityState();
    QMutexLocker locker(&s.mutex);
    return s.activity;
}

GuiStallSampler::GuiStallSampler(SummaryProvider provider, int intervalMs, int capacity)
    : m_provider(std::move(provider)),
      m_intervalMs(qMax(1, intervalMs)),
      m_capacity(qMax(1, capacity)) {}

GuiStallSampler::~GuiStallSampler() {
    stop();
}

void GuiStallSampler::start() {
    if (m_running.load())
        return;
    m_stop.store(false);
    m_running.store(true);
    m_thread = std::thread([this]() { loop(); });
}

void GuiStallSampler::stop() {
    if (!m_thread.joinable()) {
        m_running.store(false);
        return;
    }
    m_stop.store(true);
    m_waitCv.notify_all();
    m_thread.join();
    m_running.store(false);
}

bool GuiStallSampler::running() const {
    return m_running.load();
}

void GuiStallSampler::loop() {
    while (!m_stop.load()) {
        {
            std::unique_lock<std::mutex> lock(m_waitMutex);
            m_waitCv.wait_for(lock, std::chrono::milliseconds(m_intervalMs),
                              [this]() { return m_stop.load(); });
        }
        if (m_stop.load())
            break;
        recordNow();
    }
}

void GuiStallSampler::recordNow() {
    QString summary;
    try {
        summary = m_provider ? m_provider() : currentActivity();
    } catch (...) {
        summary = QStringLiteral("<summary-error>");
    }
    recordSample(clock(), summary);
}

void GuiStallSampler::recordSample(double timestamp, const QString &summary) {
    QMutexLocker locker(&m_mutex);
    m_ring.append(Sample{timestamp, summary});
    while (m_ring.size() > m_capacity)
        m_ring.removeFirst();
}

QList<Sample> GuiStallSampler::samples() const {
    QMutexLocker locker(&m_mutex);
    return m_ring;
}

void GuiStallSampler::clear() {
    QMutexLocker locker(&m_mutex);
    m_ring.clear();
}

QStringList GuiStallSampler::dumpGapLines(double gapSeconds, double now) const {
    QList<Sample> ring;
    {
        QMutexLocker locker(&m_mutex);
        ring = m_ring;
    }
    const double since = now - gapSeconds - 0.05;
    QList<Sample> samples;
    for (const Sample &sample : ring) {
        if (sample.timestamp >= since)
            samples.append(sample);
    }
    if (samples.isEmpty())
        return {};
    QStringList lines;
    lines << QStringLiteral("GUI 冻结现场（%1ms，%2 个采样点，旧→新）：")
                 .arg(qRound(gapSeconds * 1000.0))
                 .arg(samples.size());
    QString seen;
    bool hasSeen = false;
    for (const Sample &sample : samples) {
        if (hasSeen && sample.summary == seen)
            continue;
        seen = sample.summary;
        hasSeen = true;
        lines << QStringLiteral("  [t-%1ms] %2")
                     .arg(qRound((now - sample.timestamp) * 1000.0))
                     .arg(sample.summary);
    }
    return lines;
}

void GuiStallSampler::dumpGap(double gapSeconds, double now) const {
    const QStringList lines = dumpGapLines(gapSeconds, now);
    for (const QString &line : lines)
        qWarning().noquote() << line;
}

void attach(QObject *window) {
    if (window == nullptr)
        return;
    AttachedState &s = attachedState();
    if (s.sampler)
        return;
    ensureAtexit();
    s.sampler = std::make_unique<GuiStallSampler>([]() { return currentActivity(); });
    s.sampler->start();
    s.destroyedConnection = QObject::connect(window, &QObject::destroyed,
                                             []() { detach(); });
}

void detach() {
    AttachedState &s = attachedState();
    if (s.destroyedConnection) {
        QObject::disconnect(s.destroyedConnection);
        s.destroyedConnection = QMetaObject::Connection();
    }
    if (s.sampler) {
        s.sampler->stop();
        s.sampler.reset();
    }
}

bool attached() {
    return attachedState().sampler != nullptr;
}

void dumpGap(double gapSeconds) {
    AttachedState &s = attachedState();
    if (s.sampler)
        s.sampler->dumpGap(gapSeconds, clock());
}

}  // namespace pet::guistall
