#pragma once

#include <QHash>
#include <QString>
#include <QStringList>
#include <memory>

class QLockFile;

namespace pet::settingsprocess {

/// 设置页独立进程（旧版 `settings_process_isolation`）：锁、指令通道与分离启动。
/// 与桌宠主进程的 `instance.lock` 分开：设置窗读写 `cpp-config.json` 落盘即生效，
/// 主进程经既有 ConfigWatcher 热重载；「恢复默认」等运行态动作另走指令文件，
/// 由主进程消费即删（旧版 D12 口径）。

QString lockPath(const QString &dataDir);
QString commandPath(const QString &dataDir);

/// 持有独立设置进程锁（单实例，stale=0）；拿不到返回 nullptr。
std::unique_ptr<QLockFile> acquireLock(const QString &dataDir);
/// 主进程侧判断设置进程是否已在跑（只探测，不长期持锁）。
bool isRunning(const QString &dataDir);

/// 写指令给主进程（消费即删；成功返回 true）。
bool writeCommand(const QString &dataDir, const QString &command);
/// 取走并删除一条指令；没有返回空串。
QString consumeCommand(const QString &dataDir);

/// 与父进程生命周期解耦地启动独立设置进程。``extraEnv`` 追加到系统环境
/// （旧版拉起设置进程时透传 DSH_PET_FEATURE_SNAPSHOT 冻结快照）。
bool launchDetached(const QString &program, const QStringList &arguments,
                    const QString &workingDir,
                    const QHash<QString, QString> &extraEnv = {});

}  // namespace pet::settingsprocess
