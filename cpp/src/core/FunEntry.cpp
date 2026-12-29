#include "core/FunEntry.h"

#include <QDir>
#include <QFileInfo>

namespace pet {
namespace funentry {

namespace {

const QStringList kImageFilters = {
    QStringLiteral("*.png"),  QStringLiteral("*.jpg"), QStringLiteral("*.jpeg"),
    QStringLiteral("*.webp"), QStringLiteral("*.gif"), QStringLiteral("*.bmp"),
};

const QString kDafeiyuPool = QStringLiteral("big_blue_fat_fish");
const QString kXiaokePool = QStringLiteral("xiaoke");
const QString kOtherPool = QStringLiteral("other");
const QString kGeneralPool = QStringLiteral("General");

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

bool isDafeiyuFamily(const QString &cid) {
    return cid.startsWith(QStringLiteral("dafeiyu")) || cid == QLatin1String("shenshen");
}

bool isXiaokeFamily(const QString &cid) {
    return cid.startsWith(QStringLiteral("xiaoke"));
}

bool samePath(const QString &a, const QString &b) {
    return QDir::cleanPath(a).compare(QDir::cleanPath(b), Qt::CaseInsensitive) == 0;
}

/// 默认值（空 / General / 旧默认 big_blue_fat_fish）→ 按角色自动分流；
/// 其余值 = 用户显式自定义目录（只认该目录）。
bool isAutoPoolValue(const QString &value, const QString &assetsRoot) {
    const QString v = value.trimmed();
    if (v.isEmpty())
        return true;
    const QString lower = v.toLower();
    if (lower == QLatin1String("assets/general") || lower == QLatin1String("general"))
        return true;
    if (lower == QLatin1String("assets/big_blue_fat_fish")
        || lower == QLatin1String("big_blue_fat_fish"))
        return true;
    if (!assetsRoot.isEmpty()) {
        if (samePath(v, QDir(assetsRoot).filePath(kGeneralPool))
            || samePath(v, QDir(assetsRoot).filePath(kDafeiyuPool)))
            return true;
    }
    return false;
}

}  // namespace

QString builtinAvatarPath(const QString &assetsDir) {
    return QDir(assetsDir).filePath(QStringLiteral("big_blue_fat_fish/ojingjing.jpg"));
}

QString legacyGlobalPoolPath(const QString &assetsRoot) {
    return QDir(assetsRoot).filePath(kDafeiyuPool);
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
    const QString builtin = QDir(assetsRoot).filePath(kDafeiyuPool);
    const QString text = value.trimmed();
    if (text.isEmpty())
        return builtin;
    const QString resolved = resolveFunAsset(text, assetsRoot, QString());
    if (!resolved.isEmpty())
        return resolved;
    const QString byBase = QDir(assetsRoot).filePath(QFileInfo(text).fileName());
    return QFileInfo::exists(byBase) ? byBase : builtin;
}

QString characterPoolName(const QString &characterId) {
    const QString cid = canonicalCharacterId(characterId);
    if (isDafeiyuFamily(cid))
        return kDafeiyuPool;
    if (isXiaokeFamily(cid))
        return kXiaokePool;
    return kOtherPool;
}

QString characterFamilyName(const QString &characterId) {
    const QString cid = canonicalCharacterId(characterId);
    if (isDafeiyuFamily(cid))
        return QStringLiteral("dafeiyu");
    if (isXiaokeFamily(cid))
        return QStringLiteral("xiaoke");
    return cid;
}

QString characterPoolDir(const QString &assetsRoot, const QString &characterId) {
    return QDir(assetsRoot).filePath(characterPoolName(characterId));
}

QString generalPoolDir(const QString &assetsRoot) {
    return QDir(assetsRoot).filePath(kGeneralPool);
}

QString otherPoolDir(const QString &assetsRoot) {
    return QDir(assetsRoot).filePath(kOtherPool);
}

QStringList characterImageDirs(const QString &value, const QString &assetsRoot,
                               const QString &characterId) {
    // 显式自定义的非默认目录：只认它；失效返回空（纯文本），绝不跨角色回落。
    if (!isAutoPoolValue(value, assetsRoot)) {
        const QString custom = resolveFunAsset(value, assetsRoot, QString());
        if (!custom.isEmpty() && QFileInfo(custom).isDir())
            return {custom};
        return {};
    }
    const QString pool = characterPoolDir(assetsRoot, characterId);
    const QString general = generalPoolDir(assetsRoot);
    const QString other = otherPoolDir(assetsRoot);
    QStringList dirs;
    if (!firstImageIn(pool).isEmpty())
        dirs << pool;
    if (!firstImageIn(general).isEmpty() && !dirs.contains(general))
        dirs << general;
    if (dirs.isEmpty() && !firstImageIn(other).isEmpty() && !dirs.contains(other))
        dirs << other;
    return dirs;
}

QString characterImageDir(const QString &value, const QString &assetsRoot,
                          const QString &characterId) {
    const QStringList dirs = characterImageDirs(value, assetsRoot, characterId);
    return dirs.isEmpty() ? QString() : dirs.first();
}

QString characterAvatarPath(const QString &value, const QString &assetsRoot,
                            const QString &characterId) {
    const QString legacyAvatar = legacyGlobalAvatarPath(assetsRoot);
    const QString text = value.trimmed();
    const bool legacyDefault =
        text.isEmpty()
        || text.compare(QStringLiteral("assets/big_blue_fat_fish/ojingjing.jpg"),
                        Qt::CaseInsensitive) == 0
        || text.compare(QStringLiteral("big_blue_fat_fish/ojingjing.jpg"),
                        Qt::CaseInsensitive) == 0
        || samePath(text, legacyAvatar);
    if (!legacyDefault) {
        const QString custom = resolveFunAsset(text, assetsRoot, QString());
        if (!custom.isEmpty() && QFileInfo(custom).isFile())
            return custom;
    }
    const QString cid = canonicalCharacterId(characterId);
    // dafeiyu 系保持既有头像 ojingjing.jpg 观感。
    if (isDafeiyuFamily(cid) && QFileInfo::exists(legacyAvatar))
        return legacyAvatar;
    const QStringList dirs = characterImageDirs(QString(), assetsRoot, characterId);
    for (const QString &dir : dirs) {
        const QString first = firstImageIn(dir);
        if (!first.isEmpty())
            return first;
    }
    const QString preview = QDir(assetsRoot).filePath(
        QStringLiteral("pack_previews/") + characterFamilyName(characterId)
        + QStringLiteral(".png"));
    if (QFileInfo::exists(preview))
        return preview;
    // 最后兜底用产品全局图标，绝不取其它角色的头像/素材。
    return QDir(assetsRoot).filePath(QStringLiteral("icon.ico"));
}

}  // namespace funentry
}  // namespace pet
