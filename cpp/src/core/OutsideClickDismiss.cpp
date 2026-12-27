// SPDX-License-Identifier: MIT
#include "core/OutsideClickDismiss.h"

#include <QApplication>
#include <QEvent>
#include <QMenu>
#include <QTimer>
#include <QWidget>

namespace pet::outsideclick {
namespace {

class Guard : public QObject {
public:
    explicit Guard(QObject *parent) : QObject(parent) {}

protected:
    bool eventFilter(QObject *watched, QEvent *event) override {
        const auto type = event->type();
        if (type != QEvent::MouseButtonPress && type != QEvent::ApplicationDeactivate)
            return QObject::eventFilter(watched, event);
        if (visibleMenus().isEmpty())
            return QObject::eventFilter(watched, event);
        if (type == QEvent::ApplicationDeactivate
            || (qobject_cast<QWidget *>(watched) != nullptr
                && !isInsideAnyMenu(visibleMenus(), watched))) {
            // 排到下一轮，避免在菜单原生事件派发栈里重入 close()。
            QTimer::singleShot(0, []() { dismissVisibleMenus(); });
        }
        return QObject::eventFilter(watched, event);
    }
};

}  // namespace

void install(QObject *app) {
    if (app == nullptr)
        return;
    if (isInstalled(app))
        return;
    auto *guard = new Guard(app);
    guard->setObjectName(QStringLiteral("petOutsideClickGuard"));
    app->installEventFilter(guard);
}

bool isInstalled(QObject *app) {
    if (app == nullptr)
        return false;
    for (QObject *child : app->children()) {
        if (child->objectName() == QLatin1String("petOutsideClickGuard"))
            return true;
    }
    return false;
}

QList<QMenu *> visibleMenus() {
    QList<QMenu *> out;
    auto *app = qobject_cast<QApplication *>(QCoreApplication::instance());
    if (app == nullptr)
        return out;
    const QWidgetList widgets = app->allWidgets();
    for (QWidget *w : widgets) {
        auto *menu = qobject_cast<QMenu *>(w);
        if (menu != nullptr && menu->isVisible())
            out.append(menu);
    }
    return out;
}

bool isInsideAnyMenu(const QList<QMenu *> &menus, const QObject *target) {
    if (target == nullptr)
        return false;
    const auto *widget = qobject_cast<const QWidget *>(target);
    for (QMenu *menu : menus) {
        if (menu == nullptr)
            continue;
        if (menu == target || (widget != nullptr && menu->isAncestorOf(widget)))
            return true;
    }
    return false;
}

void dismissVisibleMenus() {
    const QList<QMenu *> menus = visibleMenus();
    for (QMenu *menu : menus) {
        if (menu != nullptr)
            menu->close();
    }
}

}  // namespace pet::outsideclick
