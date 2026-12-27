#pragma once

#include <QPoint>
#include <QPointF>
#include <QRect>
#include <QSize>
#include <QString>

#include <optional>

class QScreen;

namespace pet::placement {

/// 位置记忆（旧版 `screen_name` + `rx`/`ry` 比例坐标）：
/// 以窗口中心相对屏幕可用区的比例记录，拔屏/换分辨率后仍能找回原屏与原位置。
struct Placement {
    QString screenName;
    double rx = -1.0;
    double ry = -1.0;
    bool valid() const { return rx >= 0.0 && ry >= 0.0; }
};

/// 身体框贴边落位结果（旧版 `window_placement.move_window_towards` 的纯几何）：
/// 虚拟窗口位置 = 实际窗口位置 + 绘制偏移；身体框（虚拟位置 + bodyLocal）先钳进
/// 可用区，窗口再钳进可用区，两者之差即绘制偏移（角色贴边而窗口不出屏）。
struct BodyPlacement {
    QPoint windowTopLeft;
    QPoint drawDelta;
};

BodyPlacement placeByBody(const QPointF &virtualTopLeft, const QSize &windowSize,
                          const QRect &bodyLocal, const QRect &available,
                          const QRect &bodyBoundsOverride = QRect());

Placement capture(const QPoint &pos, const QSize &size, const QRect &available,
                  const QString &screenName);
/// 无有效比例记录返回空 optional（调用方落默认角落）。
std::optional<QPoint> restore(const Placement &p, const QSize &size, const QRect &available);

QString screenNameFor(const QScreen *screen);
QScreen *screenByName(const QString &name);
QScreen *screenForPoint(const QPoint &globalPos);

}  // namespace pet::placement
