// SPDX-License-Identifier: MIT
#include "core/DockMenuSpec.h"

#include <QMenu>

namespace pet::dockmenu {

const char *showPetLabel() { return "显示桌宠"; }
const char *settingsLabel() { return "桌宠设置"; }
const char *chatLabel() { return "AI 对话"; }
const char *quitLabel() { return "退出"; }

QMenu *install(const Actions &actions, QWidget *parent) {
    auto *menu = new QMenu(parent);
    menu->setObjectName(QStringLiteral("macDockMenu"));
    if (actions.showPet)
        menu->addAction(QString::fromUtf8(showPetLabel()), actions.showPet);
    if (actions.openSettings)
        menu->addAction(QString::fromUtf8(settingsLabel()), actions.openSettings);
    if (actions.openChat)
        menu->addAction(QString::fromUtf8(chatLabel()), actions.openChat);
    if (actions.quit) {
        menu->addSeparator();
        menu->addAction(QString::fromUtf8(quitLabel()), actions.quit);
    }
#if defined(Q_OS_MACOS)
    menu->setAsDockMenu();
#endif
    return menu;
}

}  // namespace pet::dockmenu
