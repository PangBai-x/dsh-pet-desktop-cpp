#include "core/SelfTalkVoice.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>

#include "core/ClickTalk.h"
#include "core/LocalEmotionTts.h"

namespace pet::selftalkvoice {

QString edgeCachePath(const QString &cacheDir, const QString &text,
                      const EdgeTtsOptions &options) {
    const QString trimmed = text.trimmed();
    if (cacheDir.isEmpty() || trimmed.isEmpty())
        return QString();
    return QDir(cacheDir).filePath(QStringLiteral("edge-%1.mp3")
                                       .arg(EdgeTts::cacheKey(trimmed, options)));
}

QString classicCachePath(const QString &cacheDir, const QString &text,
                         const QString &ext) {
    const QString trimmed = text.trimmed();
    if (cacheDir.isEmpty() || trimmed.isEmpty())
        return QString();
    const QString name = QString::fromLatin1(
        QCryptographicHash::hash(trimmed.toUtf8(), QCryptographicHash::Md5).toHex().left(16));
    return QDir(cacheDir).filePath(
        QStringLiteral("self_talk_voice/%1.%2").arg(name, ext));
}

bool isCached(const QString &cacheDir, const QString &text, const EdgeTtsOptions &options) {
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty())
        return false;
    const QFileInfo edge(edgeCachePath(cacheDir, trimmed, options));
    if (edge.isFile() && edge.size() > 0)
        return true;
    return isClassicCached(cacheDir, trimmed);
}

bool isClassicCached(const QString &cacheDir, const QString &text) {
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty())
        return false;
    const QString classic = classicCachePath(cacheDir, trimmed);
    if (classic.isEmpty())
        return false;
    const QFileInfo info(classic);
    const QDir dir = info.dir();
    const QString stem = info.completeBaseName();
    const QFileInfoList candidates =
        dir.entryInfoList({stem + QStringLiteral(".*")}, QDir::Files | QDir::Hidden);
    for (const QFileInfo &candidate : candidates) {
        if (LocalEmotionTts::hasPlayableAudio(candidate.absoluteFilePath()))
            return true;
    }
    return false;
}

QStringList pendingLines(const QString &cacheDir, const QStringList &globalTexts,
                         const QJsonObject &profiles, const EdgeTtsOptions &options) {
    QStringList pending;
    for (const QString &line : clicktalk::collectAllLines(globalTexts, profiles)) {
        if (!isCached(cacheDir, line, options))
            pending.append(line);
    }
    return pending;
}

QStringList pendingClassicLines(const QString &cacheDir, const QStringList &globalTexts,
                                const QJsonObject &profiles) {
    QStringList pending;
    for (const QString &line : clicktalk::collectAllLines(globalTexts, profiles)) {
        if (!isClassicCached(cacheDir, line))
            pending.append(line);
    }
    return pending;
}

}  // namespace pet::selftalkvoice
