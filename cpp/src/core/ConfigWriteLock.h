// SPDX-License-Identifier: MIT
#pragma once

#include <QJsonObject>
#include <QString>

namespace pet::configlock {

/// 目录级跨进程短时写锁（旧版 `pet/config_write_lock.py` G1a）：
/// 锁文件 `.config-write.lock` 永不删除（删文件会在新 inode 上绕过互斥），
/// 同一线程同一目录允许重入计数；同进程不同线程 / 不同进程都走内核真竞争。
inline constexpr int kDefaultTimeoutMs = 5000;
inline constexpr int kPollIntervalMs = 20;

QString lockPath(const QString &dataDir);

class Guard {
public:
    Guard() = default;
    ~Guard() { release(); }
    Guard(const Guard &) = delete;
    Guard &operator=(const Guard &) = delete;

    /// 在 `timeoutMs` 内获取目录写锁；超时返回 false（绝不降级为无锁写入）。
    bool acquire(const QString &dataDir, int timeoutMs = kDefaultTimeoutMs,
                 QString *error = nullptr);
    void release();
    bool isHeld() const { return m_held; }

private:
    QString m_path;
    bool m_held = false;
#ifdef Q_OS_WIN
    void *m_handle = nullptr;
#else
    int m_fd = -1;
#endif
};

/// 读盘并校验是否为可信 JSON 对象（用于锁内重读合并）；
/// `ok=false` 表示文件不存在或不可读，`valid=false` 表示存在但损坏/非对象。
bool readJsonObject(const QString &path, QJsonObject *out, bool *exists, QString *error = nullptr);

/// 三路合并：以盘上 `latest` 为底，只把 `local` 相对 `baseline` 的改动叠上去；
/// 本地删除的键同步从 `latest` 移除；同键冲突以 `local` 为准（最后成功提交者优先）。
QJsonObject mergeConfigChanges(const QJsonObject &baseline, const QJsonObject &local,
                               const QJsonObject &latest);

}  // namespace pet::configlock
