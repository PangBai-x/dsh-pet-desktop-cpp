#pragma once

#include <Qt>

#include <QString>

namespace pet::macwindow {

/// macOS 原生窗口层级的纯口径（M4-T73，移植自旧版 pet/platform_mac.py）。
/// NSWindow.setLevel: 的 3 = NSFloatingWindowLevel（置顶浮动），0 = NSNormalWindowLevel。
constexpr unsigned long kFloatingLevel = 3;
constexpr unsigned long kNormalLevel = 0;

/// NSWindowCollectionBehavior 位（NSUInteger）。
constexpr unsigned long kCanJoinAllSpaces = 1UL << 0;
constexpr unsigned long kMoveToActiveSpace = 1UL << 1;

/// 构造期窗口标志追加项：macOS 关掉 NSWindow 系统阴影黑边，其它平台返回 0。
Qt::WindowType noShadowFlag();

/// 按置顶开关返回 NSWindow level。
unsigned long levelForOnTop(bool onTop);

/// 清掉 MoveToActiveSpace（与 CanJoinAllSpaces 互斥）并置 CanJoinAllSpaces。
unsigned long nextCollectionBehavior(unsigned long current);

/// 真实 cocoa 平台名；offscreen/minimal 下必须与 NSView 指针隔离，避免 ObjC SIGSEGV。
QString cocoaPlatformName();

/// macOS 隐藏后点击 Dock 图标激活应用时的一次性恢复闸（旧版
/// `_arm_dock_reactivate_restore` / `_restore_on_dock_reactivate`）：
/// 只在 armed 且应用变为 active 时消费一次；非 active 状态不消费。
struct DockReactivateGate {
    bool armed = false;
    bool onApplicationState(bool active);
};

}  // namespace pet::macwindow
