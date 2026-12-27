// SPDX-License-Identifier: MIT
#pragma once

#include <QList>

class QMenu;
class QObject;

namespace pet::outsideclick {

/// 「点外部关闭」进程级守卫（旧版 `pet/context_menus/menu_styles/common.py`
/// 的 `_AppOutsideClickGuard`，D54/D55/D56）：单例应用事件过滤器，不按菜单
/// 逐个挂过滤器（避免每事件过 N 个过滤器的二次方税）。
void install(QObject *app);

/// 守卫是否已安装（幂等/测试用）。
bool isInstalled(QObject *app);

/// 当前进程内所有可见 QMenu（含子菜单）。
QList<QMenu *> visibleMenus();

/// 目标是否落在任一可见菜单树内（自身或子孙）。
bool isInsideAnyMenu(const QList<QMenu *> &menus, const QObject *target);

/// 关闭当前全部可见菜单树（供点击外部 / 应用失活时调用）。
void dismissVisibleMenus();

}  // namespace pet::outsideclick
