#pragma once

#include <QString>
#include <QStringList>

namespace pet::charroots {

/// 该角色在角色根下使用的目录名。
QStringList characterDirNames(const QString &characterId);

/// 角色目录是否可用（M4-T93；旧版 `catalog.list_available_characters` 口径）：
/// `videos/` 下（递归）有 webm / gif，或任一子目录有 `character.json` 包索引。
/// `characterDir` = 角色根下的 `<id>` 目录。
bool isUsableCharacterDir(const QString &characterDir);

}  // namespace pet::charroots
