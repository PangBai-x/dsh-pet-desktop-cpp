#pragma once

#include <QList>
#include <QPoint>
#include <QRect>
#include <QSize>

namespace pet::chatplace {

/// 对话窗靠宠定位（纯函数，移植自旧 Python `pet/chat/geometry.py`）：
/// 候选点顺序固定「右 / 左 / 下 / 上」，优先选完整落进工作区的方向；
/// 都放不下时按「与宠物重叠面积 → 位移 → 候选顺序」选最小遮挡者。
QList<QPoint> candidatePointsNearPet(const QRect &petRect, const QSize &size, int gap = 14);
QPoint clampPoint(const QPoint &point, const QSize &size, const QRect &available);
QPoint bestPositionNearPet(const QRect &petRect, const QSize &size, const QRect &available,
                           int gap = 14);

/// 紧凑屏（availableWidth < 1000）下把过宽窗口收窄到留出靠宠空间；
/// 不低于 minimumWidth。返回调整后的宽度（无需调整时原样返回 currentWidth）。
int compactChatWidth(int currentWidth, int availableWidth, int minimumWidth);

}  // namespace pet::chatplace
