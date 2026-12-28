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

/// R63 内存取证采集（默认关闭不调用）：首帧缓存条数/字节/常驻数与预算。
QVariantMap memDebugSnapshot();
void registerMemDebugCollector();

}  // namespace pet::mediacache
