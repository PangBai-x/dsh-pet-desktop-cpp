#include "core/ChatPlacement.h"

#include <QtGlobal>

#include <algorithm>

namespace pet::chatplace {

QList<QPoint> candidatePointsNearPet(const QRect &petRect, const QSize &size, int gap) {
    const int y = petRect.center().y() - size.height() / 2;
    const int centeredX = petRect.center().x() - size.width() / 2;
    return {
        QPoint(petRect.right() + gap + 1, y),
        QPoint(petRect.left() - size.width() - gap, y),
        QPoint(centeredX, petRect.bottom() + gap + 1),
        QPoint(centeredX, petRect.top() - size.height() - gap),
    };
}

QPoint clampPoint(const QPoint &point, const QSize &size, const QRect &available) {
    const int maxX = available.right() - size.width() + 1;
    const int maxY = available.bottom() - size.height() + 1;
    const int x = std::max(available.left(), std::min(point.x(), maxX));
    const int y = std::max(available.top(), std::min(point.y(), maxY));
    return QPoint(x, y);
}

QPoint bestPositionNearPet(const QRect &petRect, const QSize &size, const QRect &available,
                           int gap) {
    const QList<QPoint> candidates = candidatePointsNearPet(petRect, size, gap);
    for (const QPoint &point : candidates) {
        if (available.contains(QRect(point, size)))
            return point;
    }

    QPoint best;
    bool haveBest = false;
    qint64 bestOverlap = 0;
    int bestDisplacement = 0;
    int bestIndex = 0;
    for (int index = 0; index < candidates.size(); ++index) {
        const QPoint point = candidates.at(index);
        const QPoint clamped = clampPoint(point, size, available);
        const QRect candidate(clamped, size);
        const QRect intersection = candidate.intersected(petRect);
        const qint64 overlap =
            intersection.isEmpty()
                ? 0
                : static_cast<qint64>(intersection.width()) * intersection.height();
        const int displacement =
            std::abs(clamped.x() - point.x()) + std::abs(clamped.y() - point.y());
        const bool better =
            !haveBest || overlap < bestOverlap
            || (overlap == bestOverlap
                && (displacement < bestDisplacement
                    || (displacement == bestDisplacement && index < bestIndex)));
        if (better) {
            haveBest = true;
            bestOverlap = overlap;
            bestDisplacement = displacement;
            bestIndex = index;
            best = clamped;
        }
    }
    return best;
}

int compactChatWidth(int currentWidth, int availableWidth, int minimumWidth) {
    if (availableWidth < 1000 && currentWidth > availableWidth - 140)
        return std::max(minimumWidth, availableWidth - 140);
    return currentWidth;
}

}  // namespace pet::chatplace
