// SPDX-License-Identifier: MIT
#pragma once

#include <functional>

class QMenu;
class QWidget;

namespace pet::dockmenu {

/// macOS Dock 右键菜单动作（旧版 `pet/app.py::_install_macos_dock_menu`）：
/// 回调在触发时动态解析当前主窗，不绑死构造期实例（N-2：退掉一只并提升新主窗后
/// 不能把死窗复活）。
struct Actions {
    std::function<void()> showPet;
    std::function<void()> openSettings;
    std::function<void()> openChat;
    std::function<void()> quit;
};

/// 构造 Dock 菜单；仅在 macOS 上调用 `QMenu::setAsDockMenu()`，其余平台返回菜单
/// 供契约测试（不注册 Dock）。菜单所有权归 `parent`。
QMenu *install(const Actions &actions, QWidget *parent = nullptr);

/// 动作标签（测试与 UI 同口径）。
const char *showPetLabel();
const char *settingsLabel();
const char *chatLabel();
const char *quitLabel();

}  // namespace pet::dockmenu
