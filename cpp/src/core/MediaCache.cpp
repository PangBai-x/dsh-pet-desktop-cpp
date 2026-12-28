// 首帧 LRU 缓存（R37）：移植旧版 first_frame_cache_max_mb / experimental_shared_decode
// / predictive_prewarm 的进程内共享解码口径。
#include "core/MediaCache.h"

#include "core/ClipPlayer.h"
#include "core/MemDebug.h"
#include "core/PerfStats.h"

#include <QHash>
#include <QList>
#include <QSet>
#include <QMutex>
#include <QMutexLocker>

#include <algorithm>

namespace pet::mediacache {

namespace {

struct Entry {
    QImage frame;
    media::ClipInfo info;
    qint64 bytes = 0;
};

QMutex g_mutex;
QHash<QString, Entry> g_cache;
QList<QString> g_lru;  // .front() = 最近使用
qint64 g_bytes = 0;
int g_maxMb = 8;
bool g_sharedDecode = true;
int g_interactionHold = 0;
QSet<QString> g_pinned;

qint64 maxBytesLocked() {
    return static_cast<qint64>(g_maxMb) * 1024LL * 1024LL;
}

void evictLocked() {
    const qint64 budget = maxBytesLocked();
    while (g_bytes > budget && !g_lru.isEmpty()) {
        int index = g_lru.size() - 1;
        while (index >= 0 && g_pinned.contains(g_lru.at(index)))
            --index;
        if (index < 0)
            break;  // 剩余条目全部常驻：宁可短暂超预算也不逐出交互核
        const QString key = g_lru.takeAt(index);
        auto it = g_cache.find(key);
        if (it != g_cache.end()) {
            g_bytes -= it->bytes;
            g_cache.erase(it);
        }
    }
}

}  // namespace

void configure(bool sharedDecode, int maxMb) {
    QMutexLocker locker(&g_mutex);
    g_sharedDecode = sharedDecode;
    g_maxMb = qBound(4, maxMb, 64);
    if (!g_sharedDecode) {
        g_cache.clear();
        g_lru.clear();
        g_pinned.clear();
        g_bytes = 0;
    } else {
        evictLocked();
    }
}

bool sharedDecodeEnabled() {
    QMutexLocker locker(&g_mutex);
    return g_sharedDecode;
}

void beginInteraction() {
    QMutexLocker locker(&g_mutex);
    ++g_interactionHold;
}

void endInteraction() {
    QMutexLocker locker(&g_mutex);
    if (g_interactionHold > 0)
        --g_interactionHold;
}

bool interactionHeld() {
    QMutexLocker locker(&g_mutex);
    return g_interactionHold > 0;
}

int maxMb() {
    QMutexLocker locker(&g_mutex);
    return g_maxMb;
}

int frameCount() {
    QMutexLocker locker(&g_mutex);
    return g_cache.size();
}

qint64 bytesUsed() {
    QMutexLocker locker(&g_mutex);
    return g_bytes;
}

void clear() {
    QMutexLocker locker(&g_mutex);
    g_cache.clear();
    g_lru.clear();
    g_bytes = 0;
}

QImage firstFrame(const QString &path, media::ClipInfo *info, QString *error) {
    {
        QMutexLocker locker(&g_mutex);
        if (g_sharedDecode) {
            auto it = g_cache.find(path);
            if (it != g_cache.end()) {
                g_lru.removeAll(path);
                g_lru.prepend(path);
                if (info != nullptr)
                    *info = it->info;
                return it->frame;
            }
        }
    }
    media::ClipInfo probed;
    QImage frame;
    if (!ClipPlayer::probe(path, &probed, &frame, error))
        return QImage();
    if (info != nullptr)
        *info = probed;
    {
        QMutexLocker locker(&g_mutex);
        if (g_sharedDecode && !frame.isNull() && frame.sizeInBytes() <= maxBytesLocked()) {
            Entry entry{frame, probed, frame.sizeInBytes()};
            g_lru.removeAll(path);
            g_lru.prepend(path);
            g_bytes -= g_cache.value(path).bytes;
            g_cache.insert(path, entry);
            g_bytes += entry.bytes;
            evictLocked();
        }
    }
    return frame;
}

void prewarm(const QStringList &paths) {
    for (const QString &path : paths) {
        if (path.isEmpty())
            continue;
        const bool on = perfstats::enabled();
        const double start = on ? perfstats::clock() : 0.0;
        firstFrame(path);
        if (on)
            perfstats::time(QStringLiteral("prewarm.ff_ms"), perfstats::clock() - start);
    }
}

bool hasFirstFrame(const QString &path) {
    QMutexLocker locker(&g_mutex);
    return g_sharedDecode && g_cache.contains(path);
}

void setPinnedPaths(const QStringList &paths) {
    QMutexLocker locker(&g_mutex);
    g_pinned.clear();
    for (const QString &path : paths) {
        if (!path.isEmpty())
            g_pinned.insert(path);
    }
    evictLocked();
}

bool isPinned(const QString &path) {
    QMutexLocker locker(&g_mutex);
    return g_pinned.contains(path);
}

QVariantMap memDebugSnapshot() {
    QMutexLocker locker(&g_mutex);
    QVariantMap out;
    out.insert(QStringLiteral("cache_frames"), g_cache.size());
    out.insert(QStringLiteral("cache_bytes"), g_bytes);
    out.insert(QStringLiteral("cache_pinned"), g_pinned.size());
    out.insert(QStringLiteral("cache_max_bytes"), maxBytesLocked());
    return out;
}

void registerMemDebugCollector() {
    memdebug::registerCollector(memDebugSnapshot);
}

}  // namespace pet::mediacache
