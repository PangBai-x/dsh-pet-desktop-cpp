#pragma once

#include <QJsonObject>
#include <QString>
#include <QStringList>

#include "core/Config.h"

class QDir;

namespace pet {

/// 配置 JSON 归一化与容错解析（供 `cpp-config.json` 读写与设置页导入导出共用）。
/// 自 4.5.2 起 C++ 版为全新独立产品，不再扫描或导入旧 Python 版目录。
namespace legacy {

/// 已知可导入键清单（= `Config::toJson` 写出的顶层键；嵌套 `chat` / `file_interpret`
/// 各算一个顶层键）。
QStringList knownKeys();

/// 旧版配置 root 预处理：展平嵌套 dict（menu_easter_egg / proactive_screen）并把
/// 旧版 0.0–1.0 的 click_sound_volume 换算为 C++ 的 0–100。幂等；C++ 自己的导出
/// （无 version 键）不会被误换算。
QJsonObject prepareImportRoot(const QJsonObject &raw);

/// 与旧 config.json 同目录的 `config-slot-0.json` 路径（不存在则返回空）。
QString slotProfilePathForConfig(const QString &configPath);

/// 用与 `cpp-config.json` 完全同一套容错解析（`Config::fromJson`）读旧 config.json：
/// 缺键保默认、脏值夹取、未知键一律忽略。`importedKeys` / `ignoredKeys` 可空，带回
/// 顶层键数统计（imported = 旧文件里出现的可导入键数；ignored = 其余顶层键数）。
Config importConfig(const QJsonObject &legacyRoot,
                    int *importedKeys = nullptr, int *ignoredKeys = nullptr);

/// 带旧版每宠档案 `config-slot-0.json` 的导入：在 legacyRoot 基础上用 slot0 的
/// 每宠偏好（含位置/朝向/角色/音量）覆盖同名键，再走同一套 Config::fromJson 清洗。
Config importConfig(const QJsonObject &legacyRoot, const QJsonObject &legacySlot0,
                    int *importedKeys = nullptr, int *ignoredKeys = nullptr);

}  // namespace legacy
}  // namespace pet
