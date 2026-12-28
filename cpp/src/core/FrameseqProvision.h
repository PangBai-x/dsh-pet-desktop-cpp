#pragma once

#include <QHash>
#include <QImage>
#include <QJsonObject>
#include <QMap>
#include <QPair>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QThread>

#include <atomic>
#include <functional>
#include <optional>

namespace pet::frameseqprov {

/// 帧序列「首跑自动供给」契约常量（移植旧版 `pet/frameseq_provision.py`，
/// R66 / M4-T136）。全部 clip 统一一档：无损 + 白底反解 v6。
inline constexpr char kEnvDisable[] = "PET_FRAMESEQ";
inline constexpr int kProvisionDelayMs = 5000;
inline constexpr int kStampHex = 12;
inline constexpr double kRetiredGraceSec = 24.0 * 3600.0;
inline constexpr int kMigrationClipsPerRound = 1;
inline constexpr double kRoundBudgetSec = 120.0;
inline constexpr int kLockRetryLimit = 8;
inline constexpr int kLockRetryDelayMs = 4000;
inline constexpr int kLockRetryMaxDelayMs = 60000;
inline constexpr double kBackoffBaseSec = 300.0;
inline constexpr double kBackoffMaxSec = 6.0 * 3600.0;
inline constexpr double kDefaultFps = 24.0;
inline constexpr qint64 kDiskFreeFloorBytes = qint64(1) << 30;
inline constexpr qint64 kDiskSourceFactor = 20;

inline constexpr int kUnblendMinAlpha = 21;
inline constexpr int kUnblendMaxAlpha = 250;
inline constexpr int kUnblendExcessLuma = 30;
inline constexpr int kUnblendPullMinAlpha = 3;
inline constexpr int kUnblendPullMaxAlpha = 128;
inline constexpr int kUnblendDiffuseRounds = 5;
inline constexpr int kUnblendErodePx = 1;
inline constexpr int kFaintAlpha = 1;

inline const QString kLockName = QStringLiteral(".converting.lock");
inline const QString kTmpSuffix = QStringLiteral(".tmp");
inline const QString kReplaceSuffix = QStringLiteral(".replacing");
inline const QString kGenInfix = QStringLiteral(".g");
inline const QString kRetiredMarkSuffix = QStringLiteral(".retired");
inline const QString kBackoffName = QStringLiteral(".backoff.json");
inline const QString kFramePartSuffix = QStringLiteral(".part");
inline const QString kEncoderDesc =
    QStringLiteral("libwebp lossless (bgra straight, unblend-white-v6)");
inline const QString kUnblendMark = QStringLiteral("white-v6");

inline const QStringList hotFolders()
{
    return {QStringLiteral("idle"), QStringLiteral("move"), QStringLiteral("turn"),
            QStringLiteral("click"), QStringLiteral("drag")};
}
inline const QStringList lossyFolders()
{
    return {QStringLiteral("random"), QStringLiteral("events")};
}
inline const QStringList supplyFolders()
{
    return hotFolders() + lossyFolders();
}
inline const QStringList supplyPriorityFolders()
{
    return {QStringLiteral("idle"), QStringLiteral("move")};
}
inline const QStringList lossyPriorityFolders()
{
    return {QStringLiteral("events"), QStringLiteral("random")};
}

/// 单轮供给结果（旧版 `ProvisionReport` 同名同字段）。
struct ProvisionReport {
    int converted = 0;
    int skipped = 0;
    int failed = 0;
    int retired = 0;
    bool locked = false;
    bool idle = false;
    int deferredBudget = 0;
    int deferredBackoff = 0;
    int deferredDisk = 0;
    bool budgetStopped = false;
    int migrations = 0;
};

/// 单 clip 转换选项（默认值即生产行为；frameLimit 仅供单测缩短素材）。
struct ConvertOptions {
    bool force = false;
    std::function<bool()> cancelled;
    int frameLimit = 0;
};

/// 单轮供给选项（测试可注入时钟/取消/转换器）。
struct ProvisionOptions {
    double roundSeconds = kRoundBudgetSec;
    int migrationClips = kMigrationClipsPerRound;
    std::function<double()> monotonicClock;
    std::function<double()> wallClock;
    std::function<bool()> cancelled;
    std::function<QPair<bool, QString>(const QString &, const QString &,
                                       const std::function<bool()> &)>
        converter;
};

// ---------------------------------------------------------------- 规则 / 身份
bool provisionDisabled();
int lockRetryDelayMs(int attempt, int baseMs = kLockRetryDelayMs,
                     int maxMs = kLockRetryMaxDelayMs);
bool isHex(const QString &text, int length);
QString sourceSha256(const QString &webmPath);
QString stampOf(const QString &sha);
std::optional<QString> stampFromName(const QString &name);
QString clipBaseDir(const QString &webm, const QString &videosDir,
                    const QString &frameseqRoot);
QString clipOutDir(const QString &webm, const QString &videosDir,
                   const QString &frameseqRoot, const QString &sha = QString());
QStringList hotWebms(const QString &videosDir,
                     const QStringList &folders = supplyFolders());
QString clipFolder(const QString &webm, const QString &videosDir);
QPair<int, QString> supplyPriority(const QString &webm, const QString &videosDir);

// ---------------------------------------------------------------- 世代扫描/计划
QHash<QString, QStringList> scanGenerations(const QString &frameseqRoot);
QJsonObject readMeta(const QString &genDir);
int framesOnDisk(const QString &genDir);
QJsonObject completeMeta(const QString &outDir, const QString &sha = QString());
bool isComplete(const QString &outDir, const QString &sha = QString());
QString currentGeneration(const QString &webm, const QString &videosDir,
                          const QString &frameseqRoot);
QString legacyFramesDir(const QString &webm, const QString &videosDir,
                        const QString &frameseqRoot);
QList<QPair<QString, QString>> planClips(
    const QString &videosDir, const QString &frameseqRoot,
    const QStringList &folders = supplyFolders());

// ---------------------------------------------------------------- 进程内配额/在用保护
QString migrationSlotKey(const QString &frameseqRoot);
bool claimMigrationSlot(const QString &frameseqRoot, int limit = kMigrationClipsPerRound);
void resetMigrationSlots();
void protectGenerations(const QStringList &dirs);
QSet<QString> liveGenerations();
void clearLiveGenerations();

// ---------------------------------------------------------------- 退役 / 清扫
QString retiredMarker(const QString &genDir);
bool markRetired(const QString &genDir);
bool clearRetired(const QString &genDir);
std::optional<double> retiredAgeSec(const QString &genDir,
                                    std::optional<double> now = std::nullopt);
QStringList staleCurrentMarkers(const QString &videosDir, const QString &frameseqRoot);
QStringList clearCurrentMarkers(const QString &videosDir, const QString &frameseqRoot);
QStringList pendingRetirements(const QString &videosDir, const QString &frameseqRoot,
                               double graceSec = kRetiredGraceSec,
                               std::optional<double> now = std::nullopt);
QStringList sweepRetired(const QString &videosDir, const QString &frameseqRoot,
                         double graceSec = kRetiredGraceSec,
                         std::optional<double> now = std::nullopt,
                         const std::function<bool()> &cancelled = {});
QStringList retireSuperseded(const QString &webm, const QString &videosDir,
                             const QString &frameseqRoot, const QString &keepDir,
                             std::optional<double> now = std::nullopt,
                             const std::function<bool()> &cancelled = {});

// ---------------------------------------------------------------- 失败退避 / 磁盘
QString backoffKey(const QString &webm, const QString &videosDir,
                   const QString &frameseqRoot);
QMap<QString, QJsonObject> readBackoff(const QString &frameseqRoot);
bool writeBackoff(const QString &frameseqRoot, const QMap<QString, QJsonObject> &table);
double backoffRemaining(const QMap<QString, QJsonObject> &table, const QString &key,
                        std::optional<double> now = std::nullopt);
double noteFailure(QMap<QString, QJsonObject> &table, const QString &key,
                   const QString &error = QString(),
                   std::optional<double> now = std::nullopt);
bool noteSuccess(QMap<QString, QJsonObject> &table, const QString &key);
qint64 diskHeadroomBytes(const QString &webmPath,
                         qint64 floor = kDiskFreeFloorBytes,
                         qint64 factor = kDiskSourceFactor);
std::optional<qint64> diskFreeBytes(const QString &path);
bool hasDiskHeadroom(const QString &frameseqRoot, const QString &webmPath);

// ---------------------------------------------------------------- 图像处理（白底反解 v6）
QImage unblendRgba(const QImage &image);
int lumaBand(int red, int green, int blue);
QImage erodeAlpha(const QImage &image, int px = kUnblendErodePx);
QImage floorFaintAlpha(const QImage &image);
QImage unblendV3(const QImage &image);

// ---------------------------------------------------------------- 转换 / 供给
QPair<bool, QString> convertClip(const QString &webm, const QString &outDir,
                                 const ConvertOptions &options = {});
ProvisionReport provisionOnce(const QString &videosDir, const QString &frameseqRoot,
                              const ProvisionOptions &options = {});

/// 后台供给线程：run 内只碰本地数据与线程内创建的 FFmpeg/Qt 解码器。
class FrameseqProvisionWorker : public QThread {
public:
    FrameseqProvisionWorker(QString videosDir, QString frameseqRoot,
                            QObject *parent = nullptr);
    void cancel();
    ProvisionReport report() const;

protected:
    void run() override;

private:
    QString m_videosDir;
    QString m_frameseqRoot;
    std::atomic_bool m_cancel{false};
    ProvisionReport m_report;
};

}  // namespace pet::frameseqprov
