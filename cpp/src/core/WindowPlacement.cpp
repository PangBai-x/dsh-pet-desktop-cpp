#include "core/WindowPlacement.h"

#include <QGuiApplication>
#include <QScreen>

namespace pet::placement {

BodyPlacement placeByBody(const QPointF &virtualTopLeft, const QSize &windowSize,
                          const QRect &bodyLocal, const QRect &available,
                          const QRect &bodyBoundsOverride) {
    const QPoint virtualRounded(qRound(virtualTopLeft.x()), qRound(virtualTopLeft.y()));
    if (available.isEmpty() || windowSize.isEmpty())
        return {virtualRounded, QPoint()};

    const QRect bounds = bodyBoundsOverride.isNull() ? available : bodyBoundsOverride;
    const int bw = qMax(1, bodyLocal.width());
    const int bh = qMax(1, bodyLocal.height());
    const int bodyLeft = virtualRounded.x() + bodyLocal.x();
    const int bodyTop = virtualRounded.y() + bodyLocal.y();
    const int maxBodyLeft = bounds.left() + qMax(0, bounds.width() - bw);
    const int maxBodyTop = bounds.top() + qMax(0, bounds.height() - bh);
    const int clampedBodyLeft = qBound(bounds.left(), bodyLeft, maxBodyLeft);
    const int clampedBodyTop = qBound(bounds.top(), bodyTop, maxBodyTop);
    const QPoint virtualAdjusted(clampedBodyLeft - bodyLocal.x(),
                                 clampedBodyTop - bodyLocal.y());

    const int maxWx = available.left() + qMax(0, available.width() - windowSize.width());
    const int maxWy = available.top() + qMax(0, available.height() - windowSize.height());
    const QPoint windowTopLeft(qBound(available.left(), virtualAdjusted.x(), maxWx),
                               qBound(available.top(), virtualAdjusted.y(), maxWy));
    return {windowTopLeft, virtualAdjusted - windowTopLeft};
}

Placement capture(const QPoint &pos, const QSize &size, const QRect &available,
                  const QString &screenName) {
    if (available.width() <= 0 || available.height() <= 0 || size.isEmpty())
        return {};
    const double cx = pos.x() + size.width() / 2.0;
    const double cy = pos.y() + size.height() / 2.0;
    return {screenName,
            (cx - available.left()) / available.width(),
            (cy - available.top()) / available.height()};
}

std::optional<QPoint> restore(const Placement &p, const QSize &size, const QRect &available) {
    if (!p.valid() || available.width() <= 0 || available.height() <= 0 || size.isEmpty())
        return std::nullopt;
    const int x = qRound(available.left() + p.rx * available.width()) - size.width() / 2;
    const int y = qRound(available.top() + p.ry * available.height()) - size.height() / 2;
    return QPoint(qBound(available.left(), x,
                         qMax(available.left(), available.right() - size.width() + 1)),
                  qBound(available.top(), y,
                         qMax(available.top(), available.bottom() - size.height() + 1)));
}

QString screenNameFor(const QScreen *screen) {
    if (screen == nullptr)
        return {};
    const QString name = screen->name();
    return name;
}

QScreen *screenByName(const QString &name) {
    if (name.isEmpty())
        return nullptr;
    const QList<QScreen *> screens = QGuiApplication::screens();
    for (QScreen *screen : screens) {
        if (screenNameFor(screen) == name)
            return screen;
    }
    return nullptr;
}

QScreen *screenForPoint(const QPoint &globalPos) {
    QScreen *screen = QGuiApplication::screenAt(globalPos);
    return screen != nullptr ? screen : QGuiApplication::primaryScreen();
}

}  // namespace pet::placement
