// SPDX-License-Identifier: MIT
#include "core/ConfigWriteLock.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QThread>

#include <unordered_map>

#ifdef Q_OS_WIN
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace pet::configlock {
namespace {

QString lockFileName() {
    return QStringLiteral(".config-write.lock");
}

// 同线程同目录重入计数（内核锁在同进程第二句柄上也冲突，不能指望内核放行）。
std::unordered_map<QString, int> &threadReentry() {
    static thread_local std::unordered_map<QString, int> counts;
    return counts;
}

#ifdef Q_OS_WIN
bool tryKernelLock(HANDLE handle) {
    OVERLAPPED ov{};
    return LockFileEx(handle, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY,
                      0, 1, 0, &ov) != 0;
}

void kernelUnlock(HANDLE handle) {
    OVERLAPPED ov{};
    UnlockFileEx(handle, 0, 1, 0, &ov);
}
#else
bool tryKernelLock(int fd) {
    return ::flock(fd, LOCK_EX | LOCK_NB) == 0;
}

void kernelUnlock(int fd) {
    ::flock(fd, LOCK_UN);
}
#endif

}  // namespace

QString lockPath(const QString &dataDir) {
    return QDir(dataDir).filePath(lockFileName());
}

bool Guard::acquire(const QString &dataDir, int timeoutMs, QString *error) {
    if (m_held)
        return true;
    const QString path = lockPath(dataDir);
    if (path.isEmpty()) {
        if (error != nullptr)
            *error = QStringLiteral("配置目录为空，无法加锁");
        return false;
    }
    auto &counts = threadReentry();
    if (counts[path] > 0) {
        ++counts[path];
        m_path = path;
        m_held = true;
        return true;
    }
    if (!QDir().mkpath(dataDir)) {
        if (error != nullptr)
            *error = QStringLiteral("无法创建配置目录：%1").arg(dataDir);
        return false;
    }

#ifdef Q_OS_WIN
    HANDLE handle = CreateFileW(reinterpret_cast<const wchar_t *>(path.utf16()),
                                GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        if (error != nullptr)
            *error = QStringLiteral("无法打开配置写锁文件：%1").arg(path);
        return false;
    }
#else
    const int fd = ::open(QFile::encodeName(path).constData(), O_CREAT | O_RDWR, 0666);
    if (fd < 0) {
        if (error != nullptr)
            *error = QStringLiteral("无法打开配置写锁文件：%1").arg(path);
        return false;
    }
#endif

    QElapsedTimer timer;
    timer.start();
    bool locked = false;
    const int budget = qMax(0, timeoutMs);
    for (;;) {
#ifdef Q_OS_WIN
        locked = tryKernelLock(handle);
#else
        locked = tryKernelLock(fd);
#endif
        if (locked || timer.elapsed() >= budget)
            break;
        QThread::msleep(kPollIntervalMs);
    }
    if (!locked) {
#ifdef Q_OS_WIN
        CloseHandle(handle);
#else
        ::close(fd);
#endif
        if (error != nullptr)
            *error = QStringLiteral("等待配置目录写锁超时（%1 ms）：%2").arg(budget).arg(path);
        return false;
    }

#ifdef Q_OS_WIN
    m_handle = handle;
#else
    m_fd = fd;
#endif
    m_path = path;
    m_held = true;
    counts[path] = 1;
    return true;
}

void Guard::release() {
    if (!m_held)
        return;
    auto &counts = threadReentry();
    const auto it = counts.find(m_path);
    if (it != counts.end() && it->second > 1) {
        --it->second;
    } else {
        if (it != counts.end())
            counts.erase(it);
#ifdef Q_OS_WIN
        if (m_handle != nullptr) {
            kernelUnlock(static_cast<HANDLE>(m_handle));
            CloseHandle(static_cast<HANDLE>(m_handle));
            m_handle = nullptr;
        }
#else
        if (m_fd >= 0) {
            kernelUnlock(m_fd);
            ::close(m_fd);
            m_fd = -1;
        }
#endif
    }
    m_held = false;
    m_path.clear();
}

bool readJsonObject(const QString &path, QJsonObject *out, bool *exists, QString *error) {
    if (exists != nullptr)
        *exists = false;
    QFile file(path);
    if (!file.exists())
        return true;  // 文件不存在是合法状态，由 *exists 告知调用方
    if (!file.open(QIODevice::ReadOnly)) {
        if (error != nullptr)
            *error = QStringLiteral("无法读取配置文件 %1：%2").arg(path, file.errorString());
        return false;
    }
    QJsonParseError parseError{};
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
        if (error != nullptr)
            *error = QStringLiteral("配置文件不是合法 JSON 对象 %1：%2")
                         .arg(path, parseError.errorString());
        return false;
    }
    if (exists != nullptr)
        *exists = true;
    if (out != nullptr)
        *out = doc.object();
    return true;
}

QJsonObject mergeConfigChanges(const QJsonObject &baseline, const QJsonObject &local,
                               const QJsonObject &latest) {
    QJsonObject merged = latest;
    for (auto it = baseline.constBegin(); it != baseline.constEnd(); ++it) {
        if (!local.contains(it.key()))
            merged.remove(it.key());  // 本次会话显式删除的键
    }
    for (auto it = local.constBegin(); it != local.constEnd(); ++it) {
        const QJsonValue base = baseline.value(it.key());
        if (!baseline.contains(it.key()) || base != it.value())
            merged.insert(it.key(), it.value());  // 本次会话改动过的键（冲突以本地为准）
    }
    return merged;
}

}  // namespace pet::configlock
