#pragma once

#include <QImage>
#include <QVariantMap>
#include <QString>
#include <QStringList>

#include "core/WebmClip.h"

namespace pet::mediacache {

/// 首帧解码 LRU 缓存（R37，移植旧版 `frame_cache.py` / `predictive_prewarm.py`
/// / `decode_fanout.py` 的进程内共享解码口径到 C++ 单宠拓扑）：
/// 进程内按路径缓存各动作首帧，按字节预算 LRU 淘汰；`experimental_shared_decode`
/// 关掉时退化为每窗独立解码（缓存禁用）。`ClipPlayer::playFile` 命中后直接以
/// 缓存首帧起播，省掉一次 FFmpeg 打开 + 首帧解码。
void configure(bool sharedDecode, int maxMb);
QImage firstFrame(const QString &path, media::ClipInfo *info = nullptr,
                  QString *error = nullptr);
void prewarm(const QStringList &paths);
void clear();
/// 高优先级交互核首帧常驻（R60，旧版 `pin_shared_first_frame`）：命中预算淘汰时
/// 跳过这些路径；空列表取消常驻。
void setPinnedPaths(const QStringList &paths);
bool isPinned(const QString &path);
/// 交互让路闸门（R57，旧版 MovieLibrary begin_interaction/end_interaction）：
/// 左键按住 / 点击动画 / 右键菜单打开期间持有，低优先级预热应让路（R60 队列用）；
/// 计数配对，重复 end 不会变负。
void beginInteraction();
void endInteraction();
bool interactionHeld();
/// 该路径首帧是否已在共享缓存里（弹射低速段「只切热目标」闸门用）。
bool hasFirstFrame(const QString &path);

int frameCount();
qint64 bytesUsed();
int maxMb();
bool sharedDecodeEnabled();

// ---------------------------------------------------------------- 媒体元信息缓存（M4-T139）
// 移植旧版 `pet/webm_clip.py` 的 `_META_CACHE`（进程内 512KB LRU）+ 跨运行
// 磁盘缓存 `%TEMP%/dsh-pet-media-meta-cache.json`（key=`路径|mtime_ns|size`，
// 值=`{frames,duration}`；首次加载全表清扫源文件已删条目、最多 20000 条、
// 锁文件有界等待 1s、写前重读合并、原子替换）。多开实例共享同一份缓存，
// 避免每个实例重复探测同一段素材的帧数/时长。
struct MediaMeta {
    int frames = 0;
    double duration = 0.0;
};

bool lookupMediaMeta(const QString &path, MediaMeta *out = nullptr);
void storeMediaMeta(const QString &path, int frames, double duration);
/// 缓存 key（测试与诊断用）：`<path>|<mtime_ns>|<size>`；stat 失败退回裸路径。
QString mediaMetaCacheKey(const QString &path);
QString mediaMetaCachePath();
/// 覆盖磁盘缓存文件路径（测试隔离；空串恢复 `%TEMP%/dsh-pet-media-meta-cache.json`）。
void setMediaMetaCachePath(const QString &path);
/// 清空进程内状态（模拟重启后仅靠磁盘缓存命中；不删除磁盘文件、不改路径配置）。
void resetMediaMetaCacheForTests();
/// 当前进程内磁盘缓存快照的条目数（诊断/测试用）。
int mediaMetaCacheEntryCount();

/// R63 内存取证采集（默认关闭不调用）：首帧缓存条数/字节/常驻数与预算。
QVariantMap memDebugSnapshot();
void registerMemDebugCollector();

}  // namespace pet::mediacache
