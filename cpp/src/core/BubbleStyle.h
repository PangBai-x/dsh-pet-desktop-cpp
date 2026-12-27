#pragma once

#include <QList>
#include <QPainterPath>
#include <QRect>
#include <QSize>
#include <QString>

namespace pet::bubblestyle {

/// 气泡方案预设（移植自旧版 `pet/speech_bubble.py::BUBBLE_STYLE_PRESETS`）。
struct Preset {
    QString id;
    QString label;
    QString placement;   ///< top / top_left / top_right
    QString background;
    QString border;
    QString foreground;
    QString shadow;
    int radius = 14;
    bool breath = false;  ///< 吐气水泡有机形状
};

constexpr const char *kDefaultId = "classic_top";

QList<Preset> presets();
/// 未知/空 id 回落到 `classic_top`。
Preset preset(const QString &id);
QString cleanStyle(const QString &raw);

/// 按旧版 `bubble_rect_for_anchor` 口径在可用区域内选不遮挡桌宠的位置：
/// 首选 placement，依次尝试正上/左上/右上/右侧/左侧/下方，再按最小重叠面积兜底。
QRect bubbleRectForAnchor(const QRect &anchorRect, const QSize &bubbleSize,
                          const QRect &available, const QString &placement,
                          int gap = 12);

/// 吐气水泡绘制轮廓（主椭圆 + 底部尾巴 + 两枚小水泡），与 paintEvent 同一几何。
/// 旧版 `_place` 按轮廓包围盒底边做 `visual_gap=7` 修正，不把透明窗口边算进间距。
QPainterPath breathMainPath(const QSize &canvas, int tailX = -1);
QPainterPath breathSurfacePath(const QSize &canvas, int tailX = -1);

}  // namespace pet::bubblestyle
