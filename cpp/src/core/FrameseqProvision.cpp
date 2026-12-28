#include "core/FrameseqProvision.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QImageWriter>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLockFile>
#include <QMutex>
#include <QMutexLocker>
#include <QSaveFile>
#include <QStorageInfo>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>
#include <utility>
#include <vector>

#include "core/SessionGuard.h"
#include "core/WebmClip.h"

namespace pet::frameseqprov {

namespace {

QString cleanAbs(const QString &path)
{
    if (path.isEmpty())
        return QString();
    return QDir::cleanPath(QFileInfo(path).absoluteFilePath());
}

QString pathKey(const QString &path)
{
    return cleanAbs(path);
}

double wallNow()
{
    return static_cast<double>(QDateTime::currentMSecsSinceEpoch()) / 1000.0;
}

double monotonicNow()
{
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}

bool stopped(const std::function<bool()> &cancelled)
{
    return session::isSessionEnding() || (cancelled && cancelled());
}

bool removePath(const QString &path, QString *problem = nullptr)
{
    const QFileInfo info(path);
    if (!info.exists() && !info.isSymLink())
        return true;
    bool ok = false;
    if (info.isDir() && !info.isSymLink())
        ok = QDir(path).removeRecursively();
    else
        ok = QFile::remove(path);
    if (!ok && problem != nullptr)
        *problem = QStringLiteral("删除失败：%1").arg(path);
    return ok;
}

void discardPath(const QString &path)
{
    QString problem;
    if (!removePath(path, &problem))
        qDebug().noquote() << "路径清理失败" << path << problem;
}

bool renamePath(const QString &from, const QString &to)
{
    return QDir().rename(from, to);
}

QImage toRgbaCopy(const QImage &image)
{
    if (image.isNull())
        return QImage();
    QImage out = image.format() == QImage::Format_RGBA8888
                     ? image.copy()
                     : image.convertToFormat(QImage::Format_RGBA8888);
    return out;
}

constexpr quint64 kBoxBlurWw = (1u << 24) / 3u;  // Pillow ImagingHorizontalBoxBlur(radius=1)
constexpr quint64 kBoxBlurBias = 1u << 23;

uchar boxBlurDivide3(int sum)
{
    return static_cast<uchar>((static_cast<quint64>(sum) * kBoxBlurWw + kBoxBlurBias) >> 24);
}

void boxBlur3Rgb(const std::vector<uchar> &src, int w, int h, std::vector<uchar> *dst)
{
    std::vector<uchar> horiz(static_cast<size_t>(w) * h * 3, 0);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const int x0 = std::max(0, x - 1);
            const int x1 = std::min(w - 1, x + 1);
            for (int c = 0; c < 3; ++c) {
                const int sum = src[(static_cast<size_t>(y) * w + x0) * 3 + c]
                                + src[(static_cast<size_t>(y) * w + x) * 3 + c]
                                + src[(static_cast<size_t>(y) * w + x1) * 3 + c];
                horiz[(static_cast<size_t>(y) * w + x) * 3 + c] = boxBlurDivide3(sum);
            }
        }
    }
    dst->assign(static_cast<size_t>(w) * h * 3, 0);
    for (int y = 0; y < h; ++y) {
        const int y0 = std::max(0, y - 1);
        const int y1 = std::min(h - 1, y + 1);
        for (int x = 0; x < w; ++x) {
            for (int c = 0; c < 3; ++c) {
                const int sum = horiz[(static_cast<size_t>(y0) * w + x) * 3 + c]
                                + horiz[(static_cast<size_t>(y) * w + x) * 3 + c]
                                + horiz[(static_cast<size_t>(y1) * w + x) * 3 + c];
                (*dst)[(static_cast<size_t>(y) * w + x) * 3 + c] = boxBlurDivide3(sum);
            }
        }
    }
}

void boxBlur3Mask(const std::vector<uchar> &src, int w, int h, std::vector<uchar> *dst)
{
    std::vector<uchar> horiz(static_cast<size_t>(w) * h, 0);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const int x0 = std::max(0, x - 1);
            const int x1 = std::min(w - 1, x + 1);
            horiz[static_cast<size_t>(y) * w + x] =
                boxBlurDivide3(src[static_cast<size_t>(y) * w + x0]
                               + src[static_cast<size_t>(y) * w + x]
                               + src[static_cast<size_t>(y) * w + x1]);
        }
    }
    dst->assign(static_cast<size_t>(w) * h, 0);
    for (int y = 0; y < h; ++y) {
        const int y0 = std::max(0, y - 1);
        const int y1 = std::min(h - 1, y + 1);
        for (int x = 0; x < w; ++x) {
            (*dst)[static_cast<size_t>(y) * w + x] =
                boxBlurDivide3(horiz[static_cast<size_t>(y0) * w + x]
                               + horiz[static_cast<size_t>(y) * w + x]
                               + horiz[static_cast<size_t>(y1) * w + x]);
        }
    }
}

/// 旧版 `neighbor_color_map`：不透明种子颜色逐轮渗进半透明区（5 轮）。
/// 输出 `neighbor` 为 RGB（3 通道/像素），`reach` 0/255。
void neighborColorMap(const QImage &tile, int rounds, std::vector<uchar> *neighbor,
                      std::vector<uchar> *reach)
{
    const int w = tile.width();
    const int h = tile.height();
    const QImage rgba = tile.format() == QImage::Format_RGBA8888
                            ? tile
                            : tile.convertToFormat(QImage::Format_RGBA8888);
    std::vector<uchar> known(static_cast<size_t>(w) * h * 3, 0);
    std::vector<uchar> covered(static_cast<size_t>(w) * h, 0);
    for (int y = 0; y < h; ++y) {
        const uchar *line = rgba.constScanLine(y);
        for (int x = 0; x < w; ++x) {
            const uchar *p = line + x * 4;
            if (p[3] >= kUnblendMaxAlpha) {
                const size_t idx = static_cast<size_t>(y) * w + x;
                covered[idx] = 255;
                known[idx * 3] = p[0];
                known[idx * 3 + 1] = p[1];
                known[idx * 3 + 2] = p[2];
            }
        }
    }
    std::vector<uchar> num;
    std::vector<uchar> den;
    for (int round = 0; round < std::max(0, rounds); ++round) {
        boxBlur3Rgb(known, w, h, &num);
        boxBlur3Mask(covered, w, h, &den);
        std::vector<uchar> nextKnown = known;
        std::vector<uchar> nextCovered = covered;
        for (size_t i = 0; i < static_cast<size_t>(w) * h; ++i) {
            if (den[i] == 0)
                continue;
            for (int c = 0; c < 3; ++c) {
                const int est = (static_cast<int>(num[i * 3 + c]) * 255)
                                / std::max<int>(den[i], 1);
                nextKnown[i * 3 + c] = static_cast<uchar>(std::clamp(est, 0, 255));
            }
            nextCovered[i] = 255;
        }
        known.swap(nextKnown);
        covered.swap(nextCovered);
    }
    *neighbor = std::move(known);
    *reach = std::move(covered);
}

void pullWhiteContamination(QImage *rectified)
{
    const int w = rectified->width();
    const int h = rectified->height();
    if (w <= 0 || h <= 0)
        return;
    int minX = w, minY = h, maxX = -1, maxY = -1;
    for (int y = 0; y < h; ++y) {
        const uchar *line = rectified->constScanLine(y);
        for (int x = 0; x < w; ++x) {
            const int a = line[x * 4 + 3];
            if (a >= kUnblendPullMinAlpha && a < kUnblendPullMaxAlpha) {
                minX = std::min(minX, x);
                minY = std::min(minY, y);
                maxX = std::max(maxX, x);
                maxY = std::max(maxY, y);
            }
        }
    }
    if (maxX < minX || maxY < minY)
        return;
    const QRect box(std::max(0, minX - kUnblendDiffuseRounds),
                    std::max(0, minY - kUnblendDiffuseRounds),
                    std::min(w, maxX + 1 + kUnblendDiffuseRounds)
                        - std::max(0, minX - kUnblendDiffuseRounds),
                    std::min(h, maxY + 1 + kUnblendDiffuseRounds)
                        - std::max(0, minY - kUnblendDiffuseRounds));
    if (box.width() <= 0 || box.height() <= 0)
        return;
    const QImage tile = rectified->copy(box);
    std::vector<uchar> neighbor;
    std::vector<uchar> reach;
    neighborColorMap(tile, kUnblendDiffuseRounds, &neighbor, &reach);
    for (int y = 0; y < box.height(); ++y) {
        for (int x = 0; x < box.width(); ++x) {
            const size_t ti = static_cast<size_t>(y) * box.width() + x;
            if (reach[ti] == 0)
                continue;
            const int gx = box.x() + x;
            const int gy = box.y() + y;
            uchar *p = rectified->scanLine(gy) + gx * 4;
            const int alpha = p[3];
            if (alpha < kUnblendPullMinAlpha || alpha >= kUnblendPullMaxAlpha)
                continue;
            const int ownLuma = lumaBand(p[0], p[1], p[2]);
            const int neighLuma = lumaBand(neighbor[ti * 3], neighbor[ti * 3 + 1],
                                           neighbor[ti * 3 + 2]);
            if (ownLuma > neighLuma + kUnblendExcessLuma) {
                p[0] = neighbor[ti * 3];
                p[1] = neighbor[ti * 3 + 1];
                p[2] = neighbor[ti * 3 + 2];
            }
        }
    }
}

bool removeGenerationBounded(const QString &genDir,
                             const std::function<bool()> &cancelled)
{
    QDir dir(genDir);
    if (!dir.exists())
        return false;
    const QFileInfoList entries =
        dir.entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden
                              | QDir::System,
                          QDir::Name);
    for (const QFileInfo &entry : entries) {
        if (stopped(cancelled))
            return false;
        if (entry.isDir() && !entry.isSymLink()) {
            if (!QDir(entry.absoluteFilePath()).removeRecursively())
                return false;
        } else if (!QFile::remove(entry.absoluteFilePath())) {
            return false;
        }
    }
    if (!QDir().rmdir(genDir))
        return false;
    return true;
}

QString errorText(const QString &text)
{
    return text.trimmed().left(300);
}

}  // namespace

// ---------------------------------------------------------------- 规则 / 身份
bool provisionDisabled()
{
    return QString::fromLocal8Bit(qgetenv(kEnvDisable)).trimmed() == QLatin1String("0");
}

int lockRetryDelayMs(int attempt, int baseMs, int maxMs)
{
    const int step = std::max(1, attempt);
    const double grown = static_cast<double>(baseMs) * std::pow(2.0, step - 1);
    return static_cast<int>(std::min(grown, static_cast<double>(maxMs)));
}

bool isHex(const QString &text, int length)
{
    if (text.size() != length)
        return false;
    for (const QChar ch : text) {
        const ushort u = ch.unicode();
        const bool ok = (u >= '0' && u <= '9') || (u >= 'a' && u <= 'f')
                        || (u >= 'A' && u <= 'F');
        if (!ok)
            return false;
    }
    return true;
}

QString sourceSha256(const QString &webmPath)
{
    QFile file(webmPath);
    if (!file.open(QIODevice::ReadOnly))
        return QString();
    QCryptographicHash hash(QCryptographicHash::Sha256);
    while (!file.atEnd()) {
        const QByteArray chunk = file.read(1 << 20);
        if (chunk.isEmpty() && file.error() != QFileDevice::NoError)
            return QString();
        hash.addData(chunk);
    }
    return QString::fromLatin1(hash.result().toHex());
}

QString stampOf(const QString &sha)
{
    return sha.left(kStampHex).toLower();
}

std::optional<QString> stampFromName(const QString &name)
{
    const int idx = name.lastIndexOf(kGenInfix);
    if (idx <= 0)
        return std::nullopt;
    const QString tail = name.mid(idx + kGenInfix.size());
    if (!isHex(tail, kStampHex))
        return std::nullopt;
    return tail.toLower();
}

QString clipBaseDir(const QString &webm, const QString &videosDir,
                    const QString &frameseqRoot)
{
    const QString rel = QDir(videosDir).relativeFilePath(webm).replace(QLatin1Char('\\'),
                                                                      QLatin1Char('/'));
    const QFileInfo relInfo(rel);
    const QString folder = relInfo.path();
    const QString stem = relInfo.completeBaseName();
    const QString relNoExt = folder.isEmpty() || folder == QLatin1String(".")
                                 ? stem
                                 : folder + QLatin1Char('/') + stem;
    return cleanAbs(QDir(frameseqRoot).filePath(relNoExt));
}

QString clipOutDir(const QString &webm, const QString &videosDir,
                   const QString &frameseqRoot, const QString &sha)
{
    const QString base = clipBaseDir(webm, videosDir, frameseqRoot);
    const QString digest = sha.isEmpty() ? sourceSha256(webm) : sha;
    if (digest.isEmpty())
        return base;
    const QFileInfo baseInfo(base);
    const QString name = baseInfo.fileName() + kGenInfix + stampOf(digest);
    return cleanAbs(QDir(baseInfo.absolutePath()).filePath(name));
}

QString clipFolder(const QString &webm, const QString &videosDir)
{
    const QString rel = QDir(videosDir).relativeFilePath(webm).replace(QLatin1Char('\\'),
                                                                      QLatin1Char('/'));
    if (rel.isEmpty() || rel == QLatin1String(".") || rel.startsWith(QLatin1String("../")))
        return QString();
    const QStringList parts = rel.split(QLatin1Char('/'));
    return parts.size() > 1 ? parts.first().toLower() : QString();
}

QStringList hotWebms(const QString &videosDir, const QStringList &folders)
{
    QSet<QString> wanted;
    for (const QString &folder : folders)
        wanted.insert(folder.toLower());
    QDir root(videosDir);
    if (!root.exists())
        return QStringList();
    QStringList found;
    QDirIterator it(videosDir, QStringList{QStringLiteral("*.webm")}, QDir::Files,
                    QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString path = cleanAbs(it.next());
        const QString rel = QDir(videosDir).relativeFilePath(path).replace(
            QLatin1Char('\\'), QLatin1Char('/'));
        const QStringList parts = rel.split(QLatin1Char('/'));
        if (parts.size() > 1 && wanted.contains(parts.first().toLower()))
            found.append(path);
    }
    std::sort(found.begin(), found.end());
    return found;
}

QPair<int, QString> supplyPriority(const QString &webm, const QString &videosDir)
{
    QString rel = QDir(videosDir).relativeFilePath(webm).replace(QLatin1Char('\\'),
                                                                 QLatin1Char('/'));
    const QStringList parts = rel.split(QLatin1Char('/'));
    const QString folder = parts.size() > 1 ? parts.first().toLower() : QString();
    const QStringList priority = supplyPriorityFolders();
    const QStringList lossy = lossyPriorityFolders();
    int rank = priority.size();
    if (lossy.contains(folder) && !priority.contains(folder))
        rank = priority.size() + 1 + lossy.indexOf(folder);
    else if (priority.contains(folder))
        rank = priority.indexOf(folder);
    return {rank, rel};
}

// ---------------------------------------------------------------- 世代扫描/计划
QHash<QString, QStringList> scanGenerations(const QString &frameseqRoot)
{
    QHash<QString, QStringList> found;
    const QDir root(frameseqRoot);
    if (!root.exists())
        return found;
    std::function<void(const QString &)> walk = [&](const QString &dirPath) {
        const QFileInfoList dirs = QDir(dirPath).entryInfoList(
            QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks, QDir::Name);
        for (const QFileInfo &info : dirs) {
            const QString name = info.fileName();
            const QString parent = cleanAbs(info.absolutePath());
            if (stampFromName(name).has_value()) {
                const int idx = name.lastIndexOf(kGenInfix);
                const QString stem = name.left(idx);
                const QString key = cleanAbs(QDir(parent).filePath(stem));
                found[key].append(cleanAbs(info.absoluteFilePath()));
                continue;  // 世代目录内部不再下钻
            }
            walk(info.absoluteFilePath());
        }
    };
    walk(frameseqRoot);
    for (auto it = found.begin(); it != found.end(); ++it) {
        std::sort(it.value().begin(), it.value().end(),
                  [](const QString &a, const QString &b) {
                      const qint64 ma = QFileInfo(a).lastModified().toMSecsSinceEpoch();
                      const qint64 mb = QFileInfo(b).lastModified().toMSecsSinceEpoch();
                      if (ma != mb)
                          return ma > mb;
                      return a < b;
                  });
    }
    return found;
}

QJsonObject readMeta(const QString &genDir)
{
    QFile file(QDir(genDir).filePath(QStringLiteral("meta.json")));
    if (!file.open(QIODevice::ReadOnly))
        return {};
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject())
        return {};
    return doc.object();
}

int framesOnDisk(const QString &genDir)
{
    QDir dir(genDir);
    if (!dir.exists())
        return 0;
    const QStringList entries = dir.entryList(QDir::AllEntries | QDir::NoDotAndDotDot,
                                              QDir::Name);
    int count = 0;
    for (const QString &name : entries) {
        if (name.startsWith(QLatin1String("f_")) && name.endsWith(QLatin1String(".webp")))
            ++count;
    }
    return count;
}

QJsonObject completeMeta(const QString &outDir, const QString &sha)
{
    const QString name = QFileInfo(outDir).fileName();
    const std::optional<QString> nameStamp = stampFromName(name);
    if (!nameStamp.has_value())
        return {};
    const QJsonObject meta = readMeta(outDir);
    if (meta.isEmpty())
        return {};
    const QString stamp = meta.value(QStringLiteral("source_sha256")).toString();
    if (!isHex(stamp, 64))
        return {};
    const QString stampLower = stamp.toLower();
    if (!stampLower.startsWith(*nameStamp))
        return {};
    if (!sha.isEmpty() && stampLower != sha.toLower())
        return {};
    const QJsonValue framesVal = meta.value(QStringLiteral("frames"));
    if (!framesVal.isDouble() || framesVal.isBool())
        return {};
    const double fd = framesVal.toDouble();
    if (!std::isfinite(fd) || fd < 1.0 || fd > 2147483647.0
        || std::floor(fd) != fd)
        return {};
    if (framesOnDisk(outDir) != static_cast<int>(fd))
        return {};
    return meta;
}

bool isComplete(const QString &outDir, const QString &sha)
{
    return !completeMeta(outDir, sha).isEmpty();
}

QString currentGeneration(const QString &webm, const QString &videosDir,
                          const QString &frameseqRoot)
{
    const QString digest = sourceSha256(webm);
    if (digest.isEmpty())
        return QString();
    const QString outDir = clipOutDir(webm, videosDir, frameseqRoot, digest);
    const QJsonObject meta = completeMeta(outDir, digest);
    if (meta.isEmpty()
        || meta.value(QStringLiteral("encoder")).toString() != kEncoderDesc)
        return QString();
    return outDir;
}

QString legacyFramesDir(const QString &webm, const QString &videosDir,
                        const QString &frameseqRoot)
{
    const QString base = clipBaseDir(webm, videosDir, frameseqRoot);
    QDir dir(base);
    if (!dir.exists())
        return QString();
    const QStringList frames = dir.entryList(QStringList{QStringLiteral("f_*.webp")},
                                             QDir::Files, QDir::Name);
    return frames.isEmpty() ? QString() : base;
}

QList<QPair<QString, QString>> planClips(const QString &videosDir,
                                         const QString &frameseqRoot,
                                         const QStringList &folders)
{
    const QHash<QString, QStringList> generations = scanGenerations(frameseqRoot);
    QList<QPair<QString, QString>> plan;
    for (const QString &webm : hotWebms(videosDir, folders)) {
        const QString base = clipBaseDir(webm, videosDir, frameseqRoot);
        if (generations.contains(base)
            && !currentGeneration(webm, videosDir, frameseqRoot).isEmpty())
            continue;
        plan.append({webm, clipOutDir(webm, videosDir, frameseqRoot)});
    }
    std::sort(plan.begin(), plan.end(), [&videosDir](const auto &a, const auto &b) {
        const auto pa = supplyPriority(a.first, videosDir);
        const auto pb = supplyPriority(b.first, videosDir);
        if (pa.first != pb.first)
            return pa.first < pb.first;
        return pa.second < pb.second;
    });
    return plan;
}

// ---------------------------------------------------------------- 进程内配额/在用保护
namespace {
QMutex g_migrationLock;
QHash<QString, int> g_migrationUsed;
QMutex g_liveLock;
QSet<QString> g_live;
}  // namespace

QString migrationSlotKey(const QString &frameseqRoot)
{
    QString key = cleanAbs(frameseqRoot);
#ifdef Q_OS_WIN
    key = key.toLower();
#endif
    return key;
}

bool claimMigrationSlot(const QString &frameseqRoot, int limit)
{
    const QString key = migrationSlotKey(frameseqRoot);
    QMutexLocker locker(&g_migrationLock);
    const int used = g_migrationUsed.value(key, 0);
    if (used >= std::max(0, limit))
        return false;
    g_migrationUsed[key] = used + 1;
    return true;
}

void resetMigrationSlots()
{
    QMutexLocker locker(&g_migrationLock);
    g_migrationUsed.clear();
}

void protectGenerations(const QStringList &dirs)
{
    QSet<QString> fresh;
    for (const QString &dir : dirs) {
        if (!dir.isEmpty())
            fresh.insert(pathKey(dir));
    }
    if (fresh.isEmpty())
        return;
    QMutexLocker locker(&g_liveLock);
    g_live.unite(fresh);
}

QSet<QString> liveGenerations()
{
    QMutexLocker locker(&g_liveLock);
    return g_live;
}

void clearLiveGenerations()
{
    QMutexLocker locker(&g_liveLock);
    g_live.clear();
}

// ---------------------------------------------------------------- 退役 / 清扫
QString retiredMarker(const QString &genDir)
{
    return genDir + kRetiredMarkSuffix;
}

bool markRetired(const QString &genDir)
{
    const QString marker = retiredMarker(genDir);
    if (QFileInfo::exists(marker))
        return false;
    QJsonObject payload;
    payload.insert(QStringLiteral("generation"), QFileInfo(genDir).fileName());
    payload.insert(QStringLiteral("retired"), wallNow());
    QFile file(marker);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    return file.write(QJsonDocument(payload).toJson(QJsonDocument::Compact)) >= 0;
}

bool clearRetired(const QString &genDir)
{
    const QString marker = retiredMarker(genDir);
    if (!QFileInfo::exists(marker))
        return false;
    return QFile::remove(marker);
}

std::optional<double> retiredAgeSec(const QString &genDir, std::optional<double> now)
{
    const QFileInfo marker(retiredMarker(genDir));
    if (!marker.exists())
        return std::nullopt;
    const double stamp = static_cast<double>(marker.lastModified().toMSecsSinceEpoch())
                         / 1000.0;
    const double at = now.has_value() ? *now : wallNow();
    return std::max(0.0, at - stamp);
}

namespace {
QSet<QString> currentDirs(const QString &videosDir, const QString &frameseqRoot)
{
    QSet<QString> dirs;
    for (const QString &webm : hotWebms(videosDir, supplyFolders())) {
        const QString digest = sourceSha256(webm);
        if (digest.isEmpty())
            continue;
        dirs.insert(clipOutDir(webm, videosDir, frameseqRoot, digest));
    }
    return dirs;
}
}  // namespace

QStringList staleCurrentMarkers(const QString &videosDir, const QString &frameseqRoot)
{
    QStringList marked;
    const QHash<QString, QStringList> generations = scanGenerations(frameseqRoot);
    for (auto it = generations.constBegin(); it != generations.constEnd(); ++it) {
        for (const QString &gen : it.value()) {
            if (QFileInfo::exists(retiredMarker(gen)))
                marked.append(gen);
        }
    }
    if (marked.isEmpty())
        return {};
    const QSet<QString> current = currentDirs(videosDir, frameseqRoot);
    QStringList out;
    for (const QString &gen : marked) {
        if (current.contains(gen))
            out.append(gen);
    }
    return out;
}

QStringList clearCurrentMarkers(const QString &videosDir, const QString &frameseqRoot)
{
    QStringList cleared;
    for (const QString &gen : staleCurrentMarkers(videosDir, frameseqRoot)) {
        if (clearRetired(gen))
            cleared.append(gen);
    }
    return cleared;
}

QStringList pendingRetirements(const QString &videosDir, const QString &frameseqRoot,
                               double graceSec, std::optional<double> now)
{
    QStringList aged;
    const QHash<QString, QStringList> generations = scanGenerations(frameseqRoot);
    for (auto it = generations.constBegin(); it != generations.constEnd(); ++it) {
        for (const QString &gen : it.value()) {
            const auto age = retiredAgeSec(gen, now);
            if (age.has_value() && *age >= graceSec)
                aged.append(gen);
        }
    }
    if (aged.isEmpty())
        return {};
    const QSet<QString> keep = currentDirs(videosDir, frameseqRoot);
    const QSet<QString> live = liveGenerations();
    QStringList out;
    for (const QString &gen : aged) {
        if (!keep.contains(gen) && !live.contains(gen))
            out.append(gen);
    }
    return out;
}

QStringList sweepRetired(const QString &videosDir, const QString &frameseqRoot,
                         double graceSec, std::optional<double> now,
                         const std::function<bool()> &cancelled)
{
    clearCurrentMarkers(videosDir, frameseqRoot);
    QStringList removed;
    for (const QString &gen : pendingRetirements(videosDir, frameseqRoot, graceSec, now)) {
        if (stopped(cancelled))
            break;
        if (!removeGenerationBounded(gen, cancelled))
            continue;
        QFile::remove(retiredMarker(gen));
        removed.append(gen);
    }
    return removed;
}

QStringList retireSuperseded(const QString &webm, const QString &videosDir,
                             const QString &frameseqRoot, const QString &keepDir,
                             std::optional<double> now,
                             const std::function<bool()> &cancelled)
{
    const QString base = clipBaseDir(webm, videosDir, frameseqRoot);
    const QHash<QString, QStringList> generations = scanGenerations(frameseqRoot);
    const QString keep = cleanAbs(keepDir);
    for (const QString &gen : generations.value(base)) {
        if (gen != keep)
            markRetired(gen);
    }
    return sweepRetired(videosDir, frameseqRoot, kRetiredGraceSec, now, cancelled);
}

// ---------------------------------------------------------------- 失败退避 / 磁盘
QString backoffKey(const QString &webm, const QString &videosDir,
                   const QString &frameseqRoot)
{
    const QString base = clipBaseDir(webm, videosDir, frameseqRoot);
    return QDir(frameseqRoot).relativeFilePath(base).replace(QLatin1Char('\\'),
                                                            QLatin1Char('/'));
}

QMap<QString, QJsonObject> readBackoff(const QString &frameseqRoot)
{
    QMap<QString, QJsonObject> out;
    QFile file(QDir(frameseqRoot).filePath(kBackoffName));
    if (!file.open(QIODevice::ReadOnly))
        return out;
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject())
        return out;
    const QJsonValue clipsVal = doc.object().value(QStringLiteral("clips"));
    if (!clipsVal.isObject())
        return out;
    const QJsonObject clips = clipsVal.toObject();
    for (auto it = clips.constBegin(); it != clips.constEnd(); ++it) {
        if (it.value().isObject())
            out.insert(it.key(), it.value().toObject());
    }
    return out;
}

bool writeBackoff(const QString &frameseqRoot, const QMap<QString, QJsonObject> &table)
{
    const QString path = QDir(frameseqRoot).filePath(kBackoffName);
    if (table.isEmpty()) {
        if (!QFileInfo::exists(path))
            return true;
        return QFile::remove(path);
    }
    QJsonObject clips;
    for (auto it = table.constBegin(); it != table.constEnd(); ++it)
        clips.insert(it.key(), it.value());
    QJsonObject root;
    root.insert(QStringLiteral("version"), 1);
    root.insert(QStringLiteral("clips"), clips);
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    file.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    return file.commit();
}

double backoffRemaining(const QMap<QString, QJsonObject> &table, const QString &key,
                        std::optional<double> now)
{
    const auto it = table.constFind(key);
    if (it == table.constEnd())
        return 0.0;
    const QJsonValue retryVal = it.value().value(QStringLiteral("retry_after"));
    if (!retryVal.isDouble() || retryVal.isBool())
        return 0.0;
    const double retryAfter = retryVal.toDouble();
    if (!std::isfinite(retryAfter))
        return 0.0;
    const double at = now.has_value() ? *now : wallNow();
    return std::max(0.0, retryAfter - at);
}

double noteFailure(QMap<QString, QJsonObject> &table, const QString &key,
                   const QString &error, std::optional<double> now)
{
    const double stamp = now.has_value() ? *now : wallNow();
    int failures = 1;
    const auto it = table.constFind(key);
    if (it != table.constEnd()) {
        const QJsonValue f = it.value().value(QStringLiteral("failures"));
        if (f.isDouble() && !f.isBool())
            failures = static_cast<int>(f.toDouble()) + 1;
    }
    const int exp = std::min(std::max(failures - 1, 0), 32);
    const double delay = std::min(kBackoffBaseSec * std::pow(2.0, exp), kBackoffMaxSec);
    QJsonObject entry;
    entry.insert(QStringLiteral("failures"), failures);
    entry.insert(QStringLiteral("retry_after"), stamp + delay);
    entry.insert(QStringLiteral("error"), errorText(error).left(120));
    table.insert(key, entry);
    return delay;
}

bool noteSuccess(QMap<QString, QJsonObject> &table, const QString &key)
{
    return table.remove(key) > 0;
}

qint64 diskHeadroomBytes(const QString &webmPath, qint64 floor, qint64 factor)
{
    const QFileInfo info(webmPath);
    const qint64 size = info.exists() ? info.size() : 0;
    return std::max(floor, size * factor);
}

std::optional<qint64> diskFreeBytes(const QString &path)
{
    QString probe = cleanAbs(path);
    for (;;) {
        const QStorageInfo storage(probe);
        if (storage.isValid() && storage.isReady())
            return storage.bytesAvailable();
        const QString parent = QFileInfo(probe).absolutePath();
        if (parent == probe || parent.isEmpty())
            return std::nullopt;
        probe = parent;
    }
}

bool hasDiskHeadroom(const QString &frameseqRoot, const QString &webmPath)
{
    const std::optional<qint64> freeBytes = diskFreeBytes(frameseqRoot);
    if (!freeBytes.has_value())
        return true;
    return *freeBytes >= diskHeadroomBytes(webmPath);
}

// ---------------------------------------------------------------- 图像处理（白底反解 v6）
QImage unblendRgba(const QImage &image)
{
    if (image.isNull())
        return QImage();
    QImage out = toRgbaCopy(image);
    for (int y = 0; y < out.height(); ++y) {
        uchar *line = out.scanLine(y);
        for (int x = 0; x < out.width(); ++x) {
            uchar *p = line + x * 4;
            const int alpha = p[3];
            if (alpha < kUnblendMinAlpha || alpha >= kUnblendMaxAlpha)
                continue;
            const int white = 255 - alpha;
            const int denom = std::max(alpha, 1);
            for (int c = 0; c < 3; ++c) {
                const int value = ((static_cast<int>(p[c]) - white) * 255) / denom;
                p[c] = static_cast<uchar>(std::clamp(value, 0, 255));
            }
        }
    }
    return out;
}

int lumaBand(int red, int green, int blue)
{
    return (red * 299 + green * 587 + blue * 114) / 1000;
}

QImage erodeAlpha(const QImage &image, int px)
{
    if (image.isNull())
        return QImage();
    QImage out = toRgbaCopy(image);
    if (px <= 0)
        return out;
    const int w = out.width();
    const int h = out.height();
    std::vector<uchar> sourceAlpha(static_cast<size_t>(w) * h, 0);
    for (int y = 0; y < h; ++y) {
        const uchar *line = out.constScanLine(y);
        for (int x = 0; x < w; ++x)
            sourceAlpha[static_cast<size_t>(y) * w + x] = line[x * 4 + 3];
    }
    for (int y = 0; y < h; ++y) {
        uchar *line = out.scanLine(y);
        for (int x = 0; x < w; ++x) {
            int minA = 255;
            for (int dy = -px; dy <= px; ++dy) {
                const int yy = std::clamp(y + dy, 0, h - 1);
                for (int dx = -px; dx <= px; ++dx) {
                    const int xx = std::clamp(x + dx, 0, w - 1);
                    minA = std::min(minA, static_cast<int>(
                        sourceAlpha[static_cast<size_t>(yy) * w + xx]));
                }
            }
            line[x * 4 + 3] = static_cast<uchar>(minA);
        }
    }
    return out;
}

QImage floorFaintAlpha(const QImage &image)
{
    if (image.isNull())
        return QImage();
    QImage out = toRgbaCopy(image);
    for (int y = 0; y < out.height(); ++y) {
        uchar *line = out.scanLine(y);
        for (int x = 0; x < out.width(); ++x) {
            uchar *p = line + x * 4;
            if (p[3] == kFaintAlpha) {
                p[0] = 0;
                p[1] = 0;
                p[2] = 0;
                p[3] = 0;
            }
        }
    }
    return out;
}

QImage unblendV3(const QImage &image)
{
    QImage rectified = unblendRgba(image);
    if (rectified.isNull())
        return rectified;
    pullWhiteContamination(&rectified);
    return floorFaintAlpha(erodeAlpha(rectified));
}

// ---------------------------------------------------------------- 转换 / 供给
namespace {

bool writeMeta(const QString &outDir, const QString &webm, const QString &sha,
               double fps, int frames)
{
    QJsonObject meta;
    meta.insert(QStringLiteral("fps"), fps);
    meta.insert(QStringLiteral("source"), QFileInfo(webm).fileName());
    meta.insert(QStringLiteral("frames"), frames);
    meta.insert(QStringLiteral("encoder"), kEncoderDesc);
    meta.insert(QStringLiteral("unblend"), kUnblendMark);
    meta.insert(QStringLiteral("source_sha256"), sha);
    QSaveFile file(QDir(outDir).filePath(QStringLiteral("meta.json")));
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    file.write(QJsonDocument(meta).toJson(QJsonDocument::Indented));
    return file.commit();
}

QString publishGeneration(const QString &tmpDir, const QString &target)
{
    QString aside;
    if (QFileInfo::exists(target)) {
        aside = target + kReplaceSuffix;
        QString problem;
        if (!removePath(aside, &problem))
            return QStringLiteral("上次被替换的旧目标无法清理: %1").arg(problem);
        if (!renamePath(target, aside))
            return QStringLiteral("旧目标无法挪开: %1").arg(target);
    }
    if (!renamePath(tmpDir, target)) {
        QString reason = QStringLiteral("世代目录发布失败: %1").arg(target);
        if (!aside.isEmpty() && !renamePath(aside, target))
            qWarning().noquote() << "旧目标回滚失败，内容留在" << aside;
        return reason;
    }
    if (!aside.isEmpty())
        discardPath(aside);
    return QString();
}

}  // namespace

QPair<bool, QString> convertClip(const QString &webm, const QString &outDir,
                                 const ConvertOptions &options)
{
    const QString source = cleanAbs(webm);
    const QString target = cleanAbs(outDir);
    const QString digest = sourceSha256(source);
    if (digest.isEmpty())
        return {false, QStringLiteral("源 webm 不可读，无法确定身份")};
    const std::optional<QString> nameStamp = stampFromName(QFileInfo(target).fileName());
    if (!nameStamp.has_value() || !digest.startsWith(*nameStamp))
        return {false, QStringLiteral("输出目录名不是源身份的世代目录: %1（拒绝发布无戳缓存）")
                            .arg(QFileInfo(target).fileName())};
    if (!options.force) {
        const QJsonObject meta = completeMeta(target, digest);
        if (!meta.isEmpty()
            && meta.value(QStringLiteral("encoder")).toString() == kEncoderDesc)
            return {false, QString()};
    }
    if (!options.force && QFileInfo::exists(target)
        && liveGenerations().contains(target))
        return {false, QStringLiteral("世代目录在用（可能被活 clip 读取），不替换: %1")
                            .arg(QFileInfo(target).fileName())};
    if (stopped(options.cancelled))
        return {false, QString()};

    const QString tmpDir = target + kTmpSuffix;
    QString problem;
    if (!removePath(tmpDir, &problem))
        return {false, QStringLiteral("半成品目录无法清理: %1").arg(problem)};
    if (!QDir().mkpath(tmpDir))
        return {false, QStringLiteral("半成品目录无法创建: %1").arg(tmpDir)};
    if (stopped(options.cancelled)) {
        discardPath(tmpDir);
        return {false, QString()};
    }

    pet::media::WebmClip clip;
    QString decodeError;
    if (!clip.open(source, &decodeError)) {
        discardPath(tmpDir);
        if (stopped(options.cancelled))
            return {false, QString()};
        return {false, decodeError.isEmpty() ? QStringLiteral("解码器打开失败") : decodeError};
    }
    double fps = clip.info().fps;
    if (!(fps > 0.0) || fps > 240.0)
        fps = kDefaultFps;

    int frames = 0;
    QImage frame;
    for (;;) {
        if (stopped(options.cancelled)) {
            discardPath(tmpDir);
            return {false, QString()};
        }
        if (options.frameLimit > 0 && frames >= options.frameLimit)
            break;
        if (!clip.decodeNext(&frame))
            break;
        if (stopped(options.cancelled)) {
            discardPath(tmpDir);
            return {false, QString()};
        }
        const QImage processed = unblendV3(frame);
        if (processed.isNull()) {
            discardPath(tmpDir);
            return {false, QStringLiteral("帧处理失败")};
        }
        ++frames;
        const QString frameName = QStringLiteral("f_%1.webp")
                                      .arg(frames, 4, 10, QLatin1Char('0'));
        const QString finalPath = QDir(tmpDir).filePath(frameName);
        const QString partPath = finalPath + kFramePartSuffix;
        QFile::remove(partPath);
        bool wrote = false;
        QString writerError;
        {
            QImageWriter writer(partPath, QByteArrayLiteral("webp"));
            writer.setQuality(100);
            wrote = writer.write(processed);
            if (!wrote)
                writerError = writer.errorString();
        }
        if (!wrote) {
            QFile::remove(partPath);
            discardPath(tmpDir);
            return {false, QStringLiteral("帧编码失败 %1: %2")
                                .arg(frameName, writerError)};
        }
        QFile::remove(finalPath);
        if (!QFile::rename(partPath, finalPath)) {
            QFile::remove(partPath);
            discardPath(tmpDir);
            return {false, QStringLiteral("帧发布失败 %1").arg(frameName)};
        }
    }
    if (clip.hadError()) {
        discardPath(tmpDir);
        return {false, QStringLiteral("解码中途出错，丢弃本轮产物")};
    }
    if (stopped(options.cancelled)) {
        discardPath(tmpDir);
        return {false, QString()};
    }
    if (frames <= 0) {
        discardPath(tmpDir);
        return {false, QStringLiteral("未产出任何帧")};
    }
    if (sourceSha256(source) != digest) {
        discardPath(tmpDir);
        return {false, QStringLiteral("转换期间源身份已变，丢弃本轮产物（不发布戳与帧不符的世代）")};
    }
    if (!writeMeta(tmpDir, source, digest, fps, frames)) {
        discardPath(tmpDir);
        return {false, QStringLiteral("meta 写入失败")};
    }
    const QString publishError = publishGeneration(tmpDir, target);
    if (!publishError.isEmpty()) {
        discardPath(tmpDir);
        return {false, publishError};
    }
    return {true, QString()};
}

ProvisionReport provisionOnce(const QString &videosDir, const QString &frameseqRoot,
                              const ProvisionOptions &options)
{
    ProvisionReport report;
    if (provisionDisabled() || session::isSessionEnding())
        return report;
    const QString root = cleanAbs(frameseqRoot);
    if (root.isEmpty() || !QDir().mkpath(root))
        return report;
    QLockFile lock(QDir(root).filePath(kLockName));
    lock.setStaleLockTime(30000);
    if (!lock.tryLock(0)) {
        report.locked = true;
        return report;
    }
    auto finish = [&lock](ProvisionReport r) {
        lock.unlock();
        return r;
    };

    const QList<QPair<QString, QString>> plan = planClips(videosDir, root);
    if (plan.isEmpty() && pendingRetirements(videosDir, root).isEmpty()
        && staleCurrentMarkers(videosDir, root).isEmpty()) {
        report.idle = true;
        return finish(report);
    }
    report.retired += sweepRetired(videosDir, root, kRetiredGraceSec, std::nullopt,
                                   options.cancelled).size();

    const std::function<double()> clock =
        options.monotonicClock ? options.monotonicClock : monotonicNow;
    const std::function<double()> wall = options.wallClock ? options.wallClock : wallNow;
    const auto converter = [&options](const QString &webm, const QString &outDir,
                                      const std::function<bool()> &cancel) {
        if (options.converter)
            return options.converter(webm, outDir, cancel);
        ConvertOptions convertOptions;
        convertOptions.cancelled = cancel;
        return convertClip(webm, outDir, convertOptions);
    };
    QMap<QString, QJsonObject> backoff = readBackoff(root);
    const double started = clock();
    for (int index = 0; index < plan.size(); ++index) {
        if (stopped(options.cancelled))
            break;
        if (clock() - started >= options.roundSeconds) {
            report.budgetStopped = true;
            report.deferredBudget += plan.size() - index;
            break;
        }
        const QString webm = plan.at(index).first;
        const QString outDir = plan.at(index).second;
        const QString key = backoffKey(webm, videosDir, root);
        if (backoffRemaining(backoff, key, wall()) > 0.0) {
            ++report.deferredBackoff;
            continue;
        }
        if (!hasDiskHeadroom(root, webm)) {
            ++report.deferredDisk;
            continue;
        }
        if (!legacyFramesDir(webm, videosDir, root).isEmpty()) {
            if (!claimMigrationSlot(root, options.migrationClips)) {
                ++report.deferredBudget;
                continue;
            }
            ++report.migrations;
        }
        const auto result = converter(webm, outDir, options.cancelled);
        if (!result.second.isEmpty()) {
            ++report.failed;
            const double delay = noteFailure(backoff, key, result.second, wall());
            if (writeBackoff(root, backoff)) {
                qWarning().noquote() << QStringLiteral(
                                            "帧序列供给失败 %1: %2（%3s 内不再重试）")
                                            .arg(QFileInfo(webm).fileName(),
                                                 result.second.left(300))
                                            .arg(delay, 0, 'f', 0);
            } else {
                qWarning().noquote() << QStringLiteral(
                                            "帧序列供给失败 %1: %2；退避表写入失败（%3 不可写），"
                                            "本次退避未落盘：下次启动会立刻重试这个 clip")
                                            .arg(QFileInfo(webm).fileName(),
                                                 result.second.left(300),
                                                 QDir(root).filePath(kBackoffName));
            }
        } else if (result.first) {
            ++report.converted;
            if (noteSuccess(backoff, key))
                writeBackoff(root, backoff);
            report.retired += retireSuperseded(webm, videosDir, root, outDir,
                                               wall(), options.cancelled)
                                  .size();
        } else {
            ++report.skipped;
        }
    }
    if (report.budgetStopped) {
        qInfo().noquote() << QStringLiteral(
                                "帧序列供给本轮到起手上限 %1s 收手：已起手的 clip 会跑完"
                                "（不硬杀转换），实际墙钟可能超出该上限至多一个 clip 的转换时长；"
                                "余下 %2 个 clip 未起手，留到下次启动")
                                .arg(options.roundSeconds, 0, 'f', 0)
                                .arg(report.deferredBudget);
    }
    if (report.deferredDisk > 0) {
        qInfo().noquote() << QStringLiteral(
                                "帧序列供给因磁盘余量不足搁置 %1 个 clip（不转比写满盘好；"
                                "已转产物不删，余下留到下次启动）")
                                .arg(report.deferredDisk);
    }
    if (report.deferredBudget || report.deferredBackoff || report.deferredDisk) {
        qInfo().noquote() << QStringLiteral(
                                "帧序列供给本轮未跑完全部 clip：预算搁置 %1 个 / 退避搁置 %2 个"
                                "/ 磁盘搁置 %3 个（余下留到下次启动%4）")
                                .arg(report.deferredBudget)
                                .arg(report.deferredBackoff)
                                .arg(report.deferredDisk)
                                .arg(report.migrations > 0
                                         ? QStringLiteral("，本轮迁移配额已用")
                                         : QString());
    }
    return finish(report);
}

// ---------------------------------------------------------------- 后台 worker
FrameseqProvisionWorker::FrameseqProvisionWorker(QString videosDir,
                                                 QString frameseqRoot,
                                                 QObject *parent)
    : QThread(parent), m_videosDir(std::move(videosDir)),
      m_frameseqRoot(std::move(frameseqRoot))
{
}

void FrameseqProvisionWorker::cancel()
{
    m_cancel.store(true);
}

ProvisionReport FrameseqProvisionWorker::report() const
{
    return m_report;
}

void FrameseqProvisionWorker::run()
{
    ProvisionOptions options;
    options.cancelled = [this]() { return m_cancel.load() || session::isSessionEnding(); };
    try {
        m_report = provisionOnce(m_videosDir, m_frameseqRoot, options);
    } catch (...) {
        qDebug() << "帧序列供给线程异常结束";
    }
}

}  // namespace pet::frameseqprov
