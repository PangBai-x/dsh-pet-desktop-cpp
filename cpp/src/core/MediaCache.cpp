// 首帧 LRU 缓存（R37）：移植旧版 first_frame_cache_max_mb / experimental_shared_decode
// / predictive_prewarm 的进程内共享解码口径。
#include "core/MediaCache.h"

#include "core/ClipPlayer.h"
#include "core/MemDebug.h"
#include "core/PerfStats.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QList>
#include <QSaveFile>
#include <QSet>
#include <QMutex>
#include <QMutexLocker>
#include <QThread>

#include <algorithm>
#include <cmath>

#ifdef Q_OS_WIN
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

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

// ============================================================ 媒体元信息缓存（M4-T139）
namespace {

constexpr qint64 kMetaMemMaxBytes = 512 * 1024;
constexpr int kMetaDiskMaxEntries = 20000;
constexpr int kMetaLockWaitMs = 1000;

struct MetaEntry {
    int frames = 0;
    double duration = 0.0;
};

QMutex g_metaMutex;
QHash<QString, MetaEntry> g_metaMem;
QList<QString> g_metaMemLru;  // .front() = 最近使用
qint64 g_metaMemBytes = 0;
QHash<QString, MetaEntry> g_metaDisk;
QSet<QString> g_metaDead;
bool g_metaDiskLoaded = false;
QString g_metaPathOverride;
bool g_metaPathOverridden = false;

qint64 metaEntryBytes(const QString &key, const MetaEntry &)
{
    return static_cast<qint64>(key.toUtf8().size()) + 32;
}

QString metaCachePathLocked()
{
    if (g_metaPathOverridden)
        return g_metaPathOverride;
    return QDir(QDir::tempPath()).filePath(QStringLiteral("dsh-pet-media-meta-cache.json"));
}

/// 文件 mtime（纳秒）：与旧版 `st_mtime_ns` 同口径；Windows 走 FILETIME（100ns）。
qint64 metaFileMtimeNs(const QString &path)
{
#ifdef Q_OS_WIN
    WIN32_FILE_ATTRIBUTE_DATA data{};
    if (GetFileAttributesExW(reinterpret_cast<LPCWSTR>(path.utf16()), GetFileExInfoStandard,
                             &data)) {
        ULARGE_INTEGER stamp{};
        stamp.LowPart = data.ftLastWriteTime.dwLowDateTime;
        stamp.HighPart = data.ftLastWriteTime.dwHighDateTime;
        constexpr quint64 kEpochDiff = 116444736000000000ULL;  // 1601→1970（100ns）
        if (stamp.QuadPart >= kEpochDiff)
            return static_cast<qint64>((stamp.QuadPart - kEpochDiff) * 100ULL);
        return 0;
    }
#else
    struct stat st{};
    if (::stat(QFile::encodeName(path).constData(), &st) == 0) {
#if defined(Q_OS_MACOS) || defined(Q_OS_MAC)
        return static_cast<qint64>(st.st_mtimespec.tv_sec) * 1000000000LL
               + st.st_mtimespec.tv_nsec;
#else
        return static_cast<qint64>(st.st_mtim.tv_sec) * 1000000000LL + st.st_mtim.tv_nsec;
#endif
    }
#endif
    const QFileInfo info(path);
    if (info.exists())
        return info.lastModified().toMSecsSinceEpoch() * 1000000LL;
    return -1;
}

bool metaIsDigits(const QString &text)
{
    if (text.isEmpty())
        return false;
    for (const QChar ch : text) {
        if (!ch.isDigit())
            return false;
    }
    return true;
}

/// key → 源文件路径（只有尾部两段全是数字才认版本后缀，路径带 `|` 不误切）。
QString metaSourcePath(const QString &key)
{
    const int last = key.lastIndexOf(QLatin1Char('|'));
    if (last > 0 && metaIsDigits(key.mid(last + 1))) {
        const QString head = key.left(last);
        const int prev = head.lastIndexOf(QLatin1Char('|'));
        if (prev > 0 && metaIsDigits(head.mid(prev + 1)))
            return head.left(prev);
    }
    return key;
}

void metaSplitParentName(const QString &path, QString *parent, QString *name)
{
    const int slash = qMax(path.lastIndexOf(QLatin1Char('/')), path.lastIndexOf(QLatin1Char('\\')));
    if (slash < 0) {
        *parent = QStringLiteral(".");
        *name = path;
        return;
    }
    *parent = slash == 0 ? path.left(1) : path.left(slash);
    *name = path.mid(slash + 1);
    // Windows 盘符根（"C:"）必须带分隔符才是根目录而非“当前目录”。
    if (parent->size() == 2 && parent->at(1) == QLatin1Char(':'))
        parent->append(QLatin1Char('/'));
}

void metaPruneCountLocked(QHash<QString, MetaEntry> &cache)
{
    if (cache.size() <= kMetaDiskMaxEntries)
        return;
    QStringList keys = cache.keys();
    keys.sort();  // QJsonObject 本身按 key 排序落盘；逐出字典序最前（无访问时间近似）
    const int remove = cache.size() - kMetaDiskMaxEntries;
    for (int i = 0; i < remove && i < keys.size(); ++i)
        cache.remove(keys.at(i));
}

QSet<QString> metaPruneDeadLocked(QHash<QString, MetaEntry> &cache)
{
    struct KeyInfo {
        QString key;
        QString name;
    };
    QHash<QString, QList<KeyInfo>> byParent;  // 父目录 → (key, 文件名)
    for (auto it = cache.constBegin(); it != cache.constEnd(); ++it) {
        QString parent;
        QString name;
        metaSplitParentName(metaSourcePath(it.key()), &parent, &name);
        byParent[parent].append(KeyInfo{it.key(), name});
    }
    QSet<QString> dead;
    for (auto it = byParent.constBegin(); it != byParent.constEnd(); ++it) {
        const QDir dir(it.key());
        QSet<QString> existing;
        if (dir.exists()) {
            const QStringList entries = dir.entryList(
                QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
            for (const QString &entry : entries) {
#ifdef Q_OS_WIN
                existing.insert(entry.toLower());
#else
                existing.insert(entry);
#endif
            }
        }
        for (const KeyInfo &info : it.value()) {
#ifdef Q_OS_WIN
            const QString probe = info.name.toLower();
#else
            const QString probe = info.name;
#endif
            if (!existing.contains(probe))
                dead.insert(info.key);
        }
    }
    for (const QString &key : dead)
        cache.remove(key);
    return dead;
}

QHash<QString, MetaEntry> metaReadDiskLocked(const QString &path)
{
    QHash<QString, MetaEntry> out;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return out;
    QJsonParseError parseError{};
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject())
        return out;
    const QJsonObject obj = doc.object();
    for (auto it = obj.constBegin(); it != obj.constEnd(); ++it) {
        if (!it.value().isObject())
            continue;
        const QJsonObject entry = it.value().toObject();
        const double framesValue = entry.value(QStringLiteral("frames")).toDouble(0);
        const double duration = entry.value(QStringLiteral("duration")).toDouble(0);
        if (!(framesValue >= 1.0) || framesValue > 2147483647.0
            || !(duration > 0.0) || !std::isfinite(duration))
            continue;
        MetaEntry parsed;
        parsed.frames = static_cast<int>(framesValue);
        parsed.duration = duration;
        if (parsed.frames > 0)
            out.insert(it.key(), parsed);
    }
    return out;
}

void metaWriteDiskLocked(const QString &path, const QHash<QString, MetaEntry> &cache)
{
    QJsonObject obj;
    for (auto it = cache.constBegin(); it != cache.constEnd(); ++it) {
        QJsonObject entry;
        entry.insert(QStringLiteral("frames"), it.value().frames);
        entry.insert(QStringLiteral("duration"), it.value().duration);
        obj.insert(it.key(), entry);
    }
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        qWarning().noquote() << QStringLiteral("媒体元信息缓存无法写入：%1（%2）")
                                    .arg(path, file.errorString());
        return;
    }
    file.write(QJsonDocument(obj).toJson(QJsonDocument::Compact));
    if (!file.commit()) {
        qWarning().noquote() << QStringLiteral("媒体元信息缓存提交失败：%1（%2）")
                                    .arg(path, file.errorString());
    }
}

/// 跨进程互斥锁文件（有界等待 1s；拿不到退化为纯“写前重读合并”）。
class MetaFileLock {
public:
    explicit MetaFileLock(const QString &path)
    {
#ifdef Q_OS_WIN
        m_handle = CreateFileW(reinterpret_cast<const wchar_t *>(path.utf16()),
                               GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                               nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (m_handle == INVALID_HANDLE_VALUE) {
            m_handle = nullptr;
            return;
        }
#else
        m_fd = ::open(QFile::encodeName(path).constData(), O_CREAT | O_RDWR, 0666);
        if (m_fd < 0)
            return;
#endif
        QElapsedTimer timer;
        timer.start();
        while (timer.elapsed() < kMetaLockWaitMs) {
            if (tryLock()) {
                m_locked = true;
                return;
            }
            QThread::msleep(5);
        }
        closeHandle();
    }
    ~MetaFileLock() { closeHandle(); }
    MetaFileLock(const MetaFileLock &) = delete;
    MetaFileLock &operator=(const MetaFileLock &) = delete;

private:
    bool tryLock()
    {
#ifdef Q_OS_WIN
        OVERLAPPED ov{};
        return LockFileEx(m_handle, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, 1, 0,
                          &ov)
               != 0;
#else
        return ::flock(m_fd, LOCK_EX | LOCK_NB) == 0;
#endif
    }
    void closeHandle()
    {
        if (m_locked) {
#ifdef Q_OS_WIN
            OVERLAPPED ov{};
            UnlockFileEx(m_handle, 0, 1, 0, &ov);
#else
            ::flock(m_fd, LOCK_UN);
#endif
            m_locked = false;
        }
#ifdef Q_OS_WIN
        if (m_handle != nullptr) {
            CloseHandle(m_handle);
            m_handle = nullptr;
        }
#else
        if (m_fd >= 0) {
            ::close(m_fd);
            m_fd = -1;
        }
#endif
    }

#ifdef Q_OS_WIN
    HANDLE m_handle = nullptr;
#else
    int m_fd = -1;
#endif
    bool m_locked = false;
};

void metaRememberLocked(const QString &key, const MetaEntry &entry)
{
    const auto existing = g_metaMem.constFind(key);
    if (existing != g_metaMem.constEnd())
        g_metaMemBytes -= metaEntryBytes(key, existing.value());
    g_metaMemLru.removeAll(key);
    g_metaMemLru.prepend(key);
    g_metaMem.insert(key, entry);
    g_metaMemBytes += metaEntryBytes(key, entry);
    while (g_metaMemBytes > kMetaMemMaxBytes && g_metaMemLru.size() > 1) {
        const QString victim = g_metaMemLru.takeLast();
        const auto it = g_metaMem.find(victim);
        if (it != g_metaMem.end()) {
            g_metaMemBytes -= metaEntryBytes(victim, it.value());
            g_metaMem.erase(it);
        }
    }
    if (g_metaMemBytes < 0)
        g_metaMemBytes = 0;
}

void metaEnsureDiskLoadedLocked()
{
    if (g_metaDiskLoaded)
        return;
    const QString path = metaCachePathLocked();
    QHash<QString, MetaEntry> cache = metaReadDiskLocked(path);
    metaPruneCountLocked(cache);
    const QSet<QString> dead = metaPruneDeadLocked(cache);
    g_metaDead.unite(dead);
    g_metaDisk = cache;
    g_metaDiskLoaded = true;
}

}  // namespace

QString mediaMetaCachePath()
{
    QMutexLocker locker(&g_metaMutex);
    return metaCachePathLocked();
}

void setMediaMetaCachePath(const QString &path)
{
    QMutexLocker locker(&g_metaMutex);
    g_metaPathOverride = path.trimmed();
    g_metaPathOverridden = !g_metaPathOverride.isEmpty();
    g_metaDiskLoaded = false;
    g_metaDisk.clear();
    g_metaDead.clear();
}

void resetMediaMetaCacheForTests()
{
    QMutexLocker locker(&g_metaMutex);
    g_metaMem.clear();
    g_metaMemLru.clear();
    g_metaMemBytes = 0;
    g_metaDisk.clear();
    g_metaDead.clear();
    g_metaDiskLoaded = false;
}

QString mediaMetaCacheKey(const QString &path)
{
    const qint64 mtimeNs = metaFileMtimeNs(path);
    if (mtimeNs < 0)
        return path;
    const qint64 size = QFileInfo(path).size();
    return path + QLatin1Char('|') + QString::number(mtimeNs) + QLatin1Char('|')
           + QString::number(size);
}

bool lookupMediaMeta(const QString &path, MediaMeta *out)
{
    if (path.isEmpty())
        return false;
    const QString key = mediaMetaCacheKey(path);
    QMutexLocker locker(&g_metaMutex);
    const auto memIt = g_metaMem.find(key);
    if (memIt != g_metaMem.end()) {
        g_metaMemLru.removeAll(key);
        g_metaMemLru.prepend(key);
        if (out != nullptr)
            *out = MediaMeta{memIt.value().frames, memIt.value().duration};
        return true;
    }
    metaEnsureDiskLoadedLocked();
    const auto diskIt = g_metaDisk.constFind(key);
    if (diskIt == g_metaDisk.constEnd())
        return false;
    const MetaEntry entry = diskIt.value();
    metaRememberLocked(key, entry);
    if (out != nullptr)
        *out = MediaMeta{entry.frames, entry.duration};
    return true;
}

void storeMediaMeta(const QString &path, int frames, double duration)
{
    if (path.isEmpty() || frames <= 0 || !(duration > 0.0) || !std::isfinite(duration))
        return;
    const QString key = mediaMetaCacheKey(path);
    const MetaEntry entry{frames, duration};
    QMutexLocker locker(&g_metaMutex);
    metaRememberLocked(key, entry);

    const QString diskPath = metaCachePathLocked();
    if (!QDir().mkpath(QFileInfo(diskPath).absolutePath()))
        return;
    MetaFileLock fileLock(diskPath + QStringLiteral(".lock"));
    // 写前重读磁盘合并（read-modify-write）：后写进程不得用旧快照覆盖先写条目。
    QHash<QString, MetaEntry> cache = metaReadDiskLocked(diskPath);
    for (const QString &dead : g_metaDead)
        cache.remove(dead);
    cache.insert(key, entry);
    metaPruneCountLocked(cache);
    g_metaDisk = cache;
    g_metaDiskLoaded = true;
    metaWriteDiskLocked(diskPath, cache);
}

int mediaMetaCacheEntryCount()
{
    QMutexLocker locker(&g_metaMutex);
    metaEnsureDiskLoadedLocked();
    return g_metaDisk.size();
}

}  // namespace pet::mediacache
