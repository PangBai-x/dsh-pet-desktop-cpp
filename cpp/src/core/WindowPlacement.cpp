#include "core/WindowPlacement.h"

#include <QGuiApplication>
#include <QRegion>
#include <QScreen>

#include <algorithm>
#include <limits>

namespace pet::placement {

namespace {

QList<QRect> validScreenRects(const QList<QRect> &screenRects) {
    QList<QRect> valid;
    for (const QRect &r : screenRects) {
        if (r.width() > 0 && r.height() > 0)
            valid.append(r);
    }
    return valid;
}

/// 把身体框钳进单块屏（旧版 clamp_span：小屏装不下时贴左/上缘）。
int clampSpan(int value, int lo, int hiInclusive, int span) {
    const int upper = hiInclusive - span + 1;
    if (upper < lo)
        return lo;
    return qBound(lo, value, upper);
}

QPoint clampFrameIntoRect(const QPoint &requestedFrame, const QRect &bodyLocal,
                          const QRect &rect, double *distanceSquared) {
    const int bodyLeft = requestedFrame.x() + bodyLocal.x();
    const int bodyTop = requestedFrame.y() + bodyLocal.y();
    const int clampedLeft = clampSpan(bodyLeft, rect.left(), rect.right(), bodyLocal.width());
    const int clampedTop = clampSpan(bodyTop, rect.top(), rect.bottom(), bodyLocal.height());
    const QPoint frame(clampedLeft - bodyLocal.x(), clampedTop - bodyLocal.y());
    const double dx = static_cast<double>(frame.x() - requestedFrame.x());
    const double dy = static_cast<double>(frame.y() - requestedFrame.y());
    if (distanceSquared != nullptr)
        *distanceSquared = dx * dx + dy * dy;
    return frame;
}

}  // namespace

std::optional<DesktopArea> desktopArea(const QList<QRect> &screenRects) {
    if (screenRects.size() < 2)
        return std::nullopt;
    QList<QRect> screens;
    for (const QRect &rect : screenRects) {
        if (rect.width() <= 0 || rect.height() <= 0)
            return std::nullopt;
        screens.append(rect);
    }
    QRect unionRect = screens.first();
    for (int i = 1; i < screens.size(); ++i)
        unionRect = unionRect.united(screens.at(i));
    return DesktopArea{unionRect, screens};
}

QRect unitedRect(const QList<QRect> &screenRects) {
    const QList<QRect> screens = validScreenRects(screenRects);
    if (screens.isEmpty())
        return QRect();
    QRect out = screens.first();
    for (int i = 1; i < screens.size(); ++i)
        out = out.united(screens.at(i));
    return out;
}

QRect bandBounds(const DesktopArea &area, const QRect &body) {
    if (area.screens.isEmpty())
        return area.bounds;
    QList<QRect> verticalBand;
    QList<QRect> horizontalBand;
    for (const QRect &rect : area.screens) {
        if (rect.right() >= body.left() && rect.left() <= body.right())
            verticalBand.append(rect);
        if (rect.bottom() >= body.top() && rect.top() <= body.bottom())
            horizontalBand.append(rect);
    }
    if (verticalBand.isEmpty() && horizontalBand.isEmpty())
        return area.bounds;
    if (verticalBand.isEmpty())
        verticalBand = horizontalBand;
    if (horizontalBand.isEmpty())
        horizontalBand = verticalBand;
    int left = horizontalBand.first().left();
    int right = horizontalBand.first().right();
    for (int i = 1; i < horizontalBand.size(); ++i) {
        left = qMin(left, horizontalBand.at(i).left());
        right = qMax(right, horizontalBand.at(i).right());
    }
    int top = verticalBand.first().top();
    int bottom = verticalBand.first().bottom();
    for (int i = 1; i < verticalBand.size(); ++i) {
        top = qMin(top, verticalBand.at(i).top());
        bottom = qMax(bottom, verticalBand.at(i).bottom());
    }
    return QRect(left, top, right - left + 1, bottom - top + 1);
}

bool rectCoveredByScreens(const QRect &body, const QList<QRect> &screens) {
    const QList<QRect> valid = validScreenRects(screens);
    if (valid.isEmpty())
        return false;
    QRegion unionRegion;
    for (const QRect &rect : valid)
        unionRegion = unionRegion.united(QRegion(rect));
    return QRegion(body).subtracted(unionRegion).isEmpty();
}

int nearestScreenIndex(const QRect &body, const QList<QRect> &screens) {
    const double cx = body.center().x();
    const double cy = body.center().y();
    int bestIndex = -1;
    double bestDistance = std::numeric_limits<double>::infinity();
    for (int i = 0; i < screens.size(); ++i) {
        const QRect &rect = screens.at(i);
        if (rect.width() <= 0 || rect.height() <= 0)
            continue;
        const double dx = qMax(qMax(double(rect.left()) - cx, 0.0), cx - double(rect.right()));
        const double dy = qMax(qMax(double(rect.top()) - cy, 0.0), cy - double(rect.bottom()));
        const double distance = dx * dx + dy * dy;
        if (distance < bestDistance) {
            bestDistance = distance;
            bestIndex = i;
        }
    }
    return bestIndex;
}

std::optional<QPoint> snapToNearestScreen(const QRect &body, const QList<QRect> &screens) {
    const QList<QRect> valid = validScreenRects(screens);
    if (valid.isEmpty())
        return std::nullopt;
    if (rectCoveredByScreens(body, valid))
        return std::nullopt;
    const int index = nearestScreenIndex(body, valid);
    if (index < 0)
        return std::nullopt;
    const QRect &target = valid.at(index);
    const double cx = body.center().x();
    const double cy = body.center().y();
    double newX = std::min(std::max(cx - body.width() / 2.0, double(target.left())),
                           double(target.right()) + 1.0 - body.width());
    double newY = std::min(std::max(cy - body.height() / 2.0, double(target.top())),
                           double(target.bottom()) + 1.0 - body.height());
    if (target.width() < body.width())
        newX = target.left();
    if (target.height() < body.height())
        newY = target.top();
    // 旧版 Python int(float)：向零截断；静态转 int 同口径。
    return QPoint(static_cast<int>(newX), static_cast<int>(newY));
}

QPoint clampFrameToScreens(const QPointF &virtualFrameTopLeft, const QRect &bodyLocal,
                           const QList<QRect> &screens, bool corridor) {
    const QPoint requested(qRound(virtualFrameTopLeft.x()), qRound(virtualFrameTopLeft.y()));
    const QList<QRect> valid = validScreenRects(screens);
    if (valid.isEmpty() || bodyLocal.width() <= 0 || bodyLocal.height() <= 0)
        return requested;
    if (corridor) {
        const QRect outer = unitedRect(valid);
        return clampFrameIntoRect(requested, bodyLocal, outer, nullptr);
    }
    const QRect body(requested.x() + bodyLocal.x(), requested.y() + bodyLocal.y(),
                     bodyLocal.width(), bodyLocal.height());
    if (rectCoveredByScreens(body, valid))
        return requested;
    QPoint bestPoint = requested;
    double bestDistance = std::numeric_limits<double>::infinity();
    for (const QRect &rect : valid) {
        double distance = 0.0;
        const QPoint candidate = clampFrameIntoRect(requested, bodyLocal, rect, &distance);
        if (distance < bestDistance) {
            bestDistance = distance;
            bestPoint = candidate;
        }
    }
    return bestPoint;
}

QRect throwAreaForBody(const QList<QRect> &screens, const QRect &body) {
    const auto area = desktopArea(screens);
    if (!area.has_value()) {
        const QList<QRect> valid = validScreenRects(screens);
        return valid.isEmpty() ? QRect() : valid.first();
    }
    const QRect band = bandBounds(*area, body);
    return QRect(area->bounds.left(), band.top(), area->bounds.width(), band.height());
}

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
