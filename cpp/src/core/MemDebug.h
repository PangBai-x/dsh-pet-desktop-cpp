#pragma once

#include <QList>
#include <QPair>
#include <QString>
#include <QVariantMap>

#include <functional>
#include <optional>

namespace pet::memdebug {

/// 内存取证计数器（R63，移植旧版 `pet/mem_debug.py`）：
/// 默认整体关闭、关闭时热路径短路；开启后每 60s 输出一行 `[MEM] t=...`，
/// 供与外部进程内存曲线对齐。只观测不改行为，collector 异常单独吞掉。
constexpr const char *kEnvFlag = "DSPET_MEM_DEBUG";

bool parseEnvFlag(const QString &value);
void configureFromEnv();

bool enabled();
/// 开关取证（幂等）；关闭时停掉 ticker，避免测试/退出残留线程。
void setEnabled(bool on, double intervalSeconds = 60.0);
/// 仅测试用：关闭并清空计数、采集器与 reader 登记。
void resetForTests();

void bump(const QString &name, qint64 n = 1);
using Collector = std::function<QVariantMap()>;
void registerCollector(Collector collector);

struct ReaderSample {
    QString label;
    qint64 frames = 0;
    qint64 bytes = 0;
};
/// 登记 reader 存活探针（返回空 optional = 已死）；不持有业务对象强引用。
void noteReader(const QString &label, std::function<std::optional<QPair<qint64, qint64>>()> probe);
QList<ReaderSample> liveReaders();

QVariantMap snapshot();
QString formatLine(const QString &tag = QStringLiteral("MEM"));

/// 媒体侧内置采集器注册（MediaCache / ClipPlayer；幂等，仅开启时调用）。
void registerMediaCollectors();

}  // namespace pet::memdebug
