#include "core/FunEntry.h"

#include "core/CharacterPack.h"

#include <QDir>
#include <QFileInfo>

namespace pet {
namespace funentry {

namespace {

const QStringList kImageFilters = {
    QStringLiteral("*.png"),  QStringLiteral("*.jpg"), QStringLiteral("*.jpeg"),
    QStringLiteral("*.webp"), QStringLiteral("*.gif"), QStringLiteral("*.bmp"),
};

QString firstImageIn(const QString &directory) {
    if (directory.isEmpty())
        return {};
    const QFileInfoList entries = QDir(directory).entryInfoList(
        kImageFilters, QDir::Files, QDir::Name | QDir::LocaleAware);
    for (const QFileInfo &entry : entries) {
        if (entry.isFile() && entry.exists())
            return entry.absoluteFilePath();
    }
    return {};
}

QString canonicalCharacterId(const QString &characterId) {
    const QString id = characterId.trimmed().toLower();
    return id.isEmpty() ? QStringLiteral("dafeiyu") : id;
}

bool isLegacyGlobalPool(const QString &value, const QString &legacyPath) {
    const QString v = value.trimmed();
    return v.isEmpty() || v == QStringLiteral("assets/big_blue_fat_fish")
           || v == QStringLiteral("big_blue_fat_fish") || v == legacyPath
           || QDir::cleanPath(v) == QDir::cleanPath(legacyPath);
}

}  // namespace

QString builtinAvatarPath(const QString &assetsDir) {
    return QDir(assetsDir).filePath(QStringLiteral("big_blue_fat_fish/ojingjing.jpg"));
}

QString legacyGlobalPoolPath(const QString &assetsRoot) {
    return QDir(assetsRoot).filePath(QStringLiteral("big_blue_fat_fish"));
}

QString legacyGlobalAvatarPath(const QString &assetsRoot) {
    return QDir(assetsRoot).filePath(QStringLiteral("big_blue_fat_fish/ojingjing.jpg"));
}

QString resolveFunAsset(const QString &value, const QString &assetsRoot,
                        const QString &fallback) {
    const QString text = value.trimmed();
    if (text.isEmpty())
        return fallback;
    const QFileInfo info(text);
    if (info.isAbsolute())
        return info.exists() ? text : fallback;
    const QDir assets(assetsRoot);
    const QString direct = assets.filePath(text);
    if (QFileInfo::exists(direct))
        return direct;
    const QString repoRoot = QDir::cleanPath(assets.filePath(QStringLiteral("..")));
    const QString fromRepo = QDir(repoRoot).filePath(text);
    if (QFileInfo::exists(fromRepo))
        return fromRepo;
    return fallback;
}

QString resolveImageDir(const QString &value, const QString &assetsRoot) {
    const QString builtin = QDir(assetsRoot).filePath(QStringLiteral("big_blue_fat_fish"));
    const QString text = value.trimmed();
    if (text.isEmpty())
        return builtin;
    const QString resolved = resolveFunAsset(text, assetsRoot, QString());
    if (!resolved.isEmpty())
        return resolved;
    const QString byBase = QDir(assetsRoot).filePath(QFileInfo(text).fileName());
    return QFileInfo::exists(byBase) ? byBase : builtin;
}

QString characterImageDir(const QString &value, const QString &assetsRoot,
                          const QString &userDataRoot, const QString &characterId) {
    const QString legacy = legacyGlobalPoolPath(assetsRoot);
    // 用户显式自定义目录（非旧全局 dafeiyu 池）仍尊重；失效则纯文本，绝不跨角色回落。
    if (!isLegacyGlobalPool(value, legacy)) {
        const QString custom = resolveFunAsset(value, assetsRoot, QString());
        return (!custom.isEmpty() && QFileInfo(custom).isDir()) ? custom : QString();
    }
    const QString cid = canonicalCharacterId(characterId);
    QStringList candidates;
    if (!userDataRoot.isEmpty()) {
        const QString base = QDir(userDataRoot).filePath(QStringLiteral("characters/") + cid);
        const QString pack = charpack::activeVersionDir(base);
        if (!pack.isEmpty()) {
            candidates << QDir(pack).filePath(QStringLiteral("artwork"))
                       << QDir(pack).filePath(QStringLiteral("images"));
        }
        candidates << QDir(base).filePath(QStringLiteral("artwork"))
                   << QDir(base).filePath(QStringLiteral("images"));
    }
    if (!assetsRoot.isEmpty()) {
        const QString base = QDir(assetsRoot).filePath(QStringLiteral("characters/") + cid);
        candidates << QDir(base).filePath(QStringLiteral("artwork"))
                   << QDir(base).filePath(QStringLiteral("images"))
                   << QDir(base).filePath(QStringLiteral("fun"));
        // 旧全局 big_blue_fat_fish 图池只属于 dafeiyu；xiaoke 等不回落到这里。
        if (cid == QLatin1String("dafeiyu"))
            candidates << legacy;
    }
    for (const QString &candidate : candidates) {
        if (!firstImageIn(candidate).isEmpty())
            return candidate;
    }
    return {};
}

QString characterAvatarPath(const QString &value, const QString &assetsRoot,
                            const QString &userDataRoot, const QString &characterId) {
    const QString legacyAvatar = legacyGlobalAvatarPath(assetsRoot);
    const QString text = value.trimmed();
    const bool legacyDefault =
        text.isEmpty() || text == QStringLiteral("assets/big_blue_fat_fish/ojingjing.jpg")
        || text == legacyAvatar;
    if (!legacyDefault) {
        const QString custom = resolveFunAsset(text, assetsRoot, QString());
        if (!custom.isEmpty() && QFileInfo(custom).isFile())
            return custom;
    }
    const QString cid = canonicalCharacterId(characterId);
    // dafeiyu 保持既有头像 ojingjing.jpg，不因排序变化改观感。
    if (cid == QLatin1String("dafeiyu")) {
        const QString classic = legacyGlobalAvatarPath(assetsRoot);
        if (QFileInfo::exists(classic))
            return classic;
    }
    const QString first = firstImageIn(
        characterImageDir(QString(), assetsRoot, userDataRoot, cid));
    if (!first.isEmpty())
        return first;
    const QString preview =
        QDir(assetsRoot).filePath(QStringLiteral("pack_previews/") + cid + QStringLiteral(".png"));
    if (QFileInfo::exists(preview))
        return preview;
    // 最后兜底用产品全局图标，绝不取其它角色的头像/素材。
    return QDir(assetsRoot).filePath(QStringLiteral("icon.ico"));
}

}  // namespace funentry
}  // namespace pet
