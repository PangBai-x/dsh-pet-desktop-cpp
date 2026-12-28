#include "core/CharacterRoots.h"

#include "core/CharacterLibrary.h"
#include "core/CharacterPack.h"

#include <QDir>
#include <QDirIterator>
#include <QFileInfo>

namespace pet::charroots {

QStringList characterDirNames(const QString &characterId) {
    const QString cid = CharacterLibrary::canonicalId(characterId);
    QStringList names;
    if (!cid.isEmpty())
        names.append(cid);
    return names;
}

bool isUsableCharacterDir(const QString &characterDir) {
    const QDir dir(characterDir);
    if (!dir.exists())
        return false;
    // 传统 videos 树：递归找 webm / gif（旧版 rglob）。
    const QDir videos(dir.filePath(QStringLiteral("videos")));
    if (videos.exists()) {
        QDirIterator it(videos.absolutePath(),
                        QStringList{QStringLiteral("*.webm"), QStringLiteral("*.gif")},
                        QDir::Files, QDirIterator::Subdirectories);
        if (it.hasNext())
            return true;
    }
    // 角色包布局：`<id>/<version>-<variant>-<WxH>/character.json`。
    for (const QFileInfo &sub :
         dir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        if (QFileInfo::exists(QDir(sub.absoluteFilePath()).filePath(charpack::kIndexName)))
            return true;
    }
    return false;
}

}  // namespace pet::charroots
