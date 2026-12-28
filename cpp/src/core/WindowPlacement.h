#pragma once

#include <QList>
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

/// 多屏桌面快照（旧版 `window_placement.DesktopArea`）：screens = 各屏可用区，
/// bounds = 它们的包围矩形。错位拼接时空洞不是合法静止区。
struct DesktopArea {
    QRect bounds;
    QList<QRect> screens;
};

/// 有效屏 >=2 才返回快照（任一块几何非法/单屏返回空 optional = 退回单屏语义）。
std::optional<DesktopArea> desktopArea(const QList<QRect> &screenRects);
/// 各屏可用区并集包围矩形（空/非法返回空 QRect）。
QRect unitedRect(const QList<QRect> &screenRects);
/// 按身体框当前横带/纵带收窄多屏包围矩形（旧版 `window_placement.band_bounds`）：
/// 与身体 x 带相交的屏决定上下界，与 y 带相交的屏决定左右界；互不相交兜底包围矩形。
QRect bandBounds(const DesktopArea &area, const QRect &body);
/// 身体框是否被各屏并集逐点完整覆盖（旧版 `_rect_covered` / QRegion 口径）。
bool rectCoveredByScreens(const QRect &body, const QList<QRect> &screens);
/// 离身体框中心最近的屏下标（无有效屏返回 -1；距离相同取靠前屏）。
int nearestScreenIndex(const QRect &body, const QList<QRect> &screens);
/// 落点吸附（旧版 `window_placement.snap_to_nearest_screen`）：身体被并集完整
/// 覆盖返回空；否则返回把身体完整收入最近屏的**新身体框左上角**。
std::optional<QPoint> snapToNearestScreen(const QRect &body, const QList<QRect> &screens);
/// 多屏虚拟帧落位（旧版 PetSprite.set_pos 多矩形域）：bodyLocal 相对虚拟帧左上角；
/// corridor=true 时只把身体钳进并集外接矩形（拖拽/抛掷过缝通行，可经过空洞）；
/// corridor=false 时身体被并集覆盖则原地不动，落空洞则夹进最近屏。
QPoint clampFrameToScreens(const QPointF &virtualFrameTopLeft, const QRect &bodyLocal,
                           const QList<QRect> &screens, bool corridor);
/// 多屏抛掷活动区：左右取并集外接，上下取 bandBounds 当前身体 x 带
/// （错位异高屏地板跟当前屏走；单屏返回该屏）。
QRect throwAreaForBody(const QList<QRect> &screens, const QRect &body);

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
