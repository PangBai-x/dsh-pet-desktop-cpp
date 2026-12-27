#pragma once

#include <QPoint>
#include <QRect>
#include <QSize>
#include <Qt>

namespace pet::contextmenu {

/// 右键根菜单避让落位（纯函数，移植自旧 Python `pet/window.py::pick_context_menu_position`
/// / `_clamp_menu_rect`）：优先角色右侧（子菜单向右有空间）→ 左侧 → 四角最小重叠兜底；
/// 视觉方向始终 LTR（不镜像）。
QRect clampMenuRect(const QRect &rect, const QRect &available);
struct Placement {
    QPoint pos;
    Qt::LayoutDirection direction = Qt::LeftToRight;
};
Placement pickContextMenuPosition(const QRect &petRect, const QSize &menuSize,
                                  int submenuWidth, const QRect &available, int margin = 10);

/// 滑入起点（旧版 `_show_context_menu` 的 transition_start）：朝宠物方向偏移 18px 后
/// 再夹进可用区，菜单打开后 140ms OutCubic 滑到目标点。
QPoint slideStartPoint(const QPoint &popupPos, const QSize &menuSize, const QRect &petRect,
                       const QRect &available, int distance = 18);

}  // namespace pet::contextmenu
