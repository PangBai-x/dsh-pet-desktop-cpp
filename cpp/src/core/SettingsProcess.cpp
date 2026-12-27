#include "core/SettingsProcess.h"

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QProcess>
#include <QProcessEnvironment>
#include <QSaveFile>

namespace pet::settingsprocess {

QString lockPath(const QString &dataDir) {
    return QDir(dataDir).filePath(QStringLiteral("settings.lock"));
}

QString commandPath(const QString &dataDir) {
    return QDir(dataDir).filePath(QStringLiteral("settings-command.json"));
}

std::unique_ptr<QLockFile> acquireLock(const QString &dataDir) {
    auto lock = std::make_unique<QLockFile>(lockPath(dataDir));
    lock->setStaleLockTime(0);
    if (!lock->tryLock(200))
        return nullptr;
    return lock;
}

bool isRunning(const QString &dataDir) {
    auto lock = acquireLock(dataDir);
    if (lock == nullptr)
        return true;  // 别人持锁
    lock->unlock();   // 本调用自己拿到 = 没人占着，立刻释放
    return false;
}

bool writeCommand(const QString &dataDir, const QString &command) {
    if (command.isEmpty())
        return false;
    QJsonObject root;
    root.insert(QStringLiteral("command"), command);
    const QByteArray body = QJsonDocument(root).toJson(QJsonDocument::Compact);
    QSaveFile file(commandPath(dataDir));
    if (!file.open(QIODevice::WriteOnly) || file.write(body) != body.size())
        return false;
    return file.commit();
}

QString consumeCommand(const QString &dataDir) {
    const QString path = commandPath(dataDir);
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return QString();
    const QByteArray body = file.readAll();
    file.close();
    QFile::remove(path);
    const QJsonObject root = QJsonDocument::fromJson(body).object();
    return root.value(QStringLiteral("command")).toString();
}

bool launchDetached(const QString &program, const QStringList &arguments,
                    const QString &workingDir,
                    const QHash<QString, QString> &extraEnv) {
    if (program.isEmpty())
        return false;
    QProcess process;
    process.setProgram(program);
    process.setArguments(arguments);
    if (!workingDir.isEmpty())
        process.setWorkingDirectory(workingDir);
    if (!extraEnv.isEmpty()) {
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        for (auto it = extraEnv.constBegin(); it != extraEnv.constEnd(); ++it)
            env.insert(it.key(), it.value());
        process.setProcessEnvironment(env);
    }
    return process.startDetached();
}

}  // namespace pet::settingsprocess
