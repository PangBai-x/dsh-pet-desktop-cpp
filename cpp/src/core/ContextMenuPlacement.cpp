#include "core/ContextMenuPlacement.h"

#include <QtGlobal>

#include <algorithm>

namespace pet::contextmenu {

QRect clampMenuRect(const QRect &rect, const QRect &available) {
    if (available.isEmpty())
        return rect;
    const int maxX = std::max(available.left(), available.right() - rect.width() + 1);
    const int maxY = std::max(available.top(), available.bottom() - rect.height() + 1);
    const int x = std::min(std::max(rect.x(), available.left()), maxX);
    const int y = std::min(std::max(rect.y(), available.top()), maxY);
    return QRect(x, y, rect.width(), rect.height());
}

Placement pickContextMenuPosition(const QRect &petRect, const QSize &menuSize,
                                  int submenuWidth, const QRect &available, int margin) {
    const int menuW = std::max(1, menuSize.width());
    const int menuH = std::max(1, menuSize.height());
    submenuWidth = std::max(0, submenuWidth);

    // 1) 右侧：根菜单整体在角色右侧，且子菜单向右有空间。
    QRect root = clampMenuRect(
        QRect(petRect.right() + margin, petRect.top(), menuW, menuH), available);
    if (root.left() >= petRect.right() + margin
        && root.right() + submenuWidth <= available.right()
        && available.contains(root)) {
        return {root.topLeft(), Qt::LeftToRight};
    }

    // 2) 左侧：只按根菜单宽度避让角色；布局方向仍 LTR。
    root = clampMenuRect(
        QRect(petRect.left() - margin - menuW, petRect.top(), menuW, menuH), available);
    if (root.right() <= petRect.left() - margin && available.contains(root))
        return {root.topLeft(), Qt::LeftToRight};

    // 3) 远角兜底：按整棵菜单树占位与角色重叠面积比较，严格更小才替换。
    const int treeW = menuW + submenuWidth;
    const int rightX =
        std::max(available.left() + margin, available.right() - treeW + 1 - margin);
    const int bottomY =
        std::max(available.top() + margin, available.bottom() - menuH + 1 - margin);
    const QPoint corners[4] = {
        QPoint(available.left() + margin, available.top() + margin),
        QPoint(rightX, available.top() + margin),
        QPoint(available.left() + margin, bottomY),
        QPoint(rightX, bottomY),
    };
    QPoint best = corners[0];
    qint64 bestArea = -1;
    for (const QPoint &point : corners) {
        const QRect tree(point.x(), point.y(), treeW, menuH);
        const QRect overlap = tree.intersected(petRect);
        const qint64 area =
            overlap.isEmpty() ? 0 : static_cast<qint64>(overlap.width()) * overlap.height();
        if (bestArea < 0 || area < bestArea) {
            bestArea = area;
            best = point;
        }
    }
    return {best, Qt::LeftToRight};
}

QPoint slideStartPoint(const QPoint &popupPos, const QSize &menuSize, const QRect &petRect,
                       const QRect &available, int distance) {
    const int dx = popupPos.x() < petRect.center().x() ? distance : -distance;
    return clampMenuRect(
               QRect(popupPos.x() + dx, popupPos.y(), menuSize.width(), menuSize.height()),
               available)
        .topLeft();
}

}  // namespace pet::contextmenu
