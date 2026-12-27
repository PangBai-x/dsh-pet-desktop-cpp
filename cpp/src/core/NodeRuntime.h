#pragma once

#include <QHash>
#include <QString>
#include <QStringList>

namespace pet::noderuntime {

/// 统一 Node 工具发现（移植自旧版 `pet/node_runtime.py`）。
///
/// 桌宠可能由 Finder / Explorer / 开机自启拉起，继承到的 PATH 往往不完整：
/// macOS .app 环境极简；Windows 进程环境块是登录时缓存，用户刚装的
/// nvm-windows / pnpm / Volta 目录不在里面。这里补出「增强 PATH」与全局
/// node_modules 根目录，供 DSH 桥接定位 pnpm / node / dsh。
///
/// 顺序语义：POSIX 额外目录前置（Finder 极简 PATH 场景）；Windows 进程 PATH
/// 优先，注册表 PATH 与包管理器目录追加在后（不劫持用户 nvm 版本选择）。

QString envGet(const QHash<QString, QString> &env, const QString &name);
QString expandWindowsVars(const QString &value, const QHash<QString, QString> &env,
                          int maxPasses = 3);
QStringList splitPathEntries(const QString &value, const QHash<QString, QString> &env,
                             QChar separator);
QStringList dedupePathEntries(const QStringList &entries, bool caseInsensitive);

/// 各平台应补进 PATH 且真实存在的包管理器 / 版本管理器目录。
QStringList windowsExtraBinDirs(const QHash<QString, QString> &env, const QString &home);
QStringList posixExtraBinDirs(const QHash<QString, QString> &env, const QString &home);

/// 静态 / 真实存在的全局 node_modules 根目录（npm / pnpm / nvm / volta / fnm / bun）。
QStringList staticNodeModulesRoots(const QHash<QString, QString> &env, const QString &home,
                                   bool windows);
QStringList globalNodeModulesRoots(const QHash<QString, QString> &env, const QString &home,
                                   bool windows);

/// 纯函数增强 PATH：`env` 为进程环境，`registryEnv` / `registryPathEntries`
/// 为（Windows）注册表最新环境值与展开后的 PATH 条目。返回去重后的条目表 /
/// 以平台分隔符拼接的字符串。
QStringList augmentedPathEntries(const QHash<QString, QString> &env, const QString &home,
                                 bool windows,
                                 const QHash<QString, QString> &registryEnv = {},
                                 const QStringList &registryPathEntries = {});
QString augmentedPathJoined(const QHash<QString, QString> &env, const QString &home,
                            bool windows,
                            const QHash<QString, QString> &registryEnv = {},
                            const QStringList &registryPathEntries = {});

/// 当前进程环境 / 平台判定。
QHash<QString, QString> processEnv();
bool isWindows();

/// 从 Windows 注册表读取最新环境变量（非 Windows 返回空）。
QHash<QString, QString> windowsRegistryEnv();
QStringList windowsRegistryPathEntries();

/// 当前进程可直接使用的增强 PATH 条目 / 拼接字符串（Windows 读注册表）。
QStringList augmentedPathEntries();
QString augmentedPath();

}  // namespace pet::noderuntime
