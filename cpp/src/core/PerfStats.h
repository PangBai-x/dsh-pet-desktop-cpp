#pragma once

#include <QHash>
#include <QJsonObject>
#include <QString>

#include <atomic>

namespace pet::perfstats {

/// 单指标累计：count = 次数，total = 累计值（计时打点为秒）。
struct Stat {
    qint64 count = 0;
    double total = 0.0;
};

/// 轻量性能观测（R63，移植旧版 `pet/perfstats.py`）：
/// - 默认关闭，热路径打点先用 `enabled()` 守卫，关闭时零分配；
/// - 环境变量 `PET_PERF_STATS` 任意非空启用，`PET_PERF_STATS_FILE` 指定 dump
///   路径（空则走日志）；
/// - 输出格式 JSON `{name: {count, total}}`，日志行与旧版一致。
bool enabled();
void enable();
void disable();
void reset();
void setOutputFile(const QString &path);
QString outputFile();
/// 进程启动时按环境变量初始化（只读环境，不覆盖已设置的开关）。
void configureFromEnv();

/// 观测时钟（秒，steady_clock）；只应在 enabled() 时调用。
double clock();

void note(const QString &name, qint64 amount = 1);
void time(const QString &name, double seconds);

QHash<QString, Stat> snapshot();
QJsonObject snapshotJson();
/// 打一份快照：有输出文件写 JSON，否则逐行日志；返回快照本身。
QJsonObject dump();
/// 日志/退出钩子用：仅开启时 dump（默认关闭时不写文件/不刷日志）。
void dumpIfEnabled();

}  // namespace pet::perfstats
