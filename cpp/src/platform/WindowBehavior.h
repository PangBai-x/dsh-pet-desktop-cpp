#pragma once

#include <QWidget>

#include <cstdint>

namespace pet::macwindow {

/// 构造期调用：置 WA_MacAlwaysShowToolWindow（macOS Tool 窗失活后保持可见）。
void prepareToolWindow(QWidget *window);

/// 原生窗口就绪（showEvent）后调用：setLevel / orderFrontRegardless /
/// setHidesOnDeactivate:NO / setCollectionBehavior:CanJoinAllSpaces。
/// 非 cocoa 平台或 winId 为 0 时直接返回，绝不碰 ObjC runtime。
void applyNativeWindowHints(WId viewId, bool onTop);

/// 旧版 `_schedule_macos_window_level`：立即应用一次，再在 0/40/160ms 后
/// 重新解析 winId 重放（覆盖 Qt/Cocoa 原生窗重建与排序）；非 cocoa no-op。
void scheduleNativeWindowHints(QWidget *window, bool onTop);

}  // namespace pet::macwindow
