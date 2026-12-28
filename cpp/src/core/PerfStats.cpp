#include "core/PerfStats.h"

#include <QDebug>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMutex>
#include <QMutexLocker>
#include <QStringList>

#include <algorithm>
#include <chrono>
#include <vector>

namespace pet::perfstats {

namespace {

QMutex g_mutex;
QHash<QString, Stat> g_stats;
QString g_outputFile;
std::atomic<bool> g_enabled{false};

QString logLine(const QString &name, const Stat &stat) {
    if (stat.count > 0 && stat.total != 0.0) {
        return QStringLiteral("perfstats %1: count=%2 total=%3s avg=%4ms")
            .arg(name)
            .arg(stat.count)
            .arg(stat.total, 0, 'f', 6)
            .arg(stat.total / static_cast<double>(stat.count) * 1000.0, 0, 'f', 3);
    }
    return QStringLiteral("perfstats %1: count=%2").arg(name).arg(stat.count);
}

void logSnapshot(const QHash<QString, Stat> &snap) {
    QStringList names = snap.keys();
    std::sort(names.begin(), names.end());
    for (const QString &name : names)
        qInfo().noquote() << logLine(name, snap.value(name));
}

}  // namespace

bool enabled() {
    return g_enabled.load(std::memory_order_relaxed);
}

void enable() {
    g_enabled.store(true, std::memory_order_relaxed);
}

void disable() {
    g_enabled.store(false, std::memory_order_relaxed);
}

void reset() {
    QMutexLocker locker(&g_mutex);
    g_stats.clear();
}

void setOutputFile(const QString &path) {
    QMutexLocker locker(&g_mutex);
    g_outputFile = path;
}

QString outputFile() {
    QMutexLocker locker(&g_mutex);
    return g_outputFile;
}

void configureFromEnv() {
    const QByteArray flag = qgetenv("PET_PERF_STATS");
    if (flag.isEmpty())
        return;
    setOutputFile(QString::fromLocal8Bit(qgetenv("PET_PERF_STATS_FILE")));
    enable();
}

double clock() {
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}

void note(const QString &name, qint64 amount) {
    if (!enabled())
        return;
    QMutexLocker locker(&g_mutex);
    g_stats[name].count += amount;
}

void time(const QString &name, double seconds) {
    if (!enabled())
        return;
    QMutexLocker locker(&g_mutex);
    Stat &stat = g_stats[name];
    stat.count += 1;
    stat.total += seconds;
}

QHash<QString, Stat> snapshot() {
    QMutexLocker locker(&g_mutex);
    return g_stats;
}

QJsonObject snapshotJson() {
    const QHash<QString, Stat> snap = snapshot();
    QJsonObject obj;
    for (auto it = snap.constBegin(); it != snap.constEnd(); ++it) {
        QJsonObject entry;
        entry.insert(QStringLiteral("count"), static_cast<qint64>(it->count));
        entry.insert(QStringLiteral("total"), it->total);
        obj.insert(it.key(), entry);
    }
    return obj;
}

QJsonObject dump() {
    const QHash<QString, Stat> snap = snapshot();
    QString output;
    {
        QMutexLocker locker(&g_mutex);
        output = g_outputFile;
    }
    QJsonObject json;
    for (auto it = snap.constBegin(); it != snap.constEnd(); ++it) {
        QJsonObject entry;
        entry.insert(QStringLiteral("count"), static_cast<qint64>(it->count));
        entry.insert(QStringLiteral("total"), it->total);
        json.insert(it.key(), entry);
    }
    if (!output.isEmpty()) {
        QFile file(output);
        if (file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            file.write(QJsonDocument(json).toJson(QJsonDocument::Indented));
            file.close();
            return json;
        }
        qWarning().noquote() << QStringLiteral("perfstats dump 落盘失败 %1: %2")
                                    .arg(output, file.errorString());
    }
    logSnapshot(snap);
    return json;
}

void dumpIfEnabled() {
    if (enabled())
        dump();
}

}  // namespace pet::perfstats
