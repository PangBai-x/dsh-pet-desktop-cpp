#include "core/MemDebug.h"

#include "core/ClipPlayer.h"
#include "core/MediaCache.h"

#include <QDebug>
#include <QHash>
#include <QMutex>
#include <QMutexLocker>
#include <QPair>
#include <QStringList>
#include <QVariant>

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <chrono>
#include <thread>

#ifdef Q_OS_WIN
#include <windows.h>
#include <psapi.h>
#endif

namespace pet::memdebug {

namespace {

struct ReaderEntry {
    QString label;
    std::function<std::optional<QPair<qint64, qint64>>()> probe;
};

struct State {
    mutable QMutex mutex;
    std::atomic<bool> enabled{false};
    QHash<QString, qint64> counts;
    QList<Collector> collectors;
    QList<ReaderEntry> readers;
    double startedAt = 0.0;
    std::atomic<double> intervalSeconds{60.0};

    std::thread ticker;
    std::condition_variable tickerCv;
    std::mutex tickerMutex;
    bool tickerStop = true;
};

State &state() {
    static State *s = new State();
    return *s;
}

double steadyNow() {
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}

void stopTicker(State &s) {
    {
        std::lock_guard<std::mutex> lock(s.tickerMutex);
        s.tickerStop = true;
    }
    s.tickerCv.notify_all();
    if (s.ticker.joinable())
        s.ticker.join();
}

void tickLoop(State &s) {
    for (;;) {
        std::unique_lock<std::mutex> lock(s.tickerMutex);
        const double interval = s.intervalSeconds.load();
        const bool stop = s.tickerCv.wait_for(
            lock, std::chrono::milliseconds(static_cast<qint64>(interval * 1000.0)),
            [&s]() { return s.tickerStop; });
        if (stop)
            return;
        lock.unlock();
        if (!s.enabled.load())
            continue;
        try {
            qInfo().noquote() << formatLine();
        } catch (...) {
        }
    }
}

void fillProcessMemory(QVariantMap &data) {
#ifdef Q_OS_WIN
    PROCESS_MEMORY_COUNTERS_EX counters{};
    counters.cb = sizeof(counters);
    if (GetProcessMemoryInfo(GetCurrentProcess(),
                             reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&counters),
                             sizeof(counters))) {
        data.insert(QStringLiteral("working_set_bytes"),
                    static_cast<qint64>(counters.WorkingSetSize));
        data.insert(QStringLiteral("private_bytes"),
                    static_cast<qint64>(counters.PrivateUsage));
    }
#else
    Q_UNUSED(data);
#endif
}

QString variantToText(const QVariant &value) {
    switch (value.typeId()) {
    case QMetaType::LongLong:
    case QMetaType::Int:
    case QMetaType::UInt:
    case QMetaType::ULongLong:
        return QString::number(value.toLongLong());
    case QMetaType::Double:
    case QMetaType::Float:
        return QString::number(value.toDouble(), 'g', 12);
    default:
        return value.toString();
    }
}

}  // namespace

bool parseEnvFlag(const QString &value) {
    const QString lowered = value.trimmed().toLower();
    return lowered == QLatin1String("1") || lowered == QLatin1String("true")
           || lowered == QLatin1String("yes") || lowered == QLatin1String("on");
}

void configureFromEnv() {
    if (parseEnvFlag(QString::fromLocal8Bit(qgetenv(kEnvFlag)))) {
        setEnabled(true);
        registerMediaCollectors();
    }
}

bool enabled() {
    return state().enabled.load();
}

void setEnabled(bool on, double intervalSeconds) {
    State &s = state();
    if (!on) {
        s.enabled.store(false);
        stopTicker(s);
        return;
    }
    s.enabled.store(true);
    {
        QMutexLocker locker(&s.mutex);
        s.intervalSeconds.store(qMax(5.0, intervalSeconds));
        if (s.startedAt == 0.0)
            s.startedAt = steadyNow();
    }
    if (!s.ticker.joinable()) {
        {
            std::lock_guard<std::mutex> lock(s.tickerMutex);
            s.tickerStop = false;
        }
        s.ticker = std::thread([&s]() { tickLoop(s); });
    }
    qInfo().noquote() << QStringLiteral("内存取证已启用（%1=1，每 %2s 一行）——仅诊断，默认关闭")
                             .arg(QString::fromLatin1(kEnvFlag))
                             .arg(qRound(intervalSeconds <= 0.0 ? 60.0 : qMax(5.0, intervalSeconds)));
}

void resetForTests() {
    State &s = state();
    s.enabled.store(false);
    stopTicker(s);
    QMutexLocker locker(&s.mutex);
    s.counts.clear();
    s.collectors.clear();
    s.readers.clear();
    s.startedAt = 0.0;
}

void bump(const QString &name, qint64 n) {
    if (!enabled())
        return;
    State &s = state();
    QMutexLocker locker(&s.mutex);
    s.counts[name] += n;
}

void registerCollector(Collector collector) {
    if (!collector)
        return;
    State &s = state();
    QMutexLocker locker(&s.mutex);
    s.collectors.append(std::move(collector));
}

void noteReader(const QString &label,
                std::function<std::optional<QPair<qint64, qint64>>()> probe) {
    if (!enabled() || !probe)
        return;
    State &s = state();
    QMutexLocker locker(&s.mutex);
    for (ReaderEntry &entry : s.readers) {
        if (entry.label == label) {
            entry.probe = std::move(probe);
            return;
        }
    }
    s.readers.append(ReaderEntry{label, std::move(probe)});
}

QList<ReaderSample> liveReaders() {
    State &s = state();
    QList<ReaderEntry> entries;
    {
        QMutexLocker locker(&s.mutex);
        entries = s.readers;
    }
    QList<ReaderSample> out;
    QStringList dead;
    for (const ReaderEntry &entry : entries) {
        std::optional<QPair<qint64, qint64>> sample;
        try {
            sample = entry.probe();
        } catch (...) {
            sample.reset();
        }
        if (!sample.has_value()) {
            dead.append(entry.label);
            continue;
        }
        out.append(ReaderSample{entry.label, sample->first, sample->second});
    }
    if (!dead.isEmpty()) {
        QMutexLocker locker(&s.mutex);
        s.readers.erase(std::remove_if(s.readers.begin(), s.readers.end(),
                                       [&dead](const ReaderEntry &e) {
                                           return dead.contains(e.label);
                                       }),
                        s.readers.end());
    }
    return out;
}

QVariantMap snapshot() {
    State &s = state();
    QVariantMap data;
    QList<Collector> collectors;
    {
        QMutexLocker locker(&s.mutex);
        for (auto it = s.counts.constBegin(); it != s.counts.constEnd(); ++it)
            data.insert(it.key(), it.value());
        collectors = s.collectors;
    }
    for (const Collector &fn : collectors) {
        try {
            const QVariantMap extra = fn();
            for (auto it = extra.constBegin(); it != extra.constEnd(); ++it)
                data.insert(it.key(), it.value());
        } catch (...) {
        }
    }
    fillProcessMemory(data);
    return data;
}

QString formatLine(const QString &tag) {
    const QVariantMap snap = snapshot();
    const State &s = state();
    double started = 0.0;
    {
        QMutexLocker locker(&s.mutex);
        started = s.startedAt;
    }
    const double elapsed = started > 0.0 ? steadyNow() - started : 0.0;
    QStringList parts;
    parts << QStringLiteral("[%1]").arg(tag);
    parts << QStringLiteral("t=%1s").arg(elapsed, 0, 'f', 1);
    QStringList keys = snap.keys();
    std::sort(keys.begin(), keys.end());
    for (const QString &key : keys)
        parts << QStringLiteral("%1=%2").arg(key, variantToText(snap.value(key)));
    return parts.join(QLatin1Char(' '));
}

void registerMediaCollectors() {
    mediacache::registerMemDebugCollector();
    ClipPlayer::registerMemDebugCollector();
}

}  // namespace pet::memdebug
