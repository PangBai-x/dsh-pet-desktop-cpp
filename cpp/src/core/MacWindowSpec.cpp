#include "core/MacWindowSpec.h"

#include <QGuiApplication>

namespace pet::macwindow {

Qt::WindowType noShadowFlag() {
#ifdef Q_OS_APPLE
    return Qt::NoDropShadowWindowHint;
#else
    return Qt::WindowType(0);
#endif
}

unsigned long levelForOnTop(bool onTop) { return onTop ? kFloatingLevel : kNormalLevel; }

unsigned long nextCollectionBehavior(unsigned long current) {
    return (current & ~kMoveToActiveSpace) | kCanJoinAllSpaces;
}

QString cocoaPlatformName() {
#ifdef Q_OS_APPLE
    return QStringLiteral("cocoa");
#else
    return QString();
#endif
}

bool DockReactivateGate::onApplicationState(bool active) {
    if (!armed || !active)
        return false;
    armed = false;
    return true;
}

QString dockHiddenRecoveryMessage() {
    return QStringLiteral(
        "已隐藏 Dock 图标，桌宠仍会常驻。需要恢复时：点菜单栏托盘图标 → "
        "「桌宠设置」→ 重新勾选「显示 Dock 图标」；找不到桌宠也从托盘菜单「显示 / 隐藏」恢复。");
}

bool shouldHintDockHiddenRecovery(bool wasVisible, bool nowVisible,
                                  const QString &platformName) {
    return platformName == QLatin1String("cocoa") && wasVisible && !nowVisible;
}

}  // namespace pet::macwindow
