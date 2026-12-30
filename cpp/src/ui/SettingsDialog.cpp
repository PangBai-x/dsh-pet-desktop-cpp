#include "ui/SettingsDialog.h"

#include <QCheckBox>
#include <QColorDialog>
#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QDateTime>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontDatabase>
#include <QFormLayout>
#include <QFrame>
#include <QGuiApplication>
#include <QLayout>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QPolygonF>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QProgressBar>
#include <QSaveFile>
#include <QRegularExpression>
#include <QAbstractSpinBox>
#include <QScrollArea>
#include <QShortcut>
#include <QSet>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTimer>
#include <QToolButton>
#include <QStackedWidget>
#include <QUrl>
#include <QVBoxLayout>

#ifdef Q_OS_WIN
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dwmapi.h>
#endif

#include <algorithm>
#include <cmath>
#include <functional>

#include "core/AppIcon.h"
#include "core/ChatBackground.h"
#include "core/ClickTalk.h"
#include "core/BubbleStyle.h"
#include "core/SettingsIO.h"
#include "core/FeatureActivation.h"
#include "core/CollisionSettings.h"
#include "core/DshBridge.h"
#include "core/Chime.h"
#include "core/AgentLink.h"
#include "core/PersonaTemplate.h"
#include "core/AgentLinkMonitors.h"
#include "core/CharacterLibrary.h"
#include "core/CharacterAlias.h"
#include "core/CharacterRoots.h"
#include "core/ClickSound.h"
#include "core/DshProtocol.h"
#include "core/EdgeTts.h"
#include "core/Festival.h"
#include "core/HotkeySpec.h"
#include "core/MenuLayout.h"
#include "core/PersonaPhrases.h"
#include "core/Physics.h"
#include "core/TranslateService.h"
#include "core/Weather.h"
#include "platform/AutoStart.h"
#include "platform/SecretStore.h"
#include "ui/ClickTalkBindingsDialog.h"
#include "ui/CropDialog.h"
#include "ui/MenuLayoutEditor.h"
#include "ui/PacksPanel.h"
#include "ui/SettingsDefaultMarks.h"
#include "ui/SettingsSectionGuide.h"
#include "core/ProactiveScreen.h"
#include "core/ClientVersion.h"
#include "core/AuthorAccounts.h"
#include "platform/ForegroundWindow.h"

namespace pet {

#ifdef Q_OS_WIN
namespace {
// 让 settings 窗的 Windows 原生标题栏/边框跟随角色主题（蓝白 / 橙白），
// 不再在深色系统模式下变成一条黑边（用户口径：上边框颜色与整体不一致）。
void applySettingsNativeCaption(QWidget *widget, const uitheme::ThemePalette &pal) {
    if (widget == nullptr)
        return;
    const HWND hwnd = reinterpret_cast<HWND>(widget->winId());
    if (hwnd == nullptr)
        return;
    const auto colorref = [](const QColor &c) -> COLORREF {
        return static_cast<COLORREF>((c.blue() << 16) | (c.green() << 8) | c.red());
    };
    const DWORD dark = 0;
    const DWORD caption = colorref(pal.surfaceAlt);
    const DWORD text = colorref(pal.ink);
    const DWORD border = colorref(pal.border);
    DwmSetWindowAttribute(hwnd, 20 /*DWMWA_USE_IMMERSIVE_DARK_MODE*/, &dark, sizeof(dark));
    DwmSetWindowAttribute(hwnd, 35 /*DWMWA_CAPTION_COLOR*/, &caption, sizeof(caption));
    DwmSetWindowAttribute(hwnd, 36 /*DWMWA_TEXT_COLOR*/, &text, sizeof(text));
    DwmSetWindowAttribute(hwnd, 34 /*DWMWA_BORDER_COLOR*/, &border, sizeof(border));
}
}  // namespace
#endif

namespace {

/// 递归拷贝目录（角色包导入；返回 false 时调用方清理半成品）。
bool copyDir(const QString &src, const QString &dst) {
    const QDir sourceDir(src);
    if (!QDir().mkpath(dst))
        return false;
    for (const QFileInfo &entry :
         sourceDir.entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot)) {
        const QString target = QDir(dst).filePath(entry.fileName());
        if (entry.isDir()) {
            if (!copyDir(entry.absoluteFilePath(), target))
                return false;
        } else {
            if (!QFile::copy(entry.absoluteFilePath(), target))
                return false;
        }
    }
    return true;
}

/// 热键录制输入框：只读显示当前规范组合键；点「录制」后按下一个组合键即捕获。
class HotkeyEdit : public QLineEdit {
public:
    explicit HotkeyEdit(QWidget *parent = nullptr) : QLineEdit(parent) {
        setReadOnly(true);
        setPlaceholderText(QStringLiteral("未设置"));
        setMinimumWidth(170);
    }

    void beginCapture() {
        m_recording = true;
        m_previous = text();
        setPlaceholderText(QStringLiteral("请按下组合键…（Esc 取消）"));
        clear();
        setFocus();
    }

    bool isCapturing() const { return m_recording; }

    std::function<void(const QString &)> captured;

protected:
    void keyPressEvent(QKeyEvent *event) override {
        if (!m_recording) {
            QLineEdit::keyPressEvent(event);
            return;
        }
        if (event->key() == Qt::Key_Escape) {
            cancelCapture();
            event->accept();
            return;
        }
        const QString text = hotkey::fromKeyEvent(event->key(), event->modifiers());
        if (text.isEmpty()) {
            // 纯修饰键或未收录按键：继续等（提示保持）。
            event->accept();
            return;
        }
        m_recording = false;
        setText(text);
        setPlaceholderText(QStringLiteral("未设置"));
        if (captured)
            captured(text);
        event->accept();
    }

    void focusOutEvent(QFocusEvent *event) override {
        if (m_recording)
            cancelCapture();
        QLineEdit::focusOutEvent(event);
    }

private:
    void cancelCapture() {
        m_recording = false;
        setText(m_previous);
        setPlaceholderText(QStringLiteral("未设置"));
    }

    bool m_recording = false;
    QString m_previous;
};

/// 菜单字体下拉（M4-T21）：首次展开才枚举系统字体库（旧版「字体多时首帧阻塞数秒」的
/// 同款惰性口径），未展开直接保存时保留当前自定义字体不静默重置。
class LazyFontCombo : public QComboBox {
public:
    explicit LazyFontCombo(QWidget *parent = nullptr) : QComboBox(parent) {
        addItem(QStringLiteral("系统默认"), QStringLiteral("system"));
    }

    /// 预置一个当前字体值（配置里已有的字体；不触发枚举）。
    void preselect(const QString &family) {
        if (family.isEmpty() || family == QLatin1String("system"))
            return;
        if (findData(family) < 0)
            addItem(family, family);
        setCurrentIndex(findData(family));
    }

    void showPopup() override {
        if (!m_populated) {
            m_populated = true;
            const QString current = currentData().toString();
            for (const QString &family : QFontDatabase::families()) {
                if (family.compare(QLatin1String("system"), Qt::CaseInsensitive) == 0)
                    continue;
                if (findData(family) < 0)
                    addItem(family, family);
            }
            const int index = findData(current);
            if (index >= 0)
                setCurrentIndex(index);
        }
        QComboBox::showPopup();
    }

private:
    bool m_populated = false;
};

/// 空表单容器：QFormLayout 由调用方直接安装到该 widget（一个 widget 只能有一个
/// layout，这里不能再预设 QVBoxLayout，否则表单布局安装失败、控件全部失控）。
QWidget *formHost(QWidget *parent) {
    return new QWidget(parent);
}

/// 作者账号行（M4-T83，旧版 settings_about.AuthorRow）：平台名小字 + 账号（有主页 =
/// 可点的外链；抖音这类不做链接的是纯文本）+ 复制；有主页的再给一个「打开主页」。
/// 刻意不是设置行——没有配置键、不参与重置写回；平台名挂 `settingHint`，账号 / 按钮的
/// objectName 带行号——搜索索引按 objectName 去重，四行同名只会收进第一行。
QWidget *buildAuthorRow(const authors::Account &account, int index, QWidget *parent) {
    auto *row = new QWidget(parent);
    row->setObjectName(QStringLiteral("authorRow_%1").arg(index));
    auto *layout = new QHBoxLayout(row);
    layout->setContentsMargins(4, 2, 4, 2);
    layout->setSpacing(10);

    auto *platform = new QLabel(authors::platformLabel(account), row);
    platform->setObjectName(QStringLiteral("settingHint"));
    platform->setWordWrap(true);
    auto *handle = new QLabel(row);
    handle->setObjectName(QStringLiteral("authorHandle_%1").arg(index));
    if (account.url.isEmpty()) {
        handle->setText(account.handle);
    } else {
        handle->setTextFormat(Qt::RichText);
        handle->setText(QStringLiteral("<a href=\"%1\">%2</a>")
                            .arg(account.url.toString(), account.handle));
        handle->setOpenExternalLinks(true);
    }
    handle->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::LinksAccessibleByMouse);
    handle->setWordWrap(true);
    auto *text = new QVBoxLayout;
    text->setContentsMargins(0, 0, 0, 0);
    text->setSpacing(2);
    text->addWidget(platform);
    text->addWidget(handle);
    layout->addLayout(text, 1);

    auto *copy = new QPushButton(QStringLiteral("复制"), row);
    copy->setObjectName(QStringLiteral("authorCopy_%1").arg(index));
    copy->setToolTip(QStringLiteral("复制 %1 账号 %2").arg(account.platform, account.handle));
    copy->setCursor(Qt::PointingHandCursor);
    QObject::connect(copy, &QPushButton::clicked, copy, [copy, handleText = account.handle]() {
        QApplication::clipboard()->setText(handleText);
        copy->setText(QStringLiteral("已复制"));  // 1.8s 后复原（复制全文同一口径）
        QTimer::singleShot(1800, copy, [copy]() { copy->setText(QStringLiteral("复制")); });
    });
    layout->addWidget(copy);
    if (!account.url.isEmpty()) {
        auto *open = new QPushButton(QStringLiteral("打开主页"), row);
        open->setObjectName(QStringLiteral("authorOpen_%1").arg(index));
        open->setToolTip(QStringLiteral("打开 %1 主页 %2").arg(account.platform, account.handle));
        open->setCursor(Qt::PointingHandCursor);
        QObject::connect(open, &QPushButton::clicked, open,
                         [url = account.url]() { QDesktopServices::openUrl(url); });
        layout->addWidget(open);
    }
    return row;
}


// ── 旧版设置窗控件移植（1:1 复刻 pet/settings_widgets.py + pet/context_menus/icons.py）──

/// 页签流式布局：放不下自动换行（旧版 _WrappingTabLayout 口径）。
class FlowLayout : public QLayout {
public:
    explicit FlowLayout(QWidget *parent = nullptr, int hSpacing = 2, int vSpacing = 2)
        : QLayout(parent), m_hSpacing(hSpacing), m_vSpacing(vSpacing) {
        setContentsMargins(3, 3, 3, 3);
    }
    ~FlowLayout() override {
        while (QLayoutItem *item = takeAt(0))
            delete item;
    }
    void addItem(QLayoutItem *item) override { m_items.append(item); }
    int count() const override { return m_items.size(); }
    QLayoutItem *itemAt(int index) const override { return m_items.value(index); }
    QLayoutItem *takeAt(int index) override {
        return index >= 0 && index < m_items.size() ? m_items.takeAt(index) : nullptr;
    }
    Qt::Orientations expandingDirections() const override { return {}; }
    bool hasHeightForWidth() const override { return true; }
    int heightForWidth(int width) const override { return doLayout(QRect(0, 0, width, 0), true); }
    void setGeometry(const QRect &rect) override {
        QLayout::setGeometry(rect);
        doLayout(rect, false);
    }
    QSize sizeHint() const override {
        // 自然尺寸 = 全部按钮一行排开（父布局据此决定实际宽度，放不下才换行）。
        int width = 0;
        int height = 0;
        for (QLayoutItem *item : m_items) {
            const QSize hint = item->sizeHint();
            width += hint.width() + m_hSpacing;
            height = qMax(height, hint.height());
        }
        if (!m_items.isEmpty())
            width -= m_hSpacing;
        const QMargins m = contentsMargins();
        return QSize(width + m.left() + m.right(), height + m.top() + m.bottom());
    }
    QSize minimumSize() const override {
        QSize size;
        for (QLayoutItem *item : m_items)
            size = size.expandedTo(item->minimumSize());
        const QMargins m = contentsMargins();
        return size + QSize(m.left() + m.right(), m.top() + m.bottom());
    }

private:
    int doLayout(const QRect &rect, bool testOnly) const {
        const QMargins m = contentsMargins();
        const QRect effective = rect.adjusted(m.left(), m.top(), -m.right(), -m.bottom());
        int x = effective.x();
        int y = effective.y();
        int lineHeight = 0;
        for (QLayoutItem *item : m_items) {
            const QSize hint = item->sizeHint();
            int nextX = x + hint.width() + m_hSpacing;
            if (nextX - m_hSpacing > effective.right() + 1 && lineHeight > 0) {
                x = effective.x();
                y += lineHeight + m_vSpacing;
                nextX = x + hint.width() + m_hSpacing;
                lineHeight = 0;
            }
            if (!testOnly)
                item->setGeometry(QRect(QPoint(x, y), hint));
            x = nextX;
            lineHeight = qMax(lineHeight, hint.height());
        }
        return y + lineHeight - rect.y() + m.bottom();
    }
    QList<QLayoutItem *> m_items;
    int m_hSpacing;
    int m_vSpacing;
};

/// 只按当前页算尺寸的堆叠（旧版 _CurrentPageStack 口径）：隐藏页签不把自身高度
/// 强加给当前页，否则切到短页会留大段空白滚动条。
class CurrentPageStack : public QStackedWidget {
public:
    explicit CurrentPageStack(QWidget *parent = nullptr) : QStackedWidget(parent) {}
    QSize sizeHint() const override {
        QWidget *w = currentWidget();
        return w != nullptr ? w->sizeHint() : QSize();
    }
    QSize minimumSizeHint() const override {
        QWidget *w = currentWidget();
        if (w == nullptr)
            return QSize();
        return QSize(0, w->minimumSizeHint().height());
    }
    bool hasHeightForWidth() const override {
        QWidget *w = currentWidget();
        return w != nullptr && w->hasHeightForWidth();
    }
    int heightForWidth(int width) const override {
        QWidget *w = currentWidget();
        if (w == nullptr)
            return -1;
        const int h = w->heightForWidth(width);
        return h >= 0 ? h : w->sizeHint().height();
    }
};

/// 页内页签容器（旧版 SettingsTabContainer 口径）：高度 = 页签栏 + 当前页内容。
class TabContainerWidget : public QWidget {
public:
    explicit TabContainerWidget(QWidget *parent = nullptr) : QWidget(parent) {}
    void setParts(QWidget *bar, CurrentPageStack *stack) {
        m_bar = bar;
        m_stack = stack;
    }
    void setTabs(const QList<QPushButton *> &tabs) { m_tabs = tabs; }
    /// 搜索跳转：命中页签内隐藏控件时先把对应页签切到前台。
    void activateFor(QWidget *target) {
        if (m_stack == nullptr || target == nullptr)
            return;
        for (int i = 0; i < m_stack->count(); ++i) {
            QWidget *page = m_stack->widget(i);
            if (page == target || page->isAncestorOf(target)) {
                if (m_stack->currentIndex() != i) {
                    m_stack->setCurrentIndex(i);
                    if (i < m_tabs.size())
                        m_tabs.at(i)->setChecked(true);
                    m_stack->updateGeometry();
                    updateGeometry();
                }
                return;
            }
        }
    }
    QSize sizeHint() const override {
        const int w = QWidget::sizeHint().width();
        return QSize(w, heightForWidth(w));
    }
    bool hasHeightForWidth() const override { return true; }
    int heightForWidth(int width) const override {
        const QLayout *lay = layout();
        const int spacing = lay != nullptr ? lay->spacing() : 0;
        int pageHeight = 0;
        if (m_stack != nullptr && m_stack->count() > 0)
            pageHeight = m_stack->heightForWidth(width);
        if (pageHeight < 0)
            pageHeight = m_stack != nullptr ? m_stack->sizeHint().height() : 0;
        const int tabHeight = (m_bar != nullptr && width > 0) ? m_bar->heightForWidth(width)
                                                              : (m_bar != nullptr ? m_bar->sizeHint().height() : 0);
        return tabHeight + spacing + qMax(0, pageHeight);
    }

private:
    QWidget *m_bar = nullptr;
    CurrentPageStack *m_stack = nullptr;
    QList<QPushButton *> m_tabs;
};

constexpr double kNavPi = 3.14159265358979323846;

/// 旧版 pet/context_menus/icons.py 的 16 单位矢量图标（单色描边，深色 #d6d6d6 / 浅色 #595959）。
QPixmap navGlyphPixmap(const QString &name, int size, bool dark,
                       const QColor &stroke = QColor()) {
    const int px = qMax(1, size);
    QPixmap pm(px, px);
    pm.fill(Qt::transparent);
    QPainter painter(&pm);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.scale(px / 16.0, px / 16.0);
    const QColor color = stroke.isValid()
                             ? stroke
                             : QColor(dark ? QStringLiteral("#d6d6d6") : QStringLiteral("#595959"));
    painter.setPen(QPen(color, 1.35, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.setBrush(Qt::NoBrush);
    QPainterPath path;
    if (name == QLatin1String("search")) {
        painter.drawEllipse(QPointF(6.5, 6.5), 4.5, 4.5);
        painter.drawLine(QPointF(9.8, 9.8), QPointF(14.0, 14.0));
    } else if (name == QLatin1String("chat")) {
        painter.drawRoundedRect(QRectF(1.5, 2.0, 13.0, 9.5), 2.4, 2.4);
        path.moveTo(5.2, 11.2);
        path.lineTo(4.0, 14.0);
        path.lineTo(7.4, 11.5);
        painter.drawPath(path);
        painter.drawLine(QPointF(4.6, 6.7), QPointF(11.4, 6.7));
    } else if (name == QLatin1String("update")) {
        painter.drawArc(QRectF(2.0, 2.0, 12.0, 12.0), 35 * 16, 285 * 16);
        const QPointF pts[] = {QPointF(10.7, 1.8), QPointF(14.0, 2.5), QPointF(12.0, 5.3)};
        painter.drawPolygon(QPolygonF(QList<QPointF>(pts, pts + 3)));
    } else if (name == QLatin1String("settings")) {
        QPolygonF gear;
        for (int index = 0; index < 24; ++index) {
            const double angle = -kNavPi / 2 + index * kNavPi / 12;
            const double radius = index % 3 == 1 ? 6.2 : 5.15;
            gear.append(QPointF(8.0 + std::cos(angle) * radius, 8.0 + std::sin(angle) * radius));
        }
        painter.drawPolygon(gear);
        painter.drawEllipse(QPointF(8.0, 8.0), 2.15, 2.15);
    } else if (name == QLatin1String("pet")) {
        painter.drawEllipse(QPointF(8.0, 9.4), 3.8, 3.2);
        const QPointF toes[] = {QPointF(3.8, 5.2), QPointF(6.5, 3.6), QPointF(9.5, 3.6),
                                QPointF(12.2, 5.2)};
        for (const QPointF &pt : toes)
            painter.drawEllipse(pt, 1.25, 1.45);
    } else if (name == QLatin1String("interaction")) {
        painter.drawEllipse(QPointF(7.0, 8.0), 3.0, 3.0);
        painter.drawLine(QPointF(10.0, 10.2), QPointF(13.7, 13.5));
        painter.drawLine(QPointF(2.0, 3.4), QPointF(3.5, 4.9));
        painter.drawLine(QPointF(6.2, 1.5), QPointF(6.2, 3.5));
        painter.drawLine(QPointF(1.5, 8.0), QPointF(3.5, 8.0));
    } else if (name == QLatin1String("template")) {
        painter.drawRoundedRect(QRectF(1.5, 2.0, 5.0, 12.0), 1.0, 1.0);
        painter.drawRoundedRect(QRectF(8.0, 2.0, 6.5, 5.0), 1.0, 1.0);
        painter.drawRoundedRect(QRectF(8.0, 8.5, 6.5, 5.5), 1.0, 1.0);
    } else if (name == QLatin1String("application")) {
        painter.drawRoundedRect(QRectF(2.0, 2.0, 12.0, 12.0), 2.0, 2.0);
        const QPointF dots[] = {QPointF(5.0, 5.0), QPointF(11.0, 5.0), QPointF(5.0, 11.0),
                                QPointF(11.0, 11.0)};
        for (const QPointF &pt : dots)
            painter.drawEllipse(pt, 1.15, 1.15);
    } else if (name == QLatin1String("automation")) {
        painter.drawLine(QPointF(4.0, 4.0), QPointF(11.8, 7.8));
        painter.drawLine(QPointF(4.0, 12.0), QPointF(11.8, 8.2));
        painter.drawEllipse(QPointF(3.5, 3.8), 2.0, 2.0);
        painter.drawEllipse(QPointF(3.5, 12.2), 2.0, 2.0);
        painter.drawEllipse(QPointF(12.5, 8.0), 2.0, 2.0);
    } else if (name == QLatin1String("sound")) {
        path.moveTo(3.0, 6.0);
        path.lineTo(6.0, 6.0);
        path.lineTo(9.5, 3.0);
        path.lineTo(9.5, 13.0);
        path.lineTo(6.0, 10.0);
        path.lineTo(3.0, 10.0);
        path.closeSubpath();
        painter.drawPath(path);
        painter.drawArc(QRectF(10.0, 5.5, 4.0, 5.0), -60 * 16, 120 * 16);
        painter.drawArc(QRectF(9.0, 3.5, 7.0, 9.0), -60 * 16, 120 * 16);
    } else if (name == QLatin1String("save")) {
        painter.drawRoundedRect(QRectF(2.7, 2.2, 10.6, 11.6), 1.3, 1.3);
        painter.drawLine(QPointF(5.9, 2.2), QPointF(5.9, 6.3));
        painter.drawLine(QPointF(5.9, 6.3), QPointF(10.1, 6.3));
        painter.drawLine(QPointF(10.1, 6.3), QPointF(10.1, 2.2));
        painter.drawRoundedRect(QRectF(5.3, 9.9, 5.4, 3.9), 0.7, 0.7);
    } else if (name == QLatin1String("retry")) {
        painter.drawArc(QRectF(2.4, 2.4, 11.2, 11.2), 35 * 16, 285 * 16);
        painter.drawLine(QPointF(10.8, 2.8), QPointF(13.8, 3.2));
        painter.drawLine(QPointF(13.8, 3.2), QPointF(12.4, 6.0));
    }
    return pm;
}

QIcon navGlyphIcon(const QString &name, int size, bool dark,
                   const QColor &stroke = QColor()) {
    return QIcon(navGlyphPixmap(name, size, dark, stroke));
}

/// 主题色查询：沿父链读取 SettingsDialog 在构造时挂上的调色属性（自绘胶囊开关用）。
QColor widgetThemeColor(const QWidget *widget, const char *propertyName,
                        const QColor &fallback) {
    for (const QWidget *p = widget; p != nullptr; p = p->parentWidget()) {
        const QVariant value = p->property(propertyName);
        if (!value.isValid())
            continue;
        const QColor color(value.toString());
        if (color.isValid())
            return color;
    }
    return fallback;
}

/// 旧版 ToggleSwitch + SettingRow 的 C++ 口径：仍继承 QCheckBox（保留 isChecked/toggled/
/// setObjectName 等既有语义与测试），自绘为「左文字（标题 + 灰色说明）+ 右胶囊开关」；
/// 文案里末尾全角括号「（…）」自动拆成说明行（对应旧版 title/hint 两行结构）。
class ToggleSwitch : public QCheckBox {
public:
    explicit ToggleSwitch(QWidget *parent = nullptr) : QCheckBox(parent) {
        setCursor(Qt::PointingHandCursor);
    }
    ToggleSwitch(const QString &text, QWidget *parent = nullptr) : QCheckBox(text, parent) {
        setCursor(Qt::PointingHandCursor);
    }

    QSize sizeHint() const override {
        if (text().isEmpty())
            return QSize(48, 28);
        // 高度按当前实际宽度算（未布局前用 480 估算）；否则 QFormLayout 取到的是
        // 宽行时的矮高度，窄窗口里多行说明会互相压叠。
        const int w = width() > 240 ? width() : 480;
        return QSize(w, heightForWidth(w));
    }
    void resizeEvent(QResizeEvent *event) override {
        QCheckBox::resizeEvent(event);
        const int need = heightForWidth(width());
        if (minimumHeight() != need) {
            setMinimumHeight(need);
            updateGeometry();
        }
    }
    // 自绘胶囊开关：整行（标题、说明与右侧胶囊）都可点；默认 QCheckBox 命中区
    // 只覆盖原生 indicator+文字，右侧胶囊点下去反而没反应。
    bool hitButton(const QPoint &pos) const override { return rect().contains(pos); }
    QSize minimumSizeHint() const override {
        return text().isEmpty() ? QSize(48, 28) : QSize(140, 30);
    }
    bool hasHeightForWidth() const override { return true; }
    int heightForWidth(int w) const override {
        if (text().isEmpty())
            return 28;
        const int textW = qMax(60, w - 38 - 22);
        int h = textHeight(titleText(), 13, static_cast<int>(QFont::Medium), textW);
        const QString hint = hintText();
        if (!hint.isEmpty())
            h += 2 + textHeight(hint, 12, QFont::Normal, textW);
        return qMax(34, h + 16);
    }

protected:
    void paintEvent(QPaintEvent *) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        // 设置窗统一使用角色主题浅色，开关轨道也按浅色取色。
        const bool dark = false;
        const bool on = isChecked();
        const bool enabled = isEnabled();
        const QRectF track(width() - 38.0, (height() - 22.0) / 2.0 + 1.0, 38.0, 20.0);
        const QColor accent = widgetThemeColor(this, "themeAccent",
                                               QColor(QStringLiteral("#4a90d9")));
        QColor trackColor = on ? (dark ? accent.lighter(112) : accent)
                               : widgetThemeColor(this, "themeTrackOff",
                                                  QColor(dark ? QStringLiteral("#3a3a42")
                                                              : QStringLiteral("#dedede")));
        if (!enabled)
            trackColor.setAlphaF(0.45);
        painter.setPen(Qt::NoPen);
        painter.setBrush(trackColor);
        painter.drawRoundedRect(track, 10.0, 10.0);
        const double knobX = track.x() + (on ? 19.0 : 2.0);
        painter.setBrush(QColor(QStringLiteral("#ffffff")));
        painter.setPen(QPen(widgetThemeColor(this, "themeTrackOff",
                                             QColor(dark ? QStringLiteral("#3a3a42")
                                                         : QStringLiteral("#c9c9c9"))),
                            0.5));
        painter.drawEllipse(QRectF(knobX, track.y() + 1.0, 18.0, 18.0));

        const QString title = titleText();
        if (title.isEmpty())
            return;
        const int textW = qMax(60, width() - 38 - 22);
        const QColor titleColor =
            !enabled ? widgetThemeColor(this, "themeInkDisabled",
                                        QColor(dark ? QStringLiteral("#66666e")
                                                    : QStringLiteral("#a6a8ac")))
                     : widgetThemeColor(this, "themeInk",
                                        QColor(dark ? QStringLiteral("#e0e0e6")
                                                    : QStringLiteral("#252525")));
        const QColor hintColor =
            !enabled ? widgetThemeColor(this, "themeInkDisabled",
                                        QColor(dark ? QStringLiteral("#66666e")
                                                    : QStringLiteral("#a6a8ac")))
                     : widgetThemeColor(this, "themeInkMuted",
                                        QColor(dark ? QStringLiteral("#9a9aa3")
                                                    : QStringLiteral("#777777")));
        const int titleH = textHeight(title, 13, static_cast<int>(QFont::Medium), textW);
        const QString hint = hintText();
        const int hintH = hint.isEmpty() ? 0 : textHeight(hint, 12, static_cast<int>(QFont::Normal), textW);
        const int y = (height() - (titleH + (hint.isEmpty() ? 0 : 2 + hintH))) / 2;

        QFont titleFont = font();
        titleFont.setPixelSize(13);
        titleFont.setWeight(QFont::Medium);
        painter.setFont(titleFont);
        painter.setPen(titleColor);
        painter.drawText(QRect(0, y, textW, titleH),
                         Qt::TextWordWrap | Qt::AlignLeft | Qt::AlignTop, title);
        if (!hint.isEmpty()) {
            QFont hintFont = font();
            hintFont.setPixelSize(12);
            painter.setFont(hintFont);
            painter.setPen(hintColor);
            painter.drawText(QRect(0, y + titleH + 2, textW, hintH),
                             Qt::TextWordWrap | Qt::AlignLeft | Qt::AlignTop, hint);
        }
    }

private:
    static QString textPart(const QString &raw, bool wantHint) {
        const int idx = raw.indexOf(QChar(0xFF08));
        const bool hasHint = idx > 0 && raw.endsWith(QChar(0xFF09));
        if (!hasHint)
            return wantHint ? QString() : raw.trimmed();
        return wantHint ? raw.mid(idx + 1, raw.size() - idx - 2).trimmed()
                        : raw.left(idx).trimmed();
    }
    QString titleText() const { return textPart(text(), false); }
    QString hintText() const { return textPart(text(), true); }
    static int textHeight(const QString &text, int pixelSize, int weight, int width) {
        QFont f;
        f.setPixelSize(pixelSize);
        f.setWeight(static_cast<QFont::Weight>(weight));
        const QFontMetrics fm(f);
        const QRect r = fm.boundingRect(QRect(0, 0, width, 10000),
                                        Qt::TextWordWrap | Qt::AlignLeft, text);
        return qMax(fm.height(), r.height());
    }
};
}  // namespace

// ── 分类分页骨架（M4-T11R：域对齐旧版）────────────────────────────────────

namespace {
QWidget *buildTabContent(QWidget *parent, const QList<QWidget *> &cards) {
    auto *content = new QWidget(parent);
    auto *layout = new QVBoxLayout(content);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(18);
    for (QWidget *card : cards) {
        if (card == nullptr)
            continue;
        card->setParent(content);
        layout->addWidget(card);
    }
    layout->addStretch(1);
    return content;
}

QWidget *buildPageShell(QWidget *stackParent, const QString &title, QWidget *content) {
    auto *page = new QWidget(stackParent);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(30, 24, 28, 20);
    layout->setSpacing(12);
    auto *heading = new QLabel(title, page);
    heading->setObjectName(QStringLiteral("pageTitle"));
    layout->addWidget(heading, 0, Qt::AlignLeft);
    content->setMaximumWidth(800);
    auto *scroll = new QScrollArea(page);
    scroll->setObjectName(QStringLiteral("settingsScroll"));
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setAlignment(Qt::AlignHCenter | Qt::AlignTop);
    scroll->setWidget(content);
    layout->addWidget(scroll, 1);
    return page;
}
}  // namespace

QWidget *SettingsDialog::makePage(const QString &title, const QList<QWidget *> &cards) {
    QWidget *content = buildTabContent(nullptr, cards);
    return buildPageShell(m_pages, title, content);
}

QWidget *SettingsDialog::makeTabsPage(
    const QString &title, const QList<QPair<QString, QList<QWidget *>>> &tabs) {
    if (tabs.isEmpty())
        return makePage(title, {});
    auto *container = new TabContainerWidget;
    container->setObjectName(QStringLiteral("settingsTaskTabs"));
    auto *layout = new QVBoxLayout(container);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(12);
    auto *bar = new QWidget(container);
    bar->setObjectName(QStringLiteral("settingsTaskTabBar"));
    bar->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Preferred);
    auto *barLayout = new FlowLayout(bar, 2, 2);
    auto *stack = new CurrentPageStack(container);
    stack->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    container->setParts(bar, stack);
    QList<QPushButton *> tabButtons;
    for (int i = 0; i < tabs.size(); ++i) {
        const auto &tab = tabs.at(i);
        auto *btn = new QPushButton(tab.first, bar);
        btn->setObjectName(QStringLiteral("settingsTaskTab"));
        btn->setCheckable(true);
        btn->setAutoExclusive(true);
        btn->setFocusPolicy(Qt::StrongFocus);
        btn->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
        btn->setAccessibleName(QStringLiteral("切换到") + tab.first);
        connect(btn, &QPushButton::clicked, this, [stack, container, i]() {
            stack->setCurrentIndex(i);
            stack->updateGeometry();
            container->updateGeometry();
        });
        barLayout->addWidget(btn);
        tabButtons.append(btn);
        stack->addWidget(buildTabContent(stack, tab.second));
        if (i == 0)
            btn->setChecked(true);
    }
    container->setTabs(tabButtons);
    layout->addWidget(bar, 0, Qt::AlignLeft);
    layout->addWidget(stack);
    stack->setCurrentIndex(0);
    return buildPageShell(m_pages, title, container);
}

QWidget *SettingsDialog::makeCard(const QString &sectionTitle, QWidget *formWidget) {
    auto *section = new QWidget(this);
    auto *outer = new QVBoxLayout(section);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(7);
    if (!sectionTitle.isEmpty()) {
        auto *label = new QLabel(sectionTitle, section);
        label->setObjectName(QStringLiteral("sectionTitle"));
        outer->addWidget(label);
        if (QLabel *desc = settingsguide::makeDescriptionLabel(sectionTitle, section)) {
            desc->setObjectName(QStringLiteral("sectionDescription"));
            desc->setWordWrap(true);
            outer->addWidget(desc);
        }
    }
    auto *card = new QFrame(section);
    card->setObjectName(QStringLiteral("settingsCard"));
    auto *cardLayout = new QVBoxLayout(card);
    cardLayout->setContentsMargins(0, 6, 0, 6);
    cardLayout->setSpacing(0);
    formWidget->setParent(card);
    if (auto *form = qobject_cast<QFormLayout *>(formWidget->layout())) {
        form->setContentsMargins(16, 6, 16, 6);
        form->setHorizontalSpacing(16);
        form->setVerticalSpacing(4);
        form->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);
        form->setFormAlignment(Qt::AlignLeft | Qt::AlignTop);
        form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        for (int row = 0; row < form->rowCount(); ++row) {
            if (QLayoutItem *item = form->itemAt(row, QFormLayout::LabelRole)) {
                if (QWidget *label = item->widget())
                    label->setProperty("settingLabel", true);
            }
        }
    }
    cardLayout->addWidget(formWidget);
    outer->addWidget(card);
    return section;
}

QWidget *SettingsDialog::makeHint(const QString &text) {
    auto *label = new QLabel(text, this);
    label->setObjectName(QStringLiteral("settingHint"));
    label->setWordWrap(true);
    return label;
}

namespace {

/// 旧版 SettingRow 口径的普通设置行：左（标题 + 灰色说明）右（控件）；stacked 时控件另起一行。
QWidget *settingRowWidget(const QString &title, const QString &hint, QWidget *control,
                          QWidget *parent, bool stacked = false) {
    auto *row = new QWidget(parent);
    auto *titleLabel = new QLabel(title, row);
    titleLabel->setObjectName(QStringLiteral("settingLabel"));
    titleLabel->setWordWrap(true);
    auto *hintLabel = new QLabel(hint, row);
    hintLabel->setObjectName(QStringLiteral("settingHint"));
    hintLabel->setWordWrap(true);
    hintLabel->setVisible(!hint.isEmpty());
    if (control != nullptr) {
        control->setParent(row);
        control->setAccessibleName(title);
        if (!hint.isEmpty())
            control->setAccessibleDescription(hint);
    }
    if (stacked) {
        auto *outer = new QVBoxLayout(row);
        outer->setContentsMargins(0, 10, 0, 10);
        outer->setSpacing(0);
        outer->addWidget(titleLabel);
        outer->addWidget(hintLabel);
        outer->addSpacing(7);
        if (control != nullptr)
            outer->addWidget(control);
    } else {
        auto *outer = new QHBoxLayout(row);
        outer->setContentsMargins(0, 10, 0, 10);
        outer->setSpacing(18);
        auto *copy = new QVBoxLayout;
        copy->setContentsMargins(0, 0, 0, 0);
        copy->setSpacing(2);
        copy->addWidget(titleLabel);
        copy->addWidget(hintLabel);
        copy->addStretch(1);
        outer->addLayout(copy, 1);
        if (control != nullptr)
            outer->addWidget(control, 0, Qt::AlignRight | Qt::AlignVCenter);
    }
    return row;
}

QWidget *addSettingRow(QFormLayout *form, const QString &title, const QString &hint,
                       QWidget *control, bool stacked = false) {
    if (form == nullptr)
        return nullptr;
    QWidget *row = settingRowWidget(title, hint, control, form->parentWidget(), stacked);
    form->addRow(row);
    return row;
}

}  // namespace

SettingsDialog::SettingsDialog(const uitheme::Theme &theme, const QString &assetsDir,
                               const Config &current, const QString &userDataDir,
                               QWidget *parent)
    : QDialog(parent), m_base(current), m_assetsDir(assetsDir),
      m_userDataDir(userDataDir), m_theme(theme) {
    setWindowTitle(QStringLiteral("桌宠设置"));
    // 标题栏图标（旧版 modern_settings_dialog → load_application_icon）。
    setWindowIcon(loadApplicationIcon(m_assetsDir));
    resize(800, 560);
    setMinimumSize(720, 500);
    // 旧版设置窗 1:1 复刻：跟随系统深浅色（UiTheme::settingsStyleSheet 原样移植）、
    // 侧栏「保存并退出」+ 搜索 + 图标九域 + 底部命令组；主区大标题 + 页内页签 +
    // 圆角卡片 + 胶囊开关（旧版 settings_theme_qss.py / settings_widgets.py 口径）。
    // 设置窗统一使用角色主题浅色（蓝白 / 橙白），不跟随系统深色变成黑底。
    const bool darkPalette = false;
    const uitheme::ThemePalette palette = uitheme::paletteForTheme(theme);
    const QString accentFocus = darkPalette ? palette.darkAccent : palette.accentStrong;
    // 自绘胶囊开关沿父链读取这些主题色属性（浅/深各一套语义色）。
    setProperty("themeAccent", palette.accent);
    setProperty("themeTrackOff",
                darkPalette ? palette.darkBorderStrong : palette.borderStrong);
    setProperty("themeInk", darkPalette ? palette.darkText : palette.ink);
    setProperty("themeInkMuted", darkPalette ? palette.darkMuted : palette.inkMuted);
    setProperty("themeInkDisabled", darkPalette ? palette.darkFaint : palette.inkDisabled);
    setStyleSheet(uitheme::settingsStyleSheet(theme)
                  + QStringLiteral("[searchMatch=\"true\"]{border:1px solid %1;"
                                   "background:%2;border-radius:4px;}")
                        .arg(accentFocus,
                             darkPalette ? palette.darkSelected : palette.accentSoft));
    const QColor navIconNormal(darkPalette ? palette.darkMuted : palette.inkMuted);
    const QColor navIconAccent(accentFocus);
    auto makeNavIcon = [&](const QString &name, const QColor &normal) {
        QIcon icon;
        icon.addPixmap(navGlyphPixmap(name, 16, darkPalette, normal), QIcon::Normal,
                       QIcon::Off);
        icon.addPixmap(navGlyphPixmap(name, 16, darkPalette, navIconAccent), QIcon::Selected,
                       QIcon::On);
        return icon;
    };

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);
    auto *body = new QHBoxLayout;
    body->setSpacing(0);
    body->setContentsMargins(0, 0, 0, 0);
    root->addLayout(body, 1);

    // ---- 左侧分类导航 ----
    auto *sidebarPane = new QWidget(this);
    sidebarPane->setObjectName(QStringLiteral("sidebarPane"));
    sidebarPane->setFixedWidth(200);
    auto *sideLayout = new QVBoxLayout(sidebarPane);
    sideLayout->setContentsMargins(12, 16, 12, 12);
    sideLayout->setSpacing(3);

    auto *saveExitBtn = new QPushButton(QStringLiteral("保存并退出"), sidebarPane);
    saveExitBtn->setObjectName(QStringLiteral("saveAndExit"));
    saveExitBtn->setIcon(navGlyphIcon(QStringLiteral("save"), 16, darkPalette,
                                      navIconAccent));
    saveExitBtn->setToolTip(QStringLiteral(
        "写入设置并关闭窗口。只有点这个按钮才会保存；直接关窗（X 或 Esc）不保存，"
        "本次改动会丢弃。"));
    saveExitBtn->setAutoDefault(false);
    saveExitBtn->setDefault(false);
    sideLayout->addWidget(saveExitBtn);
    connect(saveExitBtn, &QPushButton::clicked, this, &SettingsDialog::accept);

    // 设置搜索（M4-T36，对齐旧版 settingsSearch / searchStatus）：Ctrl+F 聚焦，
    // 输入即时切页并高亮命中控件，回车循环跳到下一项。
    m_searchEdit = new QLineEdit(sidebarPane);
    m_searchEdit->setObjectName(QStringLiteral("settingsSearch"));
    m_searchEdit->setPlaceholderText(QStringLiteral("搜索设置…"));
    m_searchEdit->setClearButtonEnabled(true);
    m_searchEdit->addAction(navGlyphIcon(QStringLiteral("search"), 16, darkPalette,
                                         navIconNormal),
                            QLineEdit::LeadingPosition);
    sideLayout->addWidget(m_searchEdit);
    m_searchStatus = new QLabel(sidebarPane);
    m_searchStatus->setObjectName(QStringLiteral("searchStatus"));
    m_searchStatus->setWordWrap(true);
    m_searchStatus->hide();
    sideLayout->addWidget(m_searchStatus);

    m_sidebar = new QListWidget(sidebarPane);
    m_sidebar->setObjectName(QStringLiteral("settingsSidebar"));
    m_sidebar->setIconSize(QSize(18, 18));
    m_sidebar->setSpacing(1);
    const QList<QPair<QString, QString>> navItems{
        {QStringLiteral("常规"), QStringLiteral("settings")},
        {QStringLiteral("桌宠"), QStringLiteral("pet")},
        {QStringLiteral("互动"), QStringLiteral("interaction")},
        {QStringLiteral("菜单"), QStringLiteral("application")},
        {QStringLiteral("功能"), QStringLiteral("template")},
        {QStringLiteral("DSH 连接"), QStringLiteral("chat")},
        {QStringLiteral("Agent 联动"), QStringLiteral("automation")},
        {QStringLiteral("TTS"), QStringLiteral("sound")},
        {QStringLiteral("更新"), QStringLiteral("update")},
    };
    for (const auto &item : navItems) {
        auto *entry = new QListWidgetItem(makeNavIcon(item.second, navIconNormal), item.first);
        entry->setSizeHint(QSize(0, 34));
        m_sidebar->addItem(entry);
    }
    sideLayout->addWidget(m_sidebar, 1);

    // 全局兜底命令组（旧版 settings_reset_defaults.create_reset_button）：
    // 「重置设置…」整行 + 「配置导出 / 配置导入」并排 + 底部版本号。
    m_resetDefaultsBtn = new QPushButton(QStringLiteral("重置设置…"), sidebarPane);
    m_resetDefaultsBtn->setObjectName(QStringLiteral("resetDefaults"));
    m_resetDefaultsBtn->setIcon(navGlyphIcon(QStringLiteral("retry"), 16, darkPalette,
                                             navIconNormal));
    m_resetDefaultsBtn->setToolTip(QStringLiteral(
        "把桌宠设置恢复为默认值；保留 AI 密钥、桌宠档案与会话历史；开机自启按默认关闭。"));
    m_exportConfigBtn = new QPushButton(QStringLiteral("配置导出"), sidebarPane);
    m_exportConfigBtn->setObjectName(QStringLiteral("exportConfig"));
    m_exportConfigBtn->setToolTip(QStringLiteral("把当前全部设置导出为 JSON 文件（可直接再导入）。"));
    m_importConfigBtn = new QPushButton(QStringLiteral("配置导入"), sidebarPane);
    m_importConfigBtn->setObjectName(QStringLiteral("importConfig"));
    m_importConfigBtn->setToolTip(QStringLiteral("从 JSON 文件导入设置，只接受本应用认识的配置键。"));
    for (QPushButton *btn : {m_resetDefaultsBtn, m_exportConfigBtn, m_importConfigBtn}) {
        btn->setAutoDefault(false);
        btn->setDefault(false);
    }
    sideLayout->addWidget(m_resetDefaultsBtn);
    auto *pairRow = new QWidget(sidebarPane);
    auto *pairLayout = new QHBoxLayout(pairRow);
    pairLayout->setContentsMargins(0, 0, 0, 0);
    pairLayout->setSpacing(6);
    pairLayout->addWidget(m_exportConfigBtn, 1);
    pairLayout->addWidget(m_importConfigBtn, 1);
    sideLayout->addWidget(pairRow);
    auto *versionFooter = new QLabel(QStringLiteral("版本 v" PET_CPP_VERSION), sidebarPane);
    versionFooter->setObjectName(QStringLiteral("settingsVersion"));
    versionFooter->setAlignment(Qt::AlignCenter);
    versionFooter->setToolTip(QStringLiteral("当前运行版本"));
    versionFooter->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    sideLayout->addWidget(versionFooter);
    connect(m_resetDefaultsBtn, &QPushButton::clicked, this, &SettingsDialog::onResetDefaults);
    connect(m_exportConfigBtn, &QPushButton::clicked, this, &SettingsDialog::onExportConfig);
    connect(m_importConfigBtn, &QPushButton::clicked, this, &SettingsDialog::onImportConfig);

    body->addWidget(sidebarPane);

    m_pages = new QStackedWidget(this);
    body->addWidget(m_pages, 1);
    // 功能模块卡片业务域宿主（卡片本体稍后在「功能模块激活」构建时挂入）。
    m_liveFeatureHost = formHost(this);
    m_liveFeatureLayout = new QVBoxLayout(m_liveFeatureHost);
    m_liveFeatureLayout->setContentsMargins(0, 0, 0, 0);
    m_liveFeatureLayout->setSpacing(8);
    m_agentFeatureHost = formHost(this);
    m_agentFeatureLayout = new QVBoxLayout(m_agentFeatureHost);
    m_agentFeatureLayout->setContentsMargins(0, 0, 0, 0);
    m_agentFeatureLayout->setSpacing(8);
    // 各页页签的卡片收集（key = 「域/页签」）；所有页面控件构造完后按旧版九域统一装配。
    QHash<QString, QList<QWidget *>> tabCards;
    // 功能模块激活卡：每张卡跟随业务页（D91，旧版 settings_features EXTERNAL_CARDS）。
    QHash<QString, QWidget *> featureFrames;

    // ════ 常规：应用启动 ════
    {
        QWidget *appHost = formHost(this);
        auto *appForm = new QFormLayout(appHost);
        // 系统自启配置是唯一真相（不进 config.json），勾选状态直接查注册表；
        // 保存时即时生效并回读验证。
        m_autostart = new ToggleSwitch(
            QStringLiteral("开机自启（登录系统后自动启动桌宠。）"), appHost);
        m_autostart->setChecked(AutoStart::isEnabled());
        appForm->addRow(m_autostart);
#ifdef Q_OS_WIN
        m_runElevated = new ToggleSwitch(
            QStringLiteral("以管理员权限运行（以管理员权限重启桌宠（重启后生效；影响所有桌宠）。"
                           "启动时系统会弹出管理员授权确认，拒绝则本次不启动桌宠。提权可改变部分"
                           "安全软件对桌宠的自动处置，但不等于防误杀：被 360/反作弊误报时，请在其"
                           "信任区添加桌宠主程序并提交误报申诉。注意：提权期间无法从普通权限窗口"
                           "拖放文件到桌宠（文件解读的拖图入口会失效）。）"),
            appHost);
        m_runElevated->setObjectName(QStringLiteral("runElevated"));
        m_runElevated->setChecked(current.runElevated);
        appForm->addRow(m_runElevated);
#endif
        // 旧版设置页没有「启动后自动检查更新」这一行：控件保留（保存/搜索兼容），不挂进布局。
        m_autoUpdate = new ToggleSwitch(QStringLiteral("启动后自动检查更新（手动「检查更新」不受影响）"), appHost);
        m_autoUpdate->setChecked(current.autoUpdateEnabled);
        m_autoUpdate->hide();

        // 窗口与系统（M4-T27，旧版「常规 · 窗口与系统」分组）：全屏隐藏 / 全屏穿透 /
        // 录屏隐藏（仅 Windows 生效项标 Windows 口径）/ 跨屏 / 桌面通知。
        QWidget *windowHost = formHost(this);
        auto *windowForm = new QFormLayout(windowHost);
        QWidget *captureHost = nullptr;
#ifdef Q_OS_WIN
        m_onTop = new ToggleSwitch(
            QStringLiteral("窗口置顶（始终将桌宠保持在其他窗口上方。）"), windowHost);
        m_onTop->setObjectName(QStringLiteral("onTopCheck"));
        m_onTop->setChecked(current.onTop);
        windowForm->addRow(m_onTop);

        m_autoHideFullscreen = new ToggleSwitch(
            QStringLiteral("全屏时自动隐藏（全屏游戏或视频期间自动隐藏桌宠，并同时进入免打扰："
                           "普通提醒先攒着，退出全屏后统一汇报；审批、提问、报错这类要你回应的"
                           "提示不受影响，任何时候都会冒出来。）"), windowHost);
        m_autoHideFullscreen->setObjectName(QStringLiteral("windowAutoHideFullscreen"));
        m_autoHideFullscreen->setChecked(current.autoHideFullscreen);
        windowForm->addRow(m_autoHideFullscreen);

        m_fullscreenPassthrough = new ToggleSwitch(
            QStringLiteral("全屏时鼠标穿透（全屏游戏或视频期间桌宠不隐藏，而是整窗鼠标穿透："
                           "看得见、点不到，不会挡住游戏里的点击。隐藏优先：同时开着「全屏时"
                           "自动隐藏」时先按隐藏处理，要用穿透请关闭那一项。）"), windowHost);
        m_fullscreenPassthrough->setObjectName(QStringLiteral("windowFullscreenPassthrough"));
        m_fullscreenPassthrough->setChecked(current.fullscreenPassthrough);
        windowForm->addRow(m_fullscreenPassthrough);

        m_hideFromCapture = new ToggleSwitch(
            QStringLiteral("不出现在截屏/录屏（让桌宠不出现在截屏、录屏和直播画面里"
                           "（Windows 捕获排除）。⚠ 与「直播捕获兼容」同时开启时，直播/录屏"
                           "软件的窗口捕获也会看不到桌宠（Windows 的捕获排除对截图与录屏"
                           "一视同仁）。）"), windowHost);
        m_hideFromCapture->setObjectName(QStringLiteral("windowHideFromCapture"));
        m_hideFromCapture->setChecked(current.hideFromCapture);
        windowForm->addRow(m_hideFromCapture);

        // 直播捕获兼容（M4-T63，旧版 stream_capture_mode）：Tool → 普通顶层窗 + 标题。
        captureHost = formHost(this);
        auto *captureForm = new QFormLayout(captureHost);
        m_streamCaptureMode = new ToggleSwitch(
            QStringLiteral("直播捕获兼容（让 OBS 等工具能够枚举并捕获桌宠窗口；OBS 捕获方式请选 "
                           "Windows 10（1903 及以上），BitBlt 会是黑屏。保存后立即生效。"), captureHost);
        m_streamCaptureMode->setObjectName(QStringLiteral("windowStreamCaptureMode"));
        m_streamCaptureMode->setChecked(current.streamCaptureMode);
        captureForm->addRow(m_streamCaptureMode);
#endif
#ifdef Q_OS_MACOS
        m_showDockIcon = new ToggleSwitch(
            QStringLiteral("显示 Dock 图标（关闭后桌宠仍常驻，可从菜单栏托盘图标恢复）"),
            windowHost);
        m_showDockIcon->setObjectName(QStringLiteral("showDockIcon"));
        m_showDockIcon->setChecked(current.showDockIcon);
        windowForm->addRow(m_showDockIcon);
#endif
        m_allowCrossScreen = new ToggleSwitch(
            QStringLiteral("允许桌宠跨屏（开启后，桌宠可以被直接拖到任意一块显示器上；默认关闭，"
                           "保存后立即生效。有多块屏且任一块屏的缩放不是 100% 时，每块屏各自有一张"
                           "合成窗，桌宠按它所在那块屏的缩放呈现；多块屏的缩放全是 100% 时，"
                           "仍是一张合成窗铺满整个桌面。关闭时所有桌宠只留在启动时那块屏，"
                           "拖不过去；各宠原来记着的屏与位置不会被清掉，重新开启后仍回到各自"
                           "那块屏的原位置。）"), windowHost);
        m_allowCrossScreen->setObjectName(QStringLiteral("windowAllowCrossScreen"));
        m_allowCrossScreen->setChecked(current.allowCrossScreen);
        windowForm->addRow(m_allowCrossScreen);

        // 系统通知归「DSH 连接 → 通知与朗读」，网络信息归「菜单 → 菜单编排」（旧版位置）。
        m_systemNotifications = new ToggleSwitch(
            QStringLiteral("系统通知（对话完成 / 生成失败 / 需要授权时，即使切走窗口也会在桌面"
                           "右下角提醒。）"), windowHost);
        m_systemNotifications->setObjectName(QStringLiteral("systemNotificationsEnabled"));
        m_systemNotifications->setChecked(current.systemNotificationsEnabled);
        m_networkInfoMenu = new ToggleSwitch(
            QStringLiteral("「网络信息」菜单入口（右键菜单里显示「网络信息」：公网 IP、IP 属地"
                           "（及是否在中国大陆）、Google / GitHub 可达性。只在打开弹窗时取一次"
                           "（约 1 KB），不轮询；关掉后菜单里保留该入口并置灰，悬停能看到关闭"
                           "原因。）"), windowHost);
        m_networkInfoMenu->setObjectName(QStringLiteral("networkInfoMenuEnabled"));
        m_networkInfoMenu->setChecked(current.networkInfoMenuEnabled);
        m_networkInfoMenu->hide();

        tabCards[QStringLiteral("general/startup")].append(
            makeCard(QStringLiteral("应用启动"), appHost));
        tabCards[QStringLiteral("general/window")].append(
            makeCard(QStringLiteral("窗口与系统"), windowHost));
        if (captureHost != nullptr)
            tabCards[QStringLiteral("general/capture")].append(
                makeCard(QStringLiteral("直播捕获（高级）"), captureHost));
    }

    // ════ 桌宠行为：显示 + 动画与移动 + 拖拽与弹射（旧版域内标签口径）════
    {
        QWidget *displayHost = formHost(this);
        auto *displayForm = new QFormLayout(displayHost);
        m_character = new QComboBox(displayHost);
        m_character->setObjectName(QStringLiteral("characterCombo"));
        collectCharacters(assetsDir, current.character);
        // 旧版「显示」页不摆角色下拉（角色在「角色与素材」页）；控件保留供保存/绑定。
        m_character->hide();
        // 桌宠大小（M4-T23，旧版 scale：SCALE_STEPS 四档，标签按 640 画布宽换算 px）。
        m_petScale = new QComboBox(displayHost);
        {
            QList<double> scales = {0.5, 0.72, 0.85, 1.0};
            const double curScale = qIsFinite(current.scale) && current.scale > 0.0
                                        ? qBound(0.1, current.scale, 4.0)
                                        : 0.72;
            bool listed = false;
            for (double s : scales) {
                if (std::abs(s - curScale) < 0.001)
                    listed = true;
            }
            if (!listed) {
                scales.append(curScale);
                std::sort(scales.begin(), scales.end());
            }
            for (double s : scales) {
                m_petScale->addItem(
                    QStringLiteral("%1 px").arg(qRound(CharacterLibrary::kCanvasWidth * s)), s);
            }
            int idx = -1;
            for (int i = 0; i < m_petScale->count(); ++i) {
                if (std::abs(m_petScale->itemData(i).toDouble() - curScale) < 0.001) {
                    idx = i;
                    break;
                }
            }
            m_petScale->setCurrentIndex(idx >= 0 ? idx : 1);
        }
        addSettingRow(displayForm, QStringLiteral("桌宠大小"),
                      QStringLiteral("调整桌宠在桌面上的显示尺寸。"), m_petScale);

        // 气泡文字缩放（M4-T24，旧版 bubble_text_scale 50–300%）：字号与换行宽度等比。
        m_bubbleTextScale = new QSpinBox(displayHost);
        m_bubbleTextScale->setRange(50, 300);
        m_bubbleTextScale->setSingleStep(5);
        m_bubbleTextScale->setSuffix(QStringLiteral(" %"));
        m_bubbleTextScale->setValue(qBound(50, current.bubbleTextScale, 300));
        addSettingRow(displayForm, QStringLiteral("气泡文字大小"),
                      QStringLiteral("气泡里文字的显示尺寸：气泡与字号一起等比放大（100% 为默认）。"
                                     "大屏上嫌气泡字小时调大；审批/提问气泡为固定布局，不随本项变化。"),
                      m_bubbleTextScale);
        // 气泡方案（R89：跟随角色主题 / 暖黄 / 柔蓝；dafeiyu 系柔蓝、xiaoke 暖黄）。
        m_bubbleStyle = new QComboBox(displayHost);
        m_bubbleStyle->setObjectName(QStringLiteral("selfTalkBubbleStyle"));
        m_bubbleStyle->addItem(
            QStringLiteral("跟随角色主题（dafeiyu 柔蓝 / xiaoke 暖黄）"),
            QStringLiteral("follow_theme"));
        for (const bubblestyle::Preset &p : bubblestyle::presets())
            m_bubbleStyle->addItem(p.label, p.id);
        m_bubbleStyle->setCurrentIndex(m_bubbleStyle->findData(
            bubblestyle::cleanStyle(current.selfTalkBubbleStyle)));
        m_bubbleStyle->hide();  // 旧版「气泡方案」在 互动 · 自言自语

        // 桌宠不透明度（M4-T24，旧版 pet_opacity 10–100%）。
        m_petOpacity = new QSpinBox(displayHost);
        m_petOpacity->setRange(10, 100);
        m_petOpacity->setSingleStep(5);
        m_petOpacity->setSuffix(QStringLiteral(" %"));
        m_petOpacity->setValue(qBound(10, current.petOpacity, 100));
        addSettingRow(displayForm, QStringLiteral("不透明度"),
                      QStringLiteral("调整桌宠窗口的整体透明度；100% 为完全不透明。"), m_petOpacity);
        // 导入角色包（M4-T10-7）：选目录 → 校验 videos/manifest.json → 拷到
        // <userDataDir>/characters/<id> → 重载下拉；角色素材重启加载，保存后提示。
        if (!userDataDir.isEmpty()) {
            auto *importRow = new QHBoxLayout();
            auto *importBtn = new QPushButton(QStringLiteral("导入角色包…"), displayHost);
            m_importStatus = new QLabel(displayHost);
            m_importStatus->setWordWrap(true);
            m_importStatus->setObjectName(QStringLiteral("settingHint"));
            importRow->addWidget(importBtn);
            importRow->addWidget(m_importStatus, 1);
            importBtn->hide();
            m_importStatus->hide();
            connect(importBtn, &QPushButton::clicked, this, [this]() {
                const QString source = QFileDialog::getExistingDirectory(
                    this, QStringLiteral("选择角色包目录（含 videos/manifest.json）"),
                    m_userDataDir);
                if (source.isEmpty())
                    return;
                const QString manifest =
                    QDir(source).filePath(QStringLiteral("videos/manifest.json"));
                if (!QFileInfo::exists(manifest)) {
                    m_importStatus->setText(QStringLiteral("所选目录没有 videos/manifest.json，不是角色包。"));
                    return;
                }
                // 包名：根 character.json 的 name → manifest.json 的 name → 目录名。
                QString packName = QFileInfo(source).fileName();
                const QString packIndex = QDir(source).filePath(QStringLiteral("character.json"));
                for (const QString &probe : {packIndex, manifest}) {
                    QFile file(probe);
                    if (!file.open(QIODevice::ReadOnly))
                        continue;
                    const QJsonObject obj =
                        QJsonDocument::fromJson(file.readAll()).object();
                    const QString name = obj.value(QStringLiteral("name")).toString().trimmed();
                    if (!name.isEmpty()) {
                        packName = name;
                        break;
                    }
                }
                QString dirId = packName;
                dirId.remove(QRegularExpression(QStringLiteral("[^A-Za-z0-9\\u4e00-\\u9fa5_-]")));
                if (dirId.isEmpty())
                    dirId = QStringLiteral("pack_%1").arg(QDateTime::currentSecsSinceEpoch());
                const QString target =
                    QDir(m_userDataDir).filePath(QStringLiteral("characters/%1").arg(dirId));
                if (QDir(target).exists()) {
                    m_importStatus->setText(
                        QStringLiteral("已存在同名角色包：%1（请先移除 %2 再导入）。")
                            .arg(dirId, target));
                    return;
                }
                if (!QDir().mkpath(QFileInfo(target).absolutePath())) {
                    m_importStatus->setText(QStringLiteral("创建目标目录失败。"));
                    return;
                }
                if (!copyDir(source, target)) {
                    QDir(target).removeRecursively();
                    m_importStatus->setText(QStringLiteral("拷贝角色包失败，已清理半成品。"));
                    return;
                }
                qInfo().noquote() << "角色包已导入：" << source << "→" << target;
                m_character->clear();
                collectCharacters(m_assetsDir, m_base.character);
                int index = m_character->findData(dirId);
                if (index >= 0)
                    m_character->setCurrentIndex(index);
                m_importStatus->setText(
                    QStringLiteral("已导入角色包「%1」。选中后点「保存」，重启桌宠生效。").arg(packName));
            });
        }

        QWidget *animHost = formHost(this);
        auto *animForm = new QFormLayout(animHost);

        // 播放速率（M4-T23，旧版 playback_speed：0.5/0.75/1.0/1.25/1.5/2.0/3.0/4.0，
        // 配置里若是列表外的值则追加保当前值）。
        m_playbackSpeed = new QComboBox(animHost);
        {
            QList<double> speeds = {0.5, 0.75, 1.0, 1.25, 1.5, 2.0, 3.0, 4.0};
            const double curSpeed = qIsFinite(current.playbackSpeed) && current.playbackSpeed > 0.0
                                        ? qBound(0.1, current.playbackSpeed, 8.0)
                                        : 1.0;
            bool listed = false;
            for (double s : speeds) {
                if (std::abs(s - curSpeed) < 0.001)
                    listed = true;
            }
            if (!listed) {
                speeds.append(curSpeed);
                std::sort(speeds.begin(), speeds.end());
            }
            for (double s : speeds)
                m_playbackSpeed->addItem(QStringLiteral("%1x").arg(s), s);
            int idx = -1;
            for (int i = 0; i < m_playbackSpeed->count(); ++i) {
                if (std::abs(m_playbackSpeed->itemData(i).toDouble() - curSpeed) < 0.001) {
                    idx = i;
                    break;
                }
            }
            m_playbackSpeed->setCurrentIndex(idx >= 0 ? idx : 2);
        }
        addSettingRow(animForm, QStringLiteral("播放速率"),
                      QStringLiteral("控制这只桌宠动画的播放速度。"), m_playbackSpeed);

        // 动画间隔与闲置省电降帧（M4-T49）。
        m_animationGap = new QDoubleSpinBox(animHost);
        m_animationGap->setObjectName(QStringLiteral("animationGap"));
        m_animationGap->setRange(0.0, 3600.0);
        m_animationGap->setSingleStep(0.5);
        m_animationGap->setDecimals(1);
        m_animationGap->setSuffix(QStringLiteral(" 秒"));
        m_animationGap->setValue(qBound(0.0, current.animationGapSeconds, 3600.0));
        addSettingRow(animForm, QStringLiteral("动作等待间隔"),
                      QStringLiteral("非待机动作之间的休息时间；0 秒表示连续播放。"), m_animationGap);

        m_idleLowFpsCheck = new ToggleSwitch(
            QStringLiteral("省电模式（一段时间不操作桌宠时，动画按半帧率呈现（24fps 素材 → 12fps 效果）"
                           "并停止后台动画预热，任何交互立即恢复全帧率。）"), animHost);
        m_idleLowFpsCheck->setObjectName(QStringLiteral("idleLowFpsEnabled"));
        m_idleLowFpsCheck->setChecked(current.idleLowFpsEnabled);
        animForm->addRow(m_idleLowFpsCheck);

        m_idleLowFpsThreshold = new QDoubleSpinBox(animHost);
        m_idleLowFpsThreshold->setObjectName(QStringLiteral("idleLowFpsThreshold"));
        m_idleLowFpsThreshold->setRange(1.0, 3600.0);
        m_idleLowFpsThreshold->setSingleStep(1.0);
        m_idleLowFpsThreshold->setDecimals(1);
        m_idleLowFpsThreshold->setSuffix(QStringLiteral(" 秒"));
        m_idleLowFpsThreshold->setValue(qBound(1.0, current.idleLowFpsThreshold, 3600.0));
        m_idleLowFpsThreshold->hide();  // 旧版设置页不暴露阈值（仅内部/导入导出保留）
        connect(m_idleLowFpsCheck, &QCheckBox::toggled, m_idleLowFpsThreshold,
                &QWidget::setEnabled);
        m_idleLowFpsThreshold->setEnabled(current.idleLowFpsEnabled);

        m_noMove = new ToggleSwitch(QStringLiteral("不移动（暂停桌宠在桌面上的自动移动。）"),
                                    animHost);
        m_noMove->setChecked(current.noMove);
        animForm->addRow(m_noMove);

        QWidget *positionHost = formHost(this);
        auto *positionForm = new QFormLayout(positionHost);
        m_lockPosition = new ToggleSwitch(
            QStringLiteral("锁定位置（桌宠固定不动，无法拖动；点击互动仍有效）"), positionHost);
        m_lockPosition->setChecked(current.lockPosition);
        positionForm->addRow(m_lockPosition);
        tabCards[QStringLiteral("interaction/position")].append(
            makeCard(QStringLiteral("位置"), positionHost));

        QWidget *dragHost = formHost(this);
        auto *dragForm = new QFormLayout(dragHost);
        m_dragPhysics = new ToggleSwitch(QStringLiteral("拖动物理（启用拖拽惯性、重力和边缘反弹。）"),
                                         dragHost);
        m_dragPhysics->setChecked(current.dragPhysics);
        dragForm->addRow(m_dragPhysics);

        // 拖拽与弹射输入开关（M4-T23，旧版键 drop_gravity / throw_strength / slingshot_enabled / shift_drag）。
        m_dropGravity = new ToggleSwitch(
            QStringLiteral("静止放手下落（松开鼠标时如果宠物几乎没移动，它不再停在半空，而是自然落下、"
                           "落地静止；贴地松手不会弹起。与「拖动物理」无关：关掉拖动物理后甩出惯性"
                           "依然不生效。）"), dragHost);
        m_dropGravity->setChecked(current.dropGravity);
        dragForm->addRow(m_dropGravity);

        m_throwStrength = new QComboBox(dragHost);
        m_throwStrength->addItem(QStringLiteral("轻"), QStringLiteral("gentle"));
        m_throwStrength->addItem(QStringLiteral("标准"), QStringLiteral("standard"));
        m_throwStrength->addItem(QStringLiteral("强"), QStringLiteral("strong"));
        m_throwStrength->addItem(QStringLiteral("疯狂"), QStringLiteral("crazy"));
        const int strengthIndex =
            m_throwStrength->findData(physics::normalizeThrowStrength(current.throwStrength));
        m_throwStrength->setCurrentIndex(strengthIndex >= 0 ? strengthIndex : 1);
        addSettingRow(dragForm, QStringLiteral("甩出力度"),
                      QStringLiteral("控制桌宠被甩出或弹射发射时的最大速度限制。"),
                      m_throwStrength);
        connect(m_dragPhysics, &QCheckBox::toggled, m_throwStrength, &QWidget::setEnabled);
        m_throwStrength->setEnabled(current.dragPhysics);

        m_slingshot = new ToggleSwitch(
            QStringLiteral("弹弓弹射（拖拽桌宠时点击右键进入蓄力瞄准，松开左键弹射飞出"
                           "（Esc或右键取消）。）"), dragHost);
        m_slingshot->setChecked(current.slingshotEnabled);
        dragForm->addRow(m_slingshot);
        m_shiftDrag = new ToggleSwitch(
            QStringLiteral("SHIFT+左键拖动（开启后必须按住 SHIFT 再左键才能拖动桌宠。）"),
            dragHost);
        m_shiftDrag->setChecked(current.shiftDrag);
        dragForm->addRow(m_shiftDrag);

        // 边缘探头（M4-T28，旧键 edge_probe_enabled，默认关）。
        QWidget *probeHost = formHost(this);
        auto *probeForm = new QFormLayout(probeHost);
        m_edgeProbe = new ToggleSwitch(
            QStringLiteral("边缘探头（拖到屏幕左/右边缘后自动以 45° 探头姿态窥视；点击真实角色会拉直"
                           "约 5 秒后自动退回。）"),
            probeHost);
        m_edgeProbe->setObjectName(QStringLiteral("edgeProbeEnabled"));
        m_edgeProbe->setChecked(current.edgeProbeEnabled);
        probeForm->addRow(m_edgeProbe);

        // 多开碰撞（M4-T63，旧版 7 键）：主组 2 开关 + 「碰撞参数（高级）」5 项。
        QWidget *collisionHost = formHost(this);
        auto *collisionForm = new QFormLayout(collisionHost);
        const collision::Settings cs = collision::clean(current.collision);
        m_collisionEnabled = new ToggleSwitch(
            QStringLiteral("碰撞开关（多开桌宠之间发生碰撞物理互动。开启鼠标穿透的桌宠仍会参与碰撞，"
                           "锁定位置的桌宠作为固定障碍。）"), collisionHost);
        m_collisionEnabled->setObjectName(QStringLiteral("collisionEnabled"));
        m_collisionEnabled->setChecked(cs.enabled);
        collisionForm->addRow(m_collisionEnabled);

        m_collisionSoundEnabled = new ToggleSwitch(
            QStringLiteral("碰撞音效（碰撞时播放音效反馈。）"), collisionHost);
        m_collisionSoundEnabled->setObjectName(QStringLiteral("collisionSoundEnabled"));
        m_collisionSoundEnabled->setChecked(cs.soundEnabled);
        collisionForm->addRow(m_collisionSoundEnabled);

        QWidget *collisionAdvHost = formHost(this);
        auto *collisionAdvForm = new QFormLayout(collisionAdvHost);
        m_collisionRestitution = new QDoubleSpinBox(collisionAdvHost);
        m_collisionRestitution->setObjectName(QStringLiteral("collisionRestitution"));
        m_collisionRestitution->setRange(0.0, 1.0);
        m_collisionRestitution->setDecimals(2);
        m_collisionRestitution->setSingleStep(0.02);
        m_collisionRestitution->setValue(cs.restitution);
        addSettingRow(collisionAdvForm, QStringLiteral("撞后弹力"),
                      QStringLiteral("碰撞反弹的能量保留程度（0~1.00，默认 0.82）。"),
                      m_collisionRestitution);

        m_collisionFriction = new QDoubleSpinBox(collisionAdvHost);
        m_collisionFriction->setObjectName(QStringLiteral("collisionFriction"));
        m_collisionFriction->setRange(0.0, 0.30);
        m_collisionFriction->setDecimals(2);
        m_collisionFriction->setSingleStep(0.01);
        m_collisionFriction->setValue(cs.friction);
        addSettingRow(collisionAdvForm, QStringLiteral("摩擦系数"),
                      QStringLiteral("擦边碰撞时的切向摩擦阻力（0~0.30，默认 0.08）。"),
                      m_collisionFriction);

        m_collisionMassScale = new QDoubleSpinBox(collisionAdvHost);
        m_collisionMassScale->setObjectName(QStringLiteral("collisionMassScale"));
        m_collisionMassScale->setRange(0.5, 2.0);
        m_collisionMassScale->setDecimals(2);
        m_collisionMassScale->setSingleStep(0.1);
        m_collisionMassScale->setValue(cs.massScale);
        addSettingRow(collisionAdvForm, QStringLiteral("体重倍率"),
                      QStringLiteral("桌宠的基础质量加权倍率（0.5~2.0，默认 1.0）。"),
                      m_collisionMassScale);

        m_collisionImpulseCap = new QDoubleSpinBox(collisionAdvHost);
        m_collisionImpulseCap->setObjectName(QStringLiteral("collisionImpulseCap"));
        m_collisionImpulseCap->setRange(1000.0, 12000.0);
        m_collisionImpulseCap->setDecimals(0);
        m_collisionImpulseCap->setSingleStep(500.0);
        m_collisionImpulseCap->setValue(cs.impulseCap);
        addSettingRow(collisionAdvForm, QStringLiteral("最大撞击力度"),
                      QStringLiteral("单次碰撞能施加的最大冲量上限（1000~12000，默认 9000）。"),
                      m_collisionImpulseCap);

        m_collisionSoundVolume = new QDoubleSpinBox(collisionAdvHost);
        m_collisionSoundVolume->setObjectName(QStringLiteral("collisionSoundVolume"));
        m_collisionSoundVolume->setRange(0.0, 1.0);
        m_collisionSoundVolume->setDecimals(2);
        m_collisionSoundVolume->setSingleStep(0.05);
        m_collisionSoundVolume->setValue(cs.soundVolume);
        addSettingRow(collisionAdvForm, QStringLiteral("碰撞音量"),
                      QStringLiteral("调整碰撞音效播放音量。"), m_collisionSoundVolume);

        tabCards[QStringLiteral("pet/display")].append(
            makeCard(QStringLiteral("显示"), displayHost));
        tabCards[QStringLiteral("pet/motion")].append(
            makeCard(QStringLiteral("动画与移动"), animHost));
        tabCards[QStringLiteral("pet/motion")].append(
            makeCard(QStringLiteral("拖拽与弹射"), dragHost));
        tabCards[QStringLiteral("pet/motion")].append(
            makeCard(QStringLiteral("边缘探头"), probeHost));
        tabCards[QStringLiteral("pet/motion")].append(
            makeCard(QStringLiteral("多开碰撞"), collisionHost));
        tabCards[QStringLiteral("pet/motion")].append(
            makeCard(QStringLiteral("碰撞参数（高级）"), collisionAdvHost));
    }

    // ════ 互动：点击与音效 + 自言自语（含配图）+ 全局快捷键 ════
    {
        QWidget *clickHost = formHost(this);
        auto *clickForm = new QFormLayout(clickHost);
        m_clickSoundEnabled = new ToggleSwitch(
            QStringLiteral("点击音效（点击桌宠时播放轻量反馈音效。）"), clickHost);
        m_clickSoundEnabled->setChecked(current.clickSoundEnabled);
        clickForm->addRow(m_clickSoundEnabled);

        // 音效音源（M4-T26，旧版 click_sound_pack）：内置默认/小黄鸭包、自定义单文件/文件夹。
        auto *packRow = new QWidget(clickHost);
        auto *packLayout = new QVBoxLayout(packRow);
        packLayout->setContentsMargins(0, 0, 0, 0);
        packLayout->setSpacing(6);
        m_clickSoundPackMode = new QComboBox(packRow);
        m_clickSoundPackMode->setObjectName(QStringLiteral("clickSoundPackMode"));
        m_clickSoundPackMode->addItem(QStringLiteral("默认包"), QStringLiteral("builtin:default"));
        m_clickSoundPackMode->addItem(QStringLiteral("小黄鸭包"), QStringLiteral("builtin:duck"));
        m_clickSoundPackMode->addItem(QStringLiteral("自定义单文件"), QStringLiteral("file"));
        m_clickSoundPackMode->addItem(QStringLiteral("自定义文件夹（随机）"), QStringLiteral("folder"));
        packLayout->addWidget(m_clickSoundPackMode);

        m_clickSoundPathRow = new QWidget(packRow);
        auto *packPathLayout = new QHBoxLayout(m_clickSoundPathRow);
        packPathLayout->setContentsMargins(0, 0, 0, 0);
        m_clickSoundPackPath = new QLineEdit(m_clickSoundPathRow);
        m_clickSoundPackPath->setObjectName(QStringLiteral("clickSoundPackPath"));
        m_clickSoundPackPath->setPlaceholderText(QStringLiteral("音频文件或文件夹路径"));
        m_clickSoundBrowse = new QPushButton(QStringLiteral("选择文件…"), m_clickSoundPathRow);
        m_clickSoundBrowse->setObjectName(QStringLiteral("clickSoundBrowse"));
        packPathLayout->addWidget(m_clickSoundPackPath, 1);
        packPathLayout->addWidget(m_clickSoundBrowse);
        packLayout->addWidget(m_clickSoundPathRow);
        addSettingRow(clickForm, QStringLiteral("音效音源"),
                      QStringLiteral("选择预设音效包、自定义音频文件或文件夹随机播放。"),
                      packRow, true);

        {
            const clicksound::ClickSoundPack pack = clicksound::cleanPack(current.clickSoundPack);
            int modeIndex = 0;
            if (pack.kind == QStringLiteral("builtin")) {
                modeIndex = pack.id == QStringLiteral("duck") ? 1 : 0;
            } else if (pack.kind == QStringLiteral("file")) {
                modeIndex = 2;
                m_clickSoundPackPath->setText(pack.path);
            } else if (pack.kind == QStringLiteral("folder")) {
                modeIndex = 3;
                m_clickSoundPackPath->setText(pack.path);
            }
            m_clickSoundPackMode->setCurrentIndex(modeIndex);
            m_clickSoundPathRow->setVisible(modeIndex >= 2);
            m_clickSoundBrowse->setText(modeIndex == 3 ? QStringLiteral("选择文件夹…")
                                                       : QStringLiteral("选择文件…"));
        }

        connect(m_clickSoundPackMode, &QComboBox::currentIndexChanged, this, [this](int) {
            const QString mode = m_clickSoundPackMode->currentData().toString();
            const bool custom =
                (mode == QStringLiteral("file") || mode == QStringLiteral("folder"));
            m_clickSoundPathRow->setVisible(custom);
            m_clickSoundBrowse->setText(mode == QStringLiteral("folder")
                                            ? QStringLiteral("选择文件夹…")
                                            : QStringLiteral("选择文件…"));
        });
        connect(m_clickSoundBrowse, &QPushButton::clicked, this, [this]() {
            const bool folder =
                m_clickSoundPackMode->currentData().toString() == QStringLiteral("folder");
            const QString start = m_clickSoundPackPath->text().trimmed();
            if (folder) {
                const QString picked = QFileDialog::getExistingDirectory(
                    this, QStringLiteral("选择音效文件夹"), start);
                if (!picked.isEmpty())
                    m_clickSoundPackPath->setText(QDir::toNativeSeparators(picked));
            } else {
                const QString picked = QFileDialog::getOpenFileName(
                    this, QStringLiteral("选择音效文件"), start,
                    QStringLiteral("音频文件 (*.wav *.mp3 *.ogg *.flac *.m4a);;所有文件 (*)"));
                if (!picked.isEmpty())
                    m_clickSoundPackPath->setText(QDir::toNativeSeparators(picked));
            }
        });

        m_clickSoundVolume = new QSpinBox(clickHost);
        m_clickSoundVolume->setRange(0, 100);
        m_clickSoundVolume->setSingleStep(5);
        m_clickSoundVolume->setSuffix(QStringLiteral(" %"));
        m_clickSoundVolume->setValue(qBound(0, current.clickSoundVolume, 100));
        addSettingRow(clickForm, QStringLiteral("音效音量"),
                      QStringLiteral("调整点击音效播放音量。"), m_clickSoundVolume);
        connect(m_clickSoundEnabled, &QCheckBox::toggled, m_clickSoundVolume,
                &QSpinBox::setEnabled);
        m_clickSoundVolume->setEnabled(current.clickSoundEnabled);

        m_clickSoundPreview = new QPushButton(QStringLiteral("试听"), clickHost);
        m_clickSoundPreview->setObjectName(QStringLiteral("clickSoundPreview"));
        addSettingRow(clickForm, QStringLiteral("试听音效"),
                      QStringLiteral("测试当前选择的点击音效。"), m_clickSoundPreview);
        connect(m_clickSoundPreview, &QPushButton::clicked, this, [this]() {
            clicksound::play(clickSoundPackFromUi(), m_assetsDir, m_userDataDir,
                             m_clickSoundVolume->value());
        });

        m_clickShowSelfTalk = new ToggleSwitch(
            QStringLiteral("点击触发自言自语（点击时随机显示一条自言自语内容；打开后可用下方两项"
                           "把同一句读出来。）"), clickHost);
        m_clickShowSelfTalk->setChecked(current.clickShowSelfTalk);
        clickForm->addRow(m_clickShowSelfTalk);
        m_selfTalkSpeak = new ToggleSwitch(
            QStringLiteral("点击台词朗读（点击触发自言自语时，用语音报时的音色把这句话读出来"
                           "（与报时共用音频通道，不会叠音）。）"), clickHost);
        m_selfTalkSpeak->setChecked(current.selfTalkSpeakEnabled);
        clickForm->addRow(m_selfTalkSpeak);
        m_selfTalkPrecache = new ToggleSwitch(
            QStringLiteral("台词自动预缓存（保存设置后，在后台把点击台词与点击动画绑定台词合成为"
                           "本机语音文件，点击时秒出、断网也能说（用与语音报时相同的语音后端和音色，"
                           "可先在语音报时里点一次试听确认能出声；不想占磁盘就保持关闭，新台词仍走"
                           "在线合成）。）"), clickHost);
        m_selfTalkPrecache->setObjectName(QStringLiteral("selfTalkVoicePrecacheEnabled"));
        m_selfTalkPrecache->setChecked(current.selfTalkVoicePrecacheEnabled);
        clickForm->addRow(m_selfTalkPrecache);
        m_clickTalkProfiles = current.characterProfiles;
        m_clickTalkBindingsBtn =
            new QPushButton(QStringLiteral("编辑…"), clickHost);
        m_clickTalkBindingsBtn->setObjectName(QStringLiteral("clickTalkBindingsButton"));
        connect(m_clickTalkBindingsBtn, &QPushButton::clicked, this, [this]() {
            const QString cid = m_character->currentData().toString();
            ClickTalkBindingsDialog dialog(cid, m_clickTalkProfiles, m_assetsDir, this);
            if (dialog.exec() == QDialog::Accepted)
                m_clickTalkProfiles = dialog.updatedProfiles();
        });
        addSettingRow(clickForm, QStringLiteral("点击动画台词绑定"),
                      QStringLiteral("为每个点击动画设置专属自言自语台词。"),
                      m_clickTalkBindingsBtn);

        QWidget *talkHost = formHost(this);
        auto *talkForm = new QFormLayout(talkHost);
        // 气泡方案（旧版在 互动 · 自言自语）
        m_bubbleStyle->setParent(talkHost);
        addSettingRow(talkForm, QStringLiteral("气泡方案"),
                      QStringLiteral("可选跟随角色主题（dafeiyu 柔蓝 / xiaoke 暖黄）、暖黄或柔蓝；"
                                     "贴近屏幕边缘时自动换位。"),
                      m_bubbleStyle);
        m_bubbleStyle->show();  // 先前在显示页隐藏，移到自言自语行后必须显式恢复显示

        m_selfTalkEnabled = new ToggleSwitch(
            QStringLiteral("气泡自言自语（让桌宠偶尔显示一条随机思考气泡。）"), talkHost);
        m_selfTalkEnabled->setChecked(current.selfTalkEnabled);
        talkForm->addRow(m_selfTalkEnabled);

        m_selfTalkDuration = new QDoubleSpinBox(talkHost);
        m_selfTalkDuration->setRange(1.0, 300.0);
        m_selfTalkDuration->setDecimals(1);
        m_selfTalkDuration->setSingleStep(0.5);
        m_selfTalkDuration->setSuffix(QStringLiteral(" 秒"));
        m_selfTalkDuration->setValue(qBound(1.0, current.selfTalkDurationSeconds, 300.0));
        addSettingRow(talkForm, QStringLiteral("显示时间"),
                      QStringLiteral("每条文字或图片气泡保持显示的时间。"), m_selfTalkDuration);

        m_selfTalkMin = new QDoubleSpinBox(talkHost);
        m_selfTalkMin->setRange(5.0, 3600.0);
        m_selfTalkMin->setDecimals(0);
        m_selfTalkMin->setSingleStep(5.0);
        m_selfTalkMin->setSuffix(QStringLiteral(" 秒"));
        m_selfTalkMin->setValue(qBound(5.0, current.selfTalkMinInterval, 3600.0));
        addSettingRow(talkForm, QStringLiteral("最短间隔"),
                      QStringLiteral("上一条气泡消失后，到下一条出现前的最短空闲时间。"),
                      m_selfTalkMin);

        m_selfTalkMax = new QDoubleSpinBox(talkHost);
        m_selfTalkMax->setRange(5.0, 3600.0);
        m_selfTalkMax->setDecimals(0);
        m_selfTalkMax->setSingleStep(5.0);
        m_selfTalkMax->setSuffix(QStringLiteral(" 秒"));
        m_selfTalkMax->setValue(qBound(5.0, current.selfTalkMaxInterval, 3600.0));
        addSettingRow(talkForm, QStringLiteral("最长间隔"),
                      QStringLiteral("上一条气泡消失后，到下一条出现前的最长空闲时间。"),
                      m_selfTalkMax);

        m_selfTalkTexts = new QPlainTextEdit(talkHost);
        m_selfTalkTexts->setPlaceholderText(
            QStringLiteral("每行一条；留空时恢复内置文本。"));
        m_selfTalkTexts->setPlainText(current.selfTalkTexts.join(QLatin1Char('\n')));
        m_selfTalkTexts->setMinimumHeight(96);
        addSettingRow(talkForm, QStringLiteral("候选内容"),
                      QStringLiteral("每行一条；留空时恢复内置文本。"), m_selfTalkTexts, true);

        // 气泡配图（M4-T11R）：目录选择器（输入框 + 浏览），留空使用内置彩蛋池。
        auto *imageDirRow = new QWidget(talkHost);
        auto *imageDirLayout = new QHBoxLayout(imageDirRow);
        imageDirLayout->setContentsMargins(0, 0, 0, 0);
        imageDirLayout->setSpacing(6);
        m_selfTalkImageDir = new QLineEdit(imageDirRow);
        m_selfTalkImageDir->setPlaceholderText(
            QStringLiteral("默认 assets/General 共用池（按角色自动补专属池："
                           "dafeiyu 系 dafeiyu / xiaoke 系 xiaoke / 未指定 other）"));
        m_selfTalkImageDir->setText(current.selfTalkImageDir);
        auto *imageDirBrowse = new QPushButton(QStringLiteral("浏览…"), imageDirRow);
        connect(imageDirBrowse, &QPushButton::clicked, this, [this]() {
            const QString picked = QFileDialog::getExistingDirectory(
                this, QStringLiteral("选择气泡配图目录"), m_selfTalkImageDir->text().trimmed());
            if (!picked.isEmpty())
                m_selfTalkImageDir->setText(QDir::toNativeSeparators(picked));
        });
        imageDirLayout->addWidget(m_selfTalkImageDir, 1);
        imageDirLayout->addWidget(imageDirBrowse);
        addSettingRow(
            talkForm, QStringLiteral("图片目录"),
            QStringLiteral("从目录中的常见图片格式随机选择；默认 General 共用池（按角色自动补专属池），留空时只显示文本。"),
            imageDirRow, true);

        m_selfTalkImageScale = new QSpinBox(talkHost);
        m_selfTalkImageScale->setRange(50, 300);
        m_selfTalkImageScale->setSingleStep(10);
        m_selfTalkImageScale->setSuffix(QStringLiteral(" %"));
        m_selfTalkImageScale->setValue(qBound(50, current.selfTalkImageScale, 300));
        addSettingRow(talkForm, QStringLiteral("配图大小"),
                      QStringLiteral("气泡里配图的显示尺寸（100% 为默认）。"),
                      m_selfTalkImageScale);

        m_selfTalkImageChance = new QSpinBox(talkHost);
        m_selfTalkImageChance->setRange(0, 100);
        m_selfTalkImageChance->setSingleStep(5);
        m_selfTalkImageChance->setSuffix(QStringLiteral(" %"));
        m_selfTalkImageChance->setValue(qBound(0, current.selfTalkImageChance, 100));
        addSettingRow(talkForm, QStringLiteral("配图概率"),
                      QStringLiteral("点击/定时自言自语时显示配图的概率，其余显示文本；0% 表示只出文本。"
                                     "图片目录里往往有几十张图，这一项决定文本还能不能轮到（默认 30%）。"),
                      m_selfTalkImageChance);

        QWidget *hotkeyHost = formHost(this);
        auto *hotkeyForm = new QFormLayout(hotkeyHost);
        // 测试接缝：在 Windows 测试里模拟非 Windows 平台（与旧版 is_supported 同口径）。
        const bool hotkeySupported =
            hotkey::platformSupported()
            && !qEnvironmentVariableIsSet("PET_CPP_TEST_HOTKEYS_UNSUPPORTED");
        if (!hotkeySupported) {
            hotkeyForm->addRow(makeHint(
                QStringLiteral("留空 = 不绑定；需至少一个修饰键（Ctrl/Alt/Shift/Win），F1–F24 可单键。")));
            hotkeyForm->addRow(makeHint(
                QStringLiteral("（当前系统不支持系统级快捷键：这里可以保存，但不会生效。）")));
        }
        auto addHotkeyRow = [&](const QString &action, const QString &initial) -> QLineEdit * {
            auto *row = new QWidget(hotkeyHost);
            auto *lay = new QHBoxLayout(row);
            lay->setContentsMargins(0, 0, 0, 0);
            auto *edit = new HotkeyEdit(row);
            edit->setObjectName(QStringLiteral("hotkeyEdit_") + action);
            edit->setText(hotkey::normalize(initial));
            auto *record = new QPushButton(QStringLiteral("录制"), row);
            record->setObjectName(QStringLiteral("hotkeyRecord_") + action);
            auto *clear = new QPushButton(QStringLiteral("清除"), row);
            clear->setObjectName(QStringLiteral("hotkeyClear_") + action);
            if (!hotkeySupported) {
                // 非支持平台：保留显示/保存既有值，但禁止录入与清除（旧版 setEnabled(False)）。
                edit->setEnabled(false);
                record->setEnabled(false);
                clear->setEnabled(false);
                edit->setToolTip(QStringLiteral(
                    "当前系统不支持系统级快捷键：这里可以保存，但不会生效。"));
                record->setToolTip(edit->toolTip());
                clear->setToolTip(edit->toolTip());
            }
            lay->addWidget(edit, 1);
            lay->addWidget(record);
            lay->addWidget(clear);
            QObject::connect(record, &QPushButton::clicked, edit, [edit, record]() {
                edit->beginCapture();
                record->setText(QStringLiteral("按下组合键…"));
            });
            QObject::connect(edit, &QLineEdit::textChanged, record, [record, edit](const QString &) {
                if (!edit->isCapturing())
                    record->setText(QStringLiteral("录制"));
            });
            QObject::connect(clear, &QPushButton::clicked, edit, [edit]() {
                edit->setText(QString());
            });
            hotkeyForm->addRow(hotkey::actionLabel(action), row);
            return edit;
        };
        m_hotkeyLookScreen = addHotkeyRow(QStringLiteral("look_screen"), current.hotkeyLookScreen);
        m_hotkeyScreenCapture =
            addHotkeyRow(QStringLiteral("screen_capture"), current.hotkeyScreenCapture);
        m_hotkeyVoiceRecord = addHotkeyRow(QStringLiteral("voice_record"), current.hotkeyVoiceRecord);
        m_hotkeyVoiceSend = addHotkeyRow(QStringLiteral("voice_send"), current.hotkeyVoiceSend);
        m_hotkeyVoiceCapture =
            addHotkeyRow(QStringLiteral("voice_capture_send"), current.hotkeyVoiceCapture);
        m_voiceMaxSeconds = new QSpinBox(hotkeyHost);
        m_voiceMaxSeconds->setObjectName(QStringLiteral("voiceMaxSecondsSpin"));
        m_voiceMaxSeconds->setRange(10, 240);
        m_voiceMaxSeconds->setSingleStep(10);
        m_voiceMaxSeconds->setSuffix(QStringLiteral(" 秒"));
        m_voiceMaxSeconds->setToolTip(QStringLiteral("录音到上限会自动取消并丢弃本次录音（10–240 秒）"));
        m_voiceMaxSeconds->setValue(qBound(10, current.voiceInputMaxSeconds, 240));
        hotkeyForm->addRow(QStringLiteral("录音上限"), m_voiceMaxSeconds);

        tabCards[QStringLiteral("interaction/click")].append(
            makeCard(QStringLiteral("点击反馈"), clickHost));
        tabCards[QStringLiteral("interaction/self_talk")].append(
            makeCard(QStringLiteral("自言自语"), talkHost));
        tabCards[QStringLiteral("interaction/hotkeys")].append(
            makeCard(QStringLiteral("快捷键"), hotkeyHost));
    }

    // ════ 菜单：菜单外观 + 菜单编排（M4-T21，旧版「菜单」页外观/内容与布局口径）════
    {
        const MenuAppearance appearance = current.menuAppearance;

        QWidget *appearanceHost = formHost(this);
        auto *appearanceForm = new QFormLayout(appearanceHost);
        m_menuTheme = new QComboBox(appearanceHost);
        m_menuTheme->setObjectName(QStringLiteral("menuThemeSelect"));
        m_menuTheme->addItem(QStringLiteral("跟随角色主题（蓝白 / 橙白）"),
                             QStringLiteral("theme"));
        m_menuTheme->addItem(QStringLiteral("跟随系统"), QStringLiteral("system"));
        m_menuTheme->addItem(QStringLiteral("浅色"), QStringLiteral("light"));
        m_menuTheme->addItem(QStringLiteral("深色"), QStringLiteral("dark"));
        if (m_menuTheme->findData(appearance.theme) < 0)
            m_menuTheme->addItem(QStringLiteral("跟随角色主题"), QStringLiteral("theme"));
        m_menuTheme->setCurrentIndex(qMax(0, m_menuTheme->findData(appearance.theme)));
        addSettingRow(appearanceForm, QStringLiteral("颜色主题"),
                      QStringLiteral("默认跟随角色主题（大肥鱼蓝白 / 小克橙白）；也可改为跟随系统，"
                                     "或固定使用浅色/深色菜单。"),
                      m_menuTheme);

        m_menuDensity = new QComboBox(appearanceHost);
        m_menuDensity->setObjectName(QStringLiteral("menuDensitySelect"));
        m_menuDensity->addItem(QStringLiteral("紧凑"), QStringLiteral("compact"));
        m_menuDensity->addItem(QStringLiteral("标准"), QStringLiteral("standard"));
        m_menuDensity->addItem(QStringLiteral("宽松"), QStringLiteral("spacious"));
        m_menuDensity->setCurrentIndex(qMax(0, m_menuDensity->findData(appearance.density)));
        addSettingRow(appearanceForm, QStringLiteral("菜单密度"),
                      QStringLiteral("调整新版右键菜单的菜单项高度和分组留白。"), m_menuDensity);

        m_menuRadius = new QComboBox(appearanceHost);
        m_menuRadius->setObjectName(QStringLiteral("menuRadiusSelect"));
        for (int radius : {8, 12, 16, 18})
            m_menuRadius->addItem(QStringLiteral("%1 px").arg(radius), radius);
        if (m_menuRadius->findData(appearance.cornerRadius) < 0)
            m_menuRadius->addItem(QStringLiteral("%1 px").arg(appearance.cornerRadius),
                                  appearance.cornerRadius);
        m_menuRadius->setCurrentIndex(qMax(0, m_menuRadius->findData(appearance.cornerRadius)));
        addSettingRow(appearanceForm, QStringLiteral("圆角大小"),
                      QStringLiteral("调整新版右键菜单和子菜单的外轮廓圆角。"), m_menuRadius);

        auto *fontCombo = new LazyFontCombo(appearanceHost);
        fontCombo->setObjectName(QStringLiteral("menuFontSelect"));
        fontCombo->preselect(appearance.uiFont);
        m_menuFont = fontCombo;
        addSettingRow(appearanceForm, QStringLiteral("UI 字体"),
                      QStringLiteral("设置新版菜单使用的界面字体。"), m_menuFont);

        m_menuFontSize = new QComboBox(appearanceHost);
        m_menuFontSize->setObjectName(QStringLiteral("menuFontSizeSelect"));
        for (int size = 10; size <= 18; ++size)
            m_menuFontSize->addItem(QStringLiteral("%1 px").arg(size), size);
        m_menuFontSize->setCurrentIndex(qMax(0, m_menuFontSize->findData(appearance.uiFontSize)));
        addSettingRow(appearanceForm, QStringLiteral("UI 字号"),
                      QStringLiteral("同步调整主菜单与多级菜单的字号。"), m_menuFontSize);

        m_menuTranslucent = new ToggleSwitch(
            QStringLiteral("半透明菜单（使用接近 Modern 的半透明浮层表面。）"), appearanceHost);
        m_menuTranslucent->setChecked(appearance.translucent);
        appearanceForm->addRow(m_menuTranslucent);
        m_menuOpacity = new QDoubleSpinBox(appearanceHost);
        m_menuOpacity->setRange(0.72, 1.0);
        m_menuOpacity->setSingleStep(0.02);
        m_menuOpacity->setDecimals(2);
        m_menuOpacity->setValue(appearance.opacity);
        m_menuOpacity->setEnabled(appearance.translucent);
        addSettingRow(appearanceForm, QStringLiteral("表面不透明度"),
                      QStringLiteral("调整菜单背景透出桌面内容的程度。"), m_menuOpacity);
        connect(m_menuTranslucent, &QCheckBox::toggled, m_menuOpacity, &QWidget::setEnabled);

        // 高级配色（旧版单卡 6 行：浅色三色在前、深色三色在后）
        QWidget *colorHost = formHost(this);
        auto *colorForm = new QFormLayout(colorHost);
        const struct {
            QString title;
            QString hint;
            QString key;
            QString value;
        } colorRows[] = {
            {QStringLiteral("背景色"), QStringLiteral("浅色菜单的浮层背景。"),
             QStringLiteral("light_background"), appearance.lightBackground},
            {QStringLiteral("文字色"), QStringLiteral("浅色菜单的主要文字与图标颜色。"),
             QStringLiteral("light_foreground"), appearance.lightForeground},
            {QStringLiteral("悬停色"), QStringLiteral("鼠标悬停菜单项时的背景。"),
             QStringLiteral("light_hover"), appearance.lightHover},
            {QStringLiteral("背景色"), QStringLiteral("深色菜单的浮层背景。"),
             QStringLiteral("dark_background"), appearance.darkBackground},
            {QStringLiteral("文字色"), QStringLiteral("深色菜单的主要文字与图标颜色。"),
             QStringLiteral("dark_foreground"), appearance.darkForeground},
            {QStringLiteral("悬停色"), QStringLiteral("鼠标悬停菜单项时的背景。"),
             QStringLiteral("dark_hover"), appearance.darkHover},
        };
        for (const auto &row : colorRows) {
            auto *line = new QWidget(colorHost);
            auto *lineLayout = new QHBoxLayout(line);
            lineLayout->setContentsMargins(0, 0, 0, 0);
            lineLayout->setSpacing(6);
            auto *edit = new QLineEdit(row.value, line);
            edit->setObjectName(QStringLiteral("menuColor_") + row.key);
            edit->setMaximumWidth(110);
            edit->setPlaceholderText(QStringLiteral("#rrggbb"));
            auto *pick = new QPushButton(QStringLiteral("选色…"), line);
            pick->setAutoDefault(false);
            pick->setDefault(false);
            lineLayout->addWidget(edit);
            lineLayout->addWidget(pick);
            connect(pick, &QPushButton::clicked, this, [this, edit]() {
                const QColor initial(edit->text().trimmed());
                const QColor picked = QColorDialog::getColor(
                    initial.isValid() ? initial : QColor(Qt::white), this,
                    QStringLiteral("选择菜单颜色"));
                if (picked.isValid())
                    edit->setText(picked.name());
            });
            m_menuColorEdits.insert(row.key, edit);
            addSettingRow(colorForm, row.title, row.hint, line);
        }

        // 彩蛋入口（M4-T29，旧版「菜单 · 外观 · 彩蛋入口」五行：开关/标题/提示/头像/目录）
        QWidget *eggHost = formHost(this);
        auto *eggForm = new QFormLayout(eggHost);
        m_eggEnabled = new ToggleSwitch(
            QStringLiteral("显示彩蛋（控制新版菜单首行彩蛋入口是否显示。）"), eggHost);
        m_eggEnabled->setObjectName(QStringLiteral("eggEnabled"));
        m_eggEnabled->setChecked(current.menuEasterEggEnabled);
        eggForm->addRow(m_eggEnabled);

        m_eggTitle = new QLineEdit(eggHost);
        m_eggTitle->setObjectName(QStringLiteral("eggTitleEdit"));
        m_eggTitle->setMaxLength(40);
        m_eggTitle->setText(current.menuEasterEggTitle);
        addSettingRow(eggForm, QStringLiteral("入口标题"),
                      QStringLiteral("显示在圆形头像右侧的文字。"), m_eggTitle);

        m_eggHint = new QLineEdit(eggHost);
        m_eggHint->setObjectName(QStringLiteral("eggHintEdit"));
        m_eggHint->setMaxLength(20);
        m_eggHint->setText(current.menuEasterEggHint);
        addSettingRow(eggForm, QStringLiteral("右侧提示"),
                      QStringLiteral("显示在鼠标指针图标后的短提示。"), m_eggHint);

        auto *eggAvatarRow = new QWidget(eggHost);
        auto *eggAvatarLayout = new QHBoxLayout(eggAvatarRow);
        eggAvatarLayout->setContentsMargins(0, 0, 0, 0);
        eggAvatarLayout->setSpacing(6);
        m_eggAvatar = new QLineEdit(eggAvatarRow);
        m_eggAvatar->setObjectName(QStringLiteral("eggAvatarEdit"));
        m_eggAvatar->setPlaceholderText(
            QStringLiteral("圆形头像图片（留空 = 内置 ojingjing.jpg）"));
        m_eggAvatar->setText(current.menuEasterEggAvatar);
        auto *eggAvatarBrowse = new QPushButton(QStringLiteral("选择图片…"), eggAvatarRow);
        eggAvatarBrowse->setAutoDefault(false);
        connect(eggAvatarBrowse, &QPushButton::clicked, this, [this]() {
            const QString picked = QFileDialog::getOpenFileName(
                this, QStringLiteral("选择彩蛋头像"), m_eggAvatar->text().trimmed(),
                QStringLiteral("图片 (*.jpg *.jpeg *.png *.webp *.bmp *.gif)"));
            if (!picked.isEmpty())
                m_eggAvatar->setText(picked);
        });
        eggAvatarLayout->addWidget(m_eggAvatar, 1);
        eggAvatarLayout->addWidget(eggAvatarBrowse);
        addSettingRow(eggForm, QStringLiteral("头像图片"),
                      QStringLiteral("使用绝对路径；支持常见图片格式。"), eggAvatarRow);

        auto *eggDirRow = new QWidget(eggHost);
        auto *eggDirLayout = new QHBoxLayout(eggDirRow);
        eggDirLayout->setContentsMargins(0, 0, 0, 0);
        eggDirLayout->setSpacing(6);
        m_funImageDir = new QLineEdit(eggDirRow);
        m_funImageDir->setObjectName(QStringLiteral("eggImageDirEdit"));
        m_funImageDir->setPlaceholderText(
            QStringLiteral("默认 assets/General 共用池（按角色自动补专属池）"));
        m_funImageDir->setText(current.menuEasterEggImageDir);
        auto *eggDirBrowse = new QPushButton(QStringLiteral("选择文件夹…"), eggDirRow);
        eggDirBrowse->setAutoDefault(false);
        connect(eggDirBrowse, &QPushButton::clicked, this, [this]() {
            const QString picked = QFileDialog::getExistingDirectory(
                this, QStringLiteral("选择趣图弹窗目录"), m_funImageDir->text().trimmed());
            if (!picked.isEmpty())
                m_funImageDir->setText(picked);
        });
        eggDirLayout->addWidget(m_funImageDir, 1);
        eggDirLayout->addWidget(eggDirBrowse);
        addSettingRow(eggForm, QStringLiteral("弹窗图片目录"),
                      QStringLiteral("默认 General 共用池（按角色自动补专属池）；也可填绝对路径，每次点击随机选一张。"), eggDirRow);

        auto syncEggEnabled = [this, eggAvatarBrowse, eggDirBrowse](bool on) {
            m_eggTitle->setEnabled(on);
            m_eggHint->setEnabled(on);
            m_eggAvatar->setEnabled(on);
            m_funImageDir->setEnabled(on);
            eggAvatarBrowse->setEnabled(on);
            eggDirBrowse->setEnabled(on);
        };
        connect(m_eggEnabled, &QCheckBox::toggled, this, syncEggEnabled);
        syncEggEnabled(current.menuEasterEggEnabled);

        // 菜单编排：可视化树编辑 + 右侧实时预览
        auto *editorHost = formHost(this);
        auto *editorLayout = new QVBoxLayout(editorHost);
        editorLayout->setContentsMargins(0, 0, 0, 0);
        editorLayout->setSpacing(8);
        m_menuEditor = new MenuLayoutEditor(editorHost);
        m_menuEditor->setObjectName(QStringLiteral("menuLayoutEditor"));
        m_menuEditor->setLayoutOverride(current.menuLayout);
        // C15：状态列区分「此平台不可用 / 已停用 / 已隐藏 / 已启用 / 布局」（旧版 _on_changed）。
        m_menuEditor->setStatusProvider([](const QString &id) -> QString {
#ifndef Q_OS_WIN
            if (id == QLatin1String("memory_trim")
                || id == QLatin1String("proactive_screen"))
                return QStringLiteral("此平台不可用");
#endif
            if (id == QLatin1String("look_screen") || id == QLatin1String("screen_capture"))
                return featureactivation::isActive(QStringLiteral("vision"))
                           ? QString() : QStringLiteral("已停用");
            if (id == QLatin1String("proactive_screen"))
                return featureactivation::isActive(QStringLiteral("proactive"))
                           ? QString() : QStringLiteral("已停用");
            if (id == QLatin1String("agent_link"))
                return featureactivation::isActive(QStringLiteral("agent_link"))
                           ? QString() : QStringLiteral("已停用");
            return QString();
        });
        editorLayout->addWidget(m_menuEditor);
        m_networkInfoMenu->setParent(editorHost);
        editorLayout->addWidget(settingRowWidget(
            QStringLiteral("「网络信息」菜单入口"),
            QStringLiteral("右键菜单里显示「网络信息」：公网 IP、IP 属地（及是否在中国大陆）、"
                           "Google / GitHub 可达性。只在打开弹窗时取一次（约 1 KB），不轮询；"
                           "关掉后菜单里保留该入口并置灰，悬停能看到关闭原因。"),
            m_networkInfoMenu, editorHost));
        m_networkInfoMenu->show();  // 先前在窗口与系统页隐藏，移到菜单编排后恢复显示

        tabCards[QStringLiteral("menu/layout")].append(
            makeCard(QStringLiteral("内容与布局"), editorHost));
        tabCards[QStringLiteral("menu/appearance")].append(
            makeCard(QStringLiteral("菜单外观"), appearanceHost));
        tabCards[QStringLiteral("menu/appearance")].append(
            makeCard(QStringLiteral("高级配色"), colorHost));
        tabCards[QStringLiteral("menu/appearance")].append(
            makeCard(QStringLiteral("彩蛋入口"), eggHost));
    }

    // ════ DSH 连接：AI 对话 + 回复朗读（旧版朗读行在 DSH 域）════
    {
        QWidget *dshHost = formHost(this);
        auto *dshForm = new QFormLayout(dshHost);
        m_dshEnabled = new ToggleSwitch(
            QStringLiteral("启用 DSH 原生后端（对话交给 DSH 插件（/pet/v1）：会话、人格、记忆、模型"
                           "都在那边，桌宠只是壳。未连接会显式报错；视觉模型也在插件设置里配。）"),
            dshHost);
        m_dshEnabled->setChecked(current.dshEnabled);
        dshForm->addRow(m_dshEnabled);

        m_dshBaseUrl = new QLineEdit(dshHost);
        m_dshBaseUrl->setPlaceholderText(QStringLiteral("留空用同机默认（本机部署不用改）"));
        m_dshBaseUrl->setText(current.dshBaseUrl);
        addSettingRow(dshForm, QStringLiteral("DSH 地址"),
                      QStringLiteral("留空用同机默认（本机部署不用改）。"), m_dshBaseUrl, true);

        auto *tokenRow = new QWidget(dshHost);
        auto *tokenLayout = new QHBoxLayout(tokenRow);
        tokenLayout->setContentsMargins(0, 0, 0, 0);
        tokenLayout->setSpacing(8);
        m_dshToken = new QLineEdit(tokenRow);
        m_dshToken->setEchoMode(QLineEdit::Password);
        m_dshToken->setPlaceholderText(QStringLiteral("连接口令（可留空，存系统钥匙串）"));
        m_dshToken->setText(current.dshToken);
        auto *tokenReveal = new QPushButton(QStringLiteral("显示"), tokenRow);
        tokenReveal->setAutoDefault(false);
        tokenReveal->setDefault(false);
        tokenReveal->setCheckable(true);
        connect(tokenReveal, &QPushButton::toggled, this,
                [this, tokenReveal](bool shown) {
                    m_dshToken->setEchoMode(shown ? QLineEdit::Normal
                                                  : QLineEdit::Password);
                    tokenReveal->setText(shown ? QStringLiteral("隐藏")
                                               : QStringLiteral("显示"));
                });
        tokenLayout->addWidget(m_dshToken, 1);
        tokenLayout->addWidget(tokenReveal);
        addSettingRow(dshForm, QStringLiteral("连接口令"),
                      QStringLiteral("与 DSH 插件设置里的连接口令一致；同机开放模式留空。"),
                      tokenRow, true);

        // 旧版设置页没有「对话入口」这一行（入口固定 pet-ai）；控件保留供保存。
        m_dshEntry = new QLineEdit(dshHost);
        m_dshEntry->setPlaceholderText(QStringLiteral("pet-ai"));
        m_dshEntry->setText(current.dshEntry);
        m_dshEntry->hide();

        connect(m_dshEnabled, &QCheckBox::toggled, m_dshBaseUrl, &QWidget::setEnabled);
        connect(m_dshEnabled, &QCheckBox::toggled, m_dshToken, &QWidget::setEnabled);
        connect(m_dshEnabled, &QCheckBox::toggled, m_dshEntry, &QWidget::setEnabled);
        m_dshBaseUrl->setEnabled(current.dshEnabled);
        m_dshToken->setEnabled(current.dshEnabled);
        m_dshEntry->setEnabled(current.dshEnabled);

        QWidget *notifyHost = formHost(this);
        auto *notifyForm = new QFormLayout(notifyHost);
        m_systemNotifications->setParent(notifyHost);
        m_systemNotifications->setText(
            QStringLiteral("系统通知（对话完成 / 生成失败 / 需要授权时，即使切走窗口也会在桌面"
                           "右下角提醒。）"));
        notifyForm->addRow(m_systemNotifications);

        QWidget *readHost = formHost(this);
        auto *readForm = new QFormLayout(readHost);
        m_replyRead = new ToggleSwitch(
            QStringLiteral("念出回复（所有 AI 回复都按句念出来：AI 对话、文件解读、截图提问、"
                           "看看屏幕。关闭后不朗读，也不会发起语音合成请求。与语音报时共用同一条"
                           "音频通道，因此不会叠音；只念对话内容，不念歌词与代码。默认关闭。）"),
            readHost);
        m_replyRead->setChecked(current.chatReplyVoiceEnabled);
        readForm->addRow(m_replyRead);
        m_voiceVolume = new QSpinBox(readHost);
        m_voiceVolume->setRange(0, 100);
        m_voiceVolume->setSingleStep(5);
        m_voiceVolume->setSuffix(QStringLiteral(" %"));
        m_voiceVolume->setValue(qBound(0, current.chatReplyVoiceVolume, 100));
        m_voiceVolume->hide();

        // 本地语音引擎（旧版独立「TTS」域）：引擎 / 音色 / 语速 / 音调。
        QWidget *ttsHost = formHost(this);
        auto *ttsForm = new QFormLayout(ttsHost);
        auto *engineCombo = new QComboBox(ttsHost);
        engineCombo->addItem(QStringLiteral("edge-tts（微软 · 免 Key）"), QStringLiteral("edge"));
        addSettingRow(ttsForm, QStringLiteral("语音引擎"),
                      QStringLiteral("插件合成不可用时的本地兜底；只剩 edge（微软在线，免凭据）。"),
                      engineCombo);
        auto *edgeToggle = new QPushButton(QStringLiteral("收起"), ttsHost);
        edgeToggle->setCheckable(true);
        edgeToggle->setChecked(true);
        addSettingRow(ttsForm, QStringLiteral("edge-tts（未启用）"),
                      QStringLiteral("微软 · 免 Key"), edgeToggle);

        m_edgeVoice = new QComboBox(ttsHost);
        for (const auto &option : EdgeTts::voiceOptions())
            m_edgeVoice->addItem(option.second, option.first);
        const QString edgeVoice = EdgeTts::normalizeVoice(current.edgeTtsVoice);
        int edgeVoiceIndex = m_edgeVoice->findData(edgeVoice);
        if (edgeVoiceIndex < 0) {
            m_edgeVoice->addItem(edgeVoice, edgeVoice);
            edgeVoiceIndex = m_edgeVoice->count() - 1;
        }
        m_edgeVoice->setCurrentIndex(edgeVoiceIndex);
        addSettingRow(ttsForm, QStringLiteral("音色"),
                      QStringLiteral("微软在线音色，不用配 Key。"), m_edgeVoice);

        m_edgeRate = new QSpinBox(ttsHost);
        m_edgeRate->setRange(-100, 100);
        m_edgeRate->setSingleStep(5);
        m_edgeRate->setSuffix(QStringLiteral(" %"));
        m_edgeRate->setValue(qBound(-100, current.edgeTtsRate, 100));
        addSettingRow(ttsForm, QStringLiteral("语速"),
                      QStringLiteral("0 正常，正数更快，负数更慢。"), m_edgeRate);

        m_edgePitch = new QSpinBox(ttsHost);
        m_edgePitch->setRange(-50, 50);
        m_edgePitch->setSingleStep(5);
        m_edgePitch->setSuffix(QStringLiteral(" Hz"));
        m_edgePitch->setValue(qBound(-50, current.edgeTtsPitch, 50));
        addSettingRow(ttsForm, QStringLiteral("音调"),
                      QStringLiteral("0 正常，正数更尖，负数更低。"), m_edgePitch);
        tabCards[QStringLiteral("tts/main")].append(
            makeCard(QStringLiteral("本地语音引擎"), ttsHost));

        // ---- 对话窗外观（M4-T32）：背景（纯色/内置主题/自定义图片）+ 不透明度 +
        // 填充方式 + 裁切取景 + 消息卡片不透明度（旧版 AI 设置「外观」行）。----
        // M4-T88：两种窗口风格各存一套背景（旧版 chat_background* / modern_chat_background*），
        // 下面的背景控件跟随「对话窗口」所选风格显示与编辑；两套从配置各读各的。
        m_chatBgByStyle.insert(
            QStringLiteral("modern"),
            {current.chatBackground.trimmed(), chatbg::clampOpacity(current.chatBackgroundOpacity),
             chatbg::normalizeFill(current.chatBackgroundFill)});
        m_chatBgByStyle.insert(
            QStringLiteral("classic"),
            {current.classicChatBackground.trimmed(),
             chatbg::clampOpacity(current.classicChatBackgroundOpacity),
             chatbg::normalizeFill(current.classicChatBackgroundFill)});
        m_chatBgStyle =
            current.chatUiStyle == QLatin1String("classic") ? QStringLiteral("classic")
                                                             : QStringLiteral("modern");
        QWidget *chatBgHost = formHost(this);
        auto *chatBgForm = new QFormLayout(chatBgHost);
        // M4-T44：对话窗口双样式（旧版 CHAT_UI_STYLE_LABELS）。
        m_chatUiStyle = new QComboBox(chatBgHost);
        m_chatUiStyle->setObjectName(QStringLiteral("chatUiStyle"));
        m_chatUiStyle->addItem(QStringLiteral("肥鱼版 DeepSeek"), QStringLiteral("modern"));
        m_chatUiStyle->addItem(QStringLiteral("肥鱼牌小手机"), QStringLiteral("classic"));
        const int uiStyleIndex = m_chatUiStyle->findData(m_chatBgStyle);
        m_chatUiStyle->setCurrentIndex(uiStyleIndex >= 0 ? uiStyleIndex : 0);
        addSettingRow(chatBgForm, QStringLiteral("对话窗口"),
                      QStringLiteral("肥鱼版 DeepSeek 提供宽屏现代体验；肥鱼牌小手机保留紧凑经典体验。"),
                      m_chatUiStyle);

        m_chatBgSelect = new QComboBox(chatBgHost);
        m_chatBgSelect->setObjectName(QStringLiteral("chatBgSelect"));
        m_chatBgSelect->addItem(QStringLiteral("纯色背景"), QString());
        for (const chatbg::Theme &bgTheme : chatbg::themes())
            m_chatBgSelect->addItem(bgTheme.name, QStringLiteral("builtin:") + bgTheme.key);
        m_chatBgSelect->addItem(QStringLiteral("自定义图片"), QStringLiteral("custom"));
        m_chatBgCrops = chatbg::cleanCrops(chatbg::cropsToJson(current.chatBgCrops));
        addSettingRow(chatBgForm, QStringLiteral("对话背景"),
                      QStringLiteral("肥鱼版 DeepSeek 与肥鱼牌小手机均支持纯色、内置主题或自定义图片。"),
                      m_chatBgSelect);

        auto *chatBgCustomHost = new QWidget(chatBgHost);
        auto *chatBgCustomLayout = new QHBoxLayout(chatBgCustomHost);
        chatBgCustomLayout->setContentsMargins(0, 0, 0, 0);
        m_chatBgPath = new QLineEdit(chatBgCustomHost);
        m_chatBgPath->setObjectName(QStringLiteral("chatBgPath"));
        m_chatBgPath->setPlaceholderText(QStringLiteral("背景图片路径（绝对路径，支持常见图片格式）"));
        auto *chatBgBrowse = new QPushButton(QStringLiteral("浏览…"), chatBgCustomHost);
        connect(chatBgBrowse, &QPushButton::clicked, this, &SettingsDialog::browseChatBg);
        chatBgCustomLayout->addWidget(m_chatBgPath, 1);
        chatBgCustomLayout->addWidget(chatBgBrowse);
        m_chatBgCustomRow = addSettingRow(
            chatBgForm, QStringLiteral("自定义背景图片"),
            QStringLiteral("支持常见图片格式，使用绝对路径。"), chatBgCustomHost);

        m_chatBgOpacity = new QSpinBox(chatBgHost);
        m_chatBgOpacity->setObjectName(QStringLiteral("chatBgOpacity"));
        m_chatBgOpacity->setRange(10, 100);
        m_chatBgOpacity->setSingleStep(5);
        m_chatBgOpacity->setSuffix(QStringLiteral(" %"));
        addSettingRow(chatBgForm, QStringLiteral("图片不透明度"),
                      QStringLiteral("调节背景图可见强度；消息卡片会独立保证正文可读。"),
                      m_chatBgOpacity);

        m_chatBgFill = new QComboBox(chatBgHost);
        m_chatBgFill->setObjectName(QStringLiteral("chatBgFill"));
        m_chatBgFill->addItem(QStringLiteral("填充裁剪"), QStringLiteral("cover"));
        m_chatBgFill->addItem(QStringLiteral("完整适应"), QStringLiteral("contain"));
        m_chatBgFill->addItem(QStringLiteral("拉伸铺满"), QStringLiteral("stretch"));
        addSettingRow(chatBgForm, QStringLiteral("填充方式"),
                      QStringLiteral("选择裁剪铺满、完整显示或拉伸铺满窗口；仅「填充裁剪」支持自定义取景。"),
                      m_chatBgFill);

        m_chatBgCropBtn = new QPushButton(QStringLiteral("裁切取景…"), chatBgHost);
        m_chatBgCropBtn->setObjectName(QStringLiteral("chatBgCropBtn"));
        connect(m_chatBgCropBtn, &QPushButton::clicked, this, &SettingsDialog::cropChatBg);
        QWidget *cropRow = addSettingRow(
            chatBgForm, QStringLiteral("裁切取景"),
            QStringLiteral("拖拽移动 + 滚轮缩放选区，决定背景取哪一块；不裁则按主题默认主体取景。"),
            m_chatBgCropBtn);
        // 行标题点明当前调的是哪种窗口的取景（旧版「裁切取景（风格名）」）。
        m_chatBgCropLabel = cropRow != nullptr
                                ? cropRow->findChild<QLabel *>(QStringLiteral("settingLabel"))
                                : nullptr;

        m_chatCardOpacity = new QSpinBox(chatBgHost);
        m_chatCardOpacity->setRange(10, 100);
        m_chatCardOpacity->setSingleStep(5);
        m_chatCardOpacity->setSuffix(QStringLiteral(" %"));
        m_chatCardOpacity->setValue(chatbg::clampCardOpacity(current.chatCardOpacity));
        addSettingRow(chatBgForm, QStringLiteral("消息卡片不透明度"),
                      QStringLiteral("调节肥鱼版 DeepSeek 消息卡片透出背景的程度。"),
                      m_chatCardOpacity);

        connect(m_chatUiStyle, &QComboBox::currentIndexChanged, this,
                &SettingsDialog::onChatUiStyleChanged);
        connect(m_chatBgSelect, &QComboBox::currentIndexChanged, this,
                [this](int) { updateChatBgRows(); });
        connect(m_chatBgPath, &QLineEdit::textChanged, this,
                [this](const QString &) { updateChatBgRows(); });
        connect(m_chatBgFill, &QComboBox::currentIndexChanged, this,
                [this](int) { updateChatBgRows(); });
        loadChatBg();  // 控件显示所选风格那套
        updateChatBgRows();

        tabCards[QStringLiteral("dsh/connection")].append(
            makeCard(QStringLiteral("DSH 连接"), dshHost));
        tabCards[QStringLiteral("dsh/notify")].append(
            makeCard(QStringLiteral("系统通知"), notifyHost));
        tabCards[QStringLiteral("dsh/notify")].append(
            makeCard(QStringLiteral("助手回复朗读"), readHost));
        tabCards[QStringLiteral("dsh/window")].append(
            makeCard(QStringLiteral("对话窗口"), chatBgHost));
        // 直播弹幕激活卡在功能模块卡构造完成后挂入（见 features 块末尾）。
    }

    // ════ 功能：截图翻译 + 文件识别 + 语音报时 + 节日提醒 + 每日一签（旧版 features 域口径）════
    {
        // 截图翻译（M4-T20）：供应商可重复添加（旧版 D93 口径），顺序即优先级；
        // 只存编号进 Config，密钥按条目 id 进系统钥匙串（平台 SecretStore）。
        QWidget *transHost = formHost(this);
        auto *transLayout = new QVBoxLayout(transHost);
        transLayout->setContentsMargins(0, 0, 0, 0);
        transLayout->setSpacing(10);
        auto *transAddRow = new QWidget(transHost);
        auto *transAddLayout = new QHBoxLayout(transAddRow);
        transAddLayout->setContentsMargins(0, 0, 0, 0);
        transAddLayout->setSpacing(8);
        m_translationAdd = new QComboBox(transAddRow);
        m_translationAdd->setObjectName(QStringLiteral("translationProviderType"));
        m_translationAdd->addItem(QStringLiteral("百度通用文本翻译"), QStringLiteral("baidu"));
        m_translationAdd->addItem(QStringLiteral("百度大模型文本翻译"), QStringLiteral("baidu_llm"));
        m_translationAdd->addItem(QStringLiteral("阿里云机器翻译通用版"), QStringLiteral("aliyun"));
        transAddLayout->addWidget(m_translationAdd);
        auto *transAddBtn = new QPushButton(QStringLiteral("添加"), transAddRow);
        transAddBtn->setObjectName(QStringLiteral("translationProviderAdd"));
        connect(transAddBtn, &QPushButton::clicked, this, [this]() {
            addTranslationProvider(m_translationAdd->currentData().toString());
        });
        transAddLayout->addWidget(transAddBtn);
        transAddLayout->addStretch(1);
        transLayout->addWidget(settingRowWidget(
            QStringLiteral("添加供应商"),
            QStringLiteral("截图动作条上那个「翻译」按钮按下面的顺序依次尝试；这些服务都只把截图里"
                           "认出来的文字发出去，截图原图始终留在本机。"),
            transAddRow, transHost));
        m_translationEmptyHint =
            new QLabel(QStringLiteral("还没有添加翻译服务：此时截图翻译会提示先添加服务。"
                                      "用上面的「添加」把服务加进来。"),
                       transHost);
        m_translationEmptyHint->setObjectName(QStringLiteral("settingHint"));
        m_translationEmptyHint->setWordWrap(true);
        transLayout->addWidget(m_translationEmptyHint);
        m_translationListHost = new QWidget(transHost);
        m_translationListLayout = new QVBoxLayout(m_translationListHost);
        m_translationListLayout->setContentsMargins(0, 0, 0, 0);
        m_translationListLayout->setSpacing(10);
        transLayout->addWidget(m_translationListHost);
        // 初始加载：旧 config.json 导入的供应商（含旧形状迁移后的条目）
        for (const TranslationProvider &provider : current.translationProviders) {
            TranslationCard card;
            card.id = provider.id;
            card.type = provider.type;
            card.cred = provider.cred;
            card.secret = secret::readSecret(secret::secretRefFor(provider.id));
            card.initialSecret = card.secret;
            m_translationCards.append(card);
        }
        rebuildTranslationCards();

        // 文件解读（旧版页恒挂载控件；设置行是否呈现由「文件解读」功能卡决定，
        // 拨动卡片即时显隐，不必重启设置进程）。
        QWidget *fileHost = formHost(this);
        fileHost->setObjectName(QStringLiteral("featureSettings_file_interpret"));
        auto *fileForm = new QFormLayout(fileHost);
        m_fileInterpret = new ToggleSwitch(
            QStringLiteral("拖文件后询问解读（桌宠吃掉文件后弹气泡询问是否交给 AI 解读；"
                           "关闭则只播吃动画，不询问。）"), fileHost);
        m_fileInterpret->setChecked(current.fileInterpretEnabled);
        fileForm->addRow(m_fileInterpret);
        m_fileInterpretInterval = new QSpinBox(fileHost);
        m_fileInterpretInterval->setObjectName(QStringLiteral("fileInterpretProgressInterval"));
        m_fileInterpretInterval->setRange(5, 120);
        m_fileInterpretInterval->setSuffix(QStringLiteral(" 秒"));
        m_fileInterpretInterval->setValue(
            int(qBound(5.0, current.fileInterpretProgressInterval, 120.0)));
        addSettingRow(fileForm, QStringLiteral("进度汇报间隔"),
                      QStringLiteral("解读进行中每隔多少秒冒泡汇报一次进度（5–120 秒）。"),
                      m_fileInterpretInterval);
        connect(m_dshEnabled, &QCheckBox::toggled, m_fileInterpret, &QWidget::setEnabled);
        connect(m_dshEnabled, &QCheckBox::toggled, m_fileInterpretInterval,
                &QWidget::setEnabled);
        m_fileInterpret->setEnabled(current.dshEnabled);
        m_fileInterpretInterval->setEnabled(current.dshEnabled);

        QWidget *chimeHost = formHost(this);
        auto *chimeForm = new QFormLayout(chimeHost);
        m_chimeEnabled = new ToggleSwitch(
            QStringLiteral("启用语音报时（到点念一句时间。免打扰期间不出声，气泡照旧攒着。）"),
            chimeHost);
        m_chimeEnabled->setObjectName(QStringLiteral("chimeEnabled"));
        m_chimeEnabled->setChecked(current.chimeEnabled);
        chimeForm->addRow(m_chimeEnabled);
        m_chimeSchedule = new QComboBox(chimeHost);
        m_chimeSchedule->setObjectName(QStringLiteral("chimeSchedule"));
        for (const QString &key : chimeScheduleKeys())
            m_chimeSchedule->addItem(chimeScheduleLabel(key), key);
        const int scheduleIndex = m_chimeSchedule->findData(cleanChimeSchedule(current.chimeSchedule));
        m_chimeSchedule->setCurrentIndex(scheduleIndex >= 0 ? scheduleIndex : 0);
        addSettingRow(chimeForm, QStringLiteral("报时频率"),
                      QStringLiteral("多久报一次。"), m_chimeSchedule);
        m_chimeCustomTimes = new QLineEdit(chimeHost);
        m_chimeCustomTimes->setObjectName(QStringLiteral("chimeCustomTimes"));
        m_chimeCustomTimes->setPlaceholderText(QStringLiteral("如 08:30, 12:00, 23:59（逗号分隔）"));
        m_chimeCustomTimes->setText(current.chimeCustomTimes);
        addSettingRow(chimeForm, QStringLiteral("自定义时间点"),
                      QStringLiteral("选了「自定义时间点」才生效。"), m_chimeCustomTimes);
        auto syncChimeCustomEnabled = [this]() {
            if (m_chimeCustomTimes == nullptr || m_chimeSchedule == nullptr)
                return;
            m_chimeCustomTimes->setEnabled(
                m_chimeSchedule->currentData().toString() == QLatin1String("custom"));
        };
        connect(m_chimeSchedule, &QComboBox::currentIndexChanged,
                this, [syncChimeCustomEnabled](int) { syncChimeCustomEnabled(); });
        syncChimeCustomEnabled();
        m_chimeVolume = new QSpinBox(chimeHost);
        m_chimeVolume->setObjectName(QStringLiteral("chimeVolume"));
        m_chimeVolume->setRange(0, 100);
        m_chimeVolume->setSuffix(QStringLiteral(" %"));
        m_chimeVolume->setValue(cleanChimeVolume(current.chimeVolume));
        addSettingRow(chimeForm, QStringLiteral("音量"),
                      QStringLiteral("报时的声音大小。"), m_chimeVolume);

        m_chimeShowBubble = new ToggleSwitch(
            QStringLiteral("报时气泡（报时时在头顶显示文字。）"), chimeHost);
        m_chimeShowBubble->setObjectName(QStringLiteral("chimeShowBubble"));
        m_chimeShowBubble->setChecked(current.chimeShowBubble);
        chimeForm->addRow(m_chimeShowBubble);
        m_chimeShowQuote = new ToggleSwitch(
            QStringLiteral("台词/歌词（顺带念一句台词，每天整套换新。）"), chimeHost);
        m_chimeShowQuote->setObjectName(QStringLiteral("chimeShowQuote"));
        m_chimeShowQuote->setChecked(current.chimeShowQuote);
        chimeForm->addRow(m_chimeShowQuote);

        // 音色 / 语速 / 音调：真正界面上归 TTS 域，这里保留控件与双向同步（配置同键）。
        m_chimeEdgeVoice = new QComboBox(chimeHost);
        m_chimeEdgeVoice->setObjectName(QStringLiteral("chimeEdgeVoice"));
        for (const auto &option : EdgeTts::voiceOptions())
            m_chimeEdgeVoice->addItem(option.second, option.first);
        const QString chimeVoiceId = EdgeTts::normalizeVoice(current.edgeTtsVoice);
        int chimeVoiceIdx = m_chimeEdgeVoice->findData(chimeVoiceId);
        if (chimeVoiceIdx < 0) {
            m_chimeEdgeVoice->addItem(chimeVoiceId, chimeVoiceId);
            chimeVoiceIdx = m_chimeEdgeVoice->count() - 1;
        }
        m_chimeEdgeVoice->setCurrentIndex(chimeVoiceIdx);
        m_chimeEdgeVoice->hide();
        m_chimeEdgeRate = new QSpinBox(chimeHost);
        m_chimeEdgeRate->setObjectName(QStringLiteral("chimeEdgeRate"));
        m_chimeEdgeRate->setRange(-100, 100);
        m_chimeEdgeRate->setSingleStep(5);
        m_chimeEdgeRate->setSuffix(QStringLiteral(" %"));
        m_chimeEdgeRate->setValue(qBound(-100, current.edgeTtsRate, 100));
        m_chimeEdgeRate->hide();
        m_chimeEdgePitch = new QSpinBox(chimeHost);
        m_chimeEdgePitch->setObjectName(QStringLiteral("chimeEdgePitch"));
        m_chimeEdgePitch->setRange(-50, 50);
        m_chimeEdgePitch->setSingleStep(5);
        m_chimeEdgePitch->setSuffix(QStringLiteral(" Hz"));
        m_chimeEdgePitch->setValue(qBound(-50, current.edgeTtsPitch, 50));
        m_chimeEdgePitch->hide();

        if (m_edgeVoice != nullptr) {
            m_edgeVoice->blockSignals(true);
            if (m_edgeVoice->findData(chimeVoiceId) < 0)
                m_edgeVoice->addItem(chimeVoiceId, chimeVoiceId);
            m_edgeVoice->setCurrentIndex(m_edgeVoice->findData(chimeVoiceId));
            m_edgeVoice->blockSignals(false);
        }
        if (m_edgeRate != nullptr) {
            m_edgeRate->setValue(m_chimeEdgeRate->value());
        }
        if (m_edgePitch != nullptr) {
            m_edgePitch->setValue(m_chimeEdgePitch->value());
        }
        connect(m_chimeEdgeVoice, &QComboBox::currentIndexChanged, this, [this](int) {
            if (m_edgeVoice == nullptr || m_chimeEdgeVoice == nullptr) return;
            const QString id = m_chimeEdgeVoice->currentData().toString();
            m_edgeVoice->blockSignals(true);
            int idx = m_edgeVoice->findData(id);
            if (idx < 0) {
                m_edgeVoice->addItem(id, id);
                idx = m_edgeVoice->findData(id);
            }
            m_edgeVoice->setCurrentIndex(idx);
            m_edgeVoice->blockSignals(false);
        });
        if (m_edgeVoice != nullptr) {
            connect(m_edgeVoice, &QComboBox::currentIndexChanged, this, [this](int) {
                if (m_chimeEdgeVoice == nullptr || m_edgeVoice == nullptr) return;
                const QString id = m_edgeVoice->currentData().toString();
                m_chimeEdgeVoice->blockSignals(true);
                int idx = m_chimeEdgeVoice->findData(id);
                if (idx < 0) {
                    m_chimeEdgeVoice->addItem(id, id);
                    idx = m_chimeEdgeVoice->findData(id);
                }
                m_chimeEdgeVoice->setCurrentIndex(idx);
                m_chimeEdgeVoice->blockSignals(false);
            });
        }
        connect(m_chimeEdgeRate, &QSpinBox::valueChanged, this, [this](int value) {
            if (m_edgeRate == nullptr) return;
            m_edgeRate->blockSignals(true);
            m_edgeRate->setValue(value);
            m_edgeRate->blockSignals(false);
        });
        connect(m_chimeEdgePitch, &QSpinBox::valueChanged, this, [this](int value) {
            if (m_edgePitch == nullptr) return;
            m_edgePitch->blockSignals(true);
            m_edgePitch->setValue(value);
            m_edgePitch->blockSignals(false);
        });
        if (m_edgeRate != nullptr) {
            connect(m_edgeRate, &QSpinBox::valueChanged, this, [this](int value) {
                if (m_chimeEdgeRate == nullptr) return;
                m_chimeEdgeRate->blockSignals(true);
                m_chimeEdgeRate->setValue(value);
                m_chimeEdgeRate->blockSignals(false);
            });
        }
        if (m_edgePitch != nullptr) {
            connect(m_edgePitch, &QSpinBox::valueChanged, this, [this](int value) {
                if (m_chimeEdgePitch == nullptr) return;
                m_chimeEdgePitch->blockSignals(true);
                m_chimeEdgePitch->setValue(value);
                m_chimeEdgePitch->blockSignals(false);
            });
        }

        m_chimePreviewBtn = new QPushButton(QStringLiteral("立即试听"), chimeHost);
        m_chimePreviewBtn->setObjectName(QStringLiteral("chimePreviewButton"));
        m_chimePreviewBtn->setToolTip(
            QStringLiteral("马上按当前配置念一句。"));
        connect(m_chimePreviewBtn, &QPushButton::clicked, this,
                [this]() { emit chimePreviewRequested(festivalPreviewConfig()); });
        addSettingRow(chimeForm, QStringLiteral("立即试听"),
                      QStringLiteral("马上按当前配置念一句。"), m_chimePreviewBtn);

        m_chimeCustomZh = new QPlainTextEdit(chimeHost);
        m_chimeCustomZh->setObjectName(QStringLiteral("chimeCustomQuotesZh"));
        m_chimeCustomZh->setMinimumHeight(56);
        m_chimeCustomZh->setMaximumHeight(90);
        m_chimeCustomZh->setPlaceholderText(
            QStringLiteral("每行一条，例如：\n又是元气满满的一天～\n该起来喝口水、动一动啦。"));
        m_chimeCustomZh->setPlainText(current.chimeCustomQuotesZh);
        addSettingRow(chimeForm, QStringLiteral("自定义台词/歌词（中文）"),
                      QStringLiteral("每行一条；填了替换内置，中文音色用。"),
                      m_chimeCustomZh, true);

        m_chimeCustomEn = new QPlainTextEdit(chimeHost);
        m_chimeCustomEn->setObjectName(QStringLiteral("chimeCustomQuotesEn"));
        m_chimeCustomEn->setMinimumHeight(56);
        m_chimeCustomEn->setMaximumHeight(90);
        m_chimeCustomEn->setPlaceholderText(
            QStringLiteral("One quote per line, e.g.\nTake a short break and stretch.\nYou've got this!"));
        m_chimeCustomEn->setPlainText(current.chimeCustomQuotesEn);
        addSettingRow(chimeForm, QStringLiteral("自定义台词/歌词（英文）"),
                      QStringLiteral("每行一条；填了替换内置，英文音色用。"),
                      m_chimeCustomEn, true);

        // 节日提醒（旧版五组：何时提醒 / 提醒哪些日子 / 怎么提醒 / 你的生日 / 少用项）
        QWidget *festivalWhenHost = formHost(this);
        auto *festivalWhenForm = new QFormLayout(festivalWhenHost);
        m_festivalEnabled = new ToggleSwitch(
            QStringLiteral("启用节日提醒（节日当天在桌宠头顶说一声。）"), festivalWhenHost);
        m_festivalEnabled->setChecked(current.festivalReminderEnabled);
        festivalWhenForm->addRow(m_festivalEnabled);
        m_festivalMode = new QComboBox(festivalWhenHost);
        m_festivalMode->addItem(QStringLiteral("按提醒次数"), QStringLiteral("times"));
        m_festivalMode->addItem(QStringLiteral("自定义时间点"), QStringLiteral("custom"));
        m_festivalMode->setCurrentIndex(cleanFestivalMode(current.festivalReminderMode) == QLatin1String("custom") ? 1 : 0);
        addSettingRow(festivalWhenForm, QStringLiteral("提醒方式"),
                      QStringLiteral("按次数平摊，或自己定时刻。"), m_festivalMode);
        m_festivalCount = new QSpinBox(festivalWhenHost);
        m_festivalCount->setRange(kFestivalMinCount, kFestivalMaxCount);
        m_festivalCount->setValue(qBound(kFestivalMinCount, current.festivalReminderCount, kFestivalMaxCount));
        m_festivalCount->setSuffix(QStringLiteral(" 次"));
        addSettingRow(festivalWhenForm, QStringLiteral("每天提醒几次"),
                      QStringLiteral("每天 1–6 次，白天均匀响起。"), m_festivalCount);
        m_festivalTimes = new QLineEdit(festivalWhenHost);
        m_festivalTimes->setPlaceholderText(QStringLiteral("HH:MM，逗号分隔，如 09:00,20:00"));
        m_festivalTimes->setText(current.festivalReminderTimes);
        addSettingRow(festivalWhenForm, QStringLiteral("自定义提醒时间"),
                      QStringLiteral("逗号分隔；留空按 09:00。"), m_festivalTimes);
        const bool festivalTimesMode = m_festivalMode->currentData().toString() == QLatin1String("times");
        m_festivalCount->setEnabled(current.festivalReminderEnabled && festivalTimesMode);
        m_festivalTimes->setEnabled(current.festivalReminderEnabled && !festivalTimesMode);
        connect(m_festivalMode, &QComboBox::currentIndexChanged, this, [this](int) {
            const bool timesMode = m_festivalMode->currentData().toString() == QLatin1String("times");
            m_festivalCount->setEnabled(m_festivalEnabled->isChecked() && timesMode);
            m_festivalTimes->setEnabled(m_festivalEnabled->isChecked() && !timesMode);
        });

        QWidget *festivalCatsHost = formHost(this);
        auto *festivalCatsForm = new QFormLayout(festivalCatsHost);
        m_festivalCn = new ToggleSwitch(
            QStringLiteral("中国节日（春节、端午、中秋、国庆等。）"), festivalCatsHost);
        m_festivalCn->setChecked(current.festivalReminderCn);
        festivalCatsForm->addRow(m_festivalCn);
        m_festivalSolarTerms = new ToggleSwitch(
            QStringLiteral("24 节气（立春、雨水……冬至共 24 个。）"), festivalCatsHost);
        m_festivalSolarTerms->setChecked(current.festivalReminderSolarTerms);
        festivalCatsForm->addRow(m_festivalSolarTerms);
        m_festivalWest = new ToggleSwitch(
            QStringLiteral("西方节日（情人节、万圣节、圣诞节等。）"), festivalCatsHost);
        m_festivalWest->setChecked(current.festivalReminderWest);
        festivalCatsForm->addRow(m_festivalWest);

        QWidget *festivalHowHost = formHost(this);
        auto *festivalHowForm = new QFormLayout(festivalHowHost);
        m_festivalSpeak = new ToggleSwitch(
            QStringLiteral("语音播报（念出声；音色等沿用语音报时。与报时共用一条音频通道，同一分钟时"
                           "由报时先念。免打扰期间不出声，气泡照旧。）"), festivalHowHost);
        m_festivalSpeak->setChecked(current.festivalReminderSpeak);
        festivalHowForm->addRow(m_festivalSpeak);
        m_festivalAnimation = new ToggleSwitch(
            QStringLiteral("节日动画（当天第一次顺带播一段节日动作。）"), festivalHowHost);
        m_festivalAnimation->setObjectName(QStringLiteral("festivalAnimationCheck"));
        m_festivalAnimation->setChecked(current.festivalReminderAnimation);
        festivalHowForm->addRow(m_festivalAnimation);
        m_festivalShowQuote = new ToggleSwitch(
            QStringLiteral("附带文案（在节日后面附一句诗词或名言。）"), festivalHowHost);
        m_festivalShowQuote->setChecked(current.festivalReminderShowQuote);
        festivalHowForm->addRow(m_festivalShowQuote);

        QWidget *festivalBirthHost = formHost(this);
        auto *festivalBirthForm = new QFormLayout(festivalBirthHost);
        m_festivalBirthday = new QLineEdit(festivalBirthHost);
        m_festivalBirthday->setObjectName(QStringLiteral("festivalBirthdayEdit"));
        m_festivalBirthday->setPlaceholderText(
            QStringLiteral("如 10-24；留空 = 不提醒（2 月 29 日仅在闰年提醒）"));
        m_festivalBirthday->setText(current.festivalBirthday);
        addSettingRow(festivalBirthForm, QStringLiteral("我的生日"),
                      QStringLiteral("当天送上祝福；留空不提醒。"), m_festivalBirthday);

        QWidget *festivalRareHost = formHost(this);
        auto *festivalRareForm = new QFormLayout(festivalRareHost);
        m_festivalFoldToggle = new QPushButton(QStringLiteral("展开"), festivalRareHost);
        m_festivalFoldToggle->setObjectName(QStringLiteral("festivalFoldToggle"));
        m_festivalFoldToggle->setCheckable(true);
        m_festivalFoldToggle->setToolTip(QStringLiteral("点「展开」自定义祝福语；默认用内置库。"));
        festivalRareForm->addRow(settingRowWidget(
            QStringLiteral("自定义文案（折叠）"),
            QStringLiteral("点「展开」自定义祝福语；默认用内置库。"),
            m_festivalFoldToggle, festivalRareHost));

        m_festivalFoldBody = new QWidget(festivalRareHost);
        m_festivalFoldBody->setObjectName(QStringLiteral("festivalFoldBody"));
        auto *festivalFoldForm = new QFormLayout(m_festivalFoldBody);
        festivalFoldForm->setContentsMargins(0, 0, 0, 0);
        m_festivalCustomCn = new QPlainTextEdit(m_festivalFoldBody);
        m_festivalCustomCn->setObjectName(QStringLiteral("festivalCustomCnEdit"));
        m_festivalCustomCn->setMinimumHeight(84);
        m_festivalCustomCn->setMaximumHeight(180);
        m_festivalCustomCn->setPlaceholderText(QStringLiteral(
            "每行一条，追加到内置中文文案库（古诗词/名言），例如：\n"
            "今夜月明人尽望，不知秋思落谁家。"));
        m_festivalCustomCn->setPlainText(current.festivalCustomQuotesCn);
        addSettingRow(festivalFoldForm, QStringLiteral("自定义中文文案"),
                      QStringLiteral("每行一条；填了追加在内置库后。"), m_festivalCustomCn, true);

        m_festivalCustomWest = new QPlainTextEdit(m_festivalFoldBody);
        m_festivalCustomWest->setObjectName(QStringLiteral("festivalCustomWestEdit"));
        m_festivalCustomWest->setMinimumHeight(84);
        m_festivalCustomWest->setMaximumHeight(180);
        m_festivalCustomWest->setPlaceholderText(QStringLiteral(
            "One quote per line, appended to the built-in Western library.\n"
            "内置库只收录公有领域作品；其余（如影视/游戏台词）请自行在此添加。"));
        m_festivalCustomWest->setPlainText(current.festivalCustomQuotesWest);
        addSettingRow(festivalFoldForm, QStringLiteral("自定义西文文案"),
                      QStringLiteral("每行一条；填了追加在内置库后。"), m_festivalCustomWest, true);

        m_festivalPreviewBtn = new QPushButton(QStringLiteral("立即试听"), m_festivalFoldBody);
        m_festivalPreviewBtn->setObjectName(QStringLiteral("festivalPreviewButton"));
        m_festivalPreviewBtn->setToolTip(
            QStringLiteral("马上按当前设置演示一次。"));
        connect(m_festivalPreviewBtn, &QPushButton::clicked, this,
                [this]() { emit festivalPreviewRequested(festivalPreviewConfig()); });
        addSettingRow(festivalFoldForm, QStringLiteral("立即试听"),
                      QStringLiteral("马上按当前设置演示一次。"), m_festivalPreviewBtn);
        festivalRareForm->addRow(m_festivalFoldBody);
        m_festivalFoldBody->setVisible(false);
        connect(m_festivalFoldToggle, &QPushButton::toggled, this, [this](bool open) {
            m_festivalFoldBody->setVisible(open);
            m_festivalFoldToggle->setText(open ? QStringLiteral("收起")
                                               : QStringLiteral("展开"));
        });

        auto syncFestivalEnabled = [this](bool enabled) {
            const bool timesMode = m_festivalMode->currentData().toString() == QLatin1String("times");
            m_festivalCount->setEnabled(enabled && timesMode);
            m_festivalTimes->setEnabled(enabled && !timesMode);
            m_festivalCn->setEnabled(enabled);
            m_festivalSolarTerms->setEnabled(enabled);
            m_festivalWest->setEnabled(enabled);
            m_festivalShowQuote->setEnabled(enabled);
            m_festivalSpeak->setEnabled(enabled);
            m_festivalAnimation->setEnabled(enabled);
            m_festivalBirthday->setEnabled(enabled);
            m_festivalCustomCn->setEnabled(enabled);
            m_festivalCustomWest->setEnabled(enabled);
        };
        connect(m_festivalEnabled, &QCheckBox::toggled, this, syncFestivalEnabled);
        syncFestivalEnabled(current.festivalReminderEnabled);

        // 天气（M4-T66，旧版 pet/weather/settings.py 三行：启用天气 / 当前城市 / 城市列表）
        QWidget *weatherHost = formHost(this);
        auto *weatherForm = new QFormLayout(weatherHost);
        m_weatherEnabled = new ToggleSwitch(
            QStringLiteral("启用天气（右键菜单显示「查看天气」与「天气城市」。只在点「查看天气」或"
                           "切换城市时联网取一次数（中国天气网优先，open-meteo 兜底），平时不请求、"
                           "不打扰；关掉后菜单里保留这两个入口并置灰，悬停能看到关闭原因。）"),
            weatherHost);
        m_weatherEnabled->setObjectName(QStringLiteral("weatherEnabled"));
        m_weatherEnabled->setChecked(current.weatherEnabled);
        weatherForm->addRow(m_weatherEnabled);
        m_weatherCity = new QLineEdit(weatherHost);
        m_weatherCity->setObjectName(QStringLiteral("weatherCity"));
        m_weatherCity->setPlaceholderText(QStringLiteral("如 鹿城（留空 = 还没选，菜单里会引导去添加）"));
        m_weatherCity->setText(current.weatherCity);
        addSettingRow(weatherForm, QStringLiteral("当前城市"),
                      QStringLiteral("气泡里报的那个城市。留空 = 还没选，此时点「查看天气」会提示去菜单里添加。"),
                      m_weatherCity);
        m_weatherCityList = new QPlainTextEdit(weatherHost);
        m_weatherCityList->setObjectName(QStringLiteral("weatherCityList"));
        m_weatherCityList->setPlaceholderText(QStringLiteral("每行一个城市，最多 12 个，例如：\n北京\n鹿城\nTokyo"));
        m_weatherCityList->setPlainText(current.weatherCityList.join(QLatin1Char('\n')));
        m_weatherCityList->setMaximumHeight(180);
        m_weatherCityList->setMinimumHeight(84);
        addSettingRow(weatherForm, QStringLiteral("城市列表（最多 12 个）"),
                      QStringLiteral("每行一个。右键菜单「天气城市」里点一下即可切换，当前城市打勾；"
                                     "列表保留你写的名字，取数时对带行政区后缀的名字（鹿城区）会自动再试一次。"),
                      m_weatherCityList, true);

        // 每日一签
        QWidget *divinationHost = formHost(this);
        auto *divinationForm = new QFormLayout(divinationHost);
        m_divinationEnabled = new ToggleSwitch(
            QStringLiteral("每日一签（右键「抽支签」出当天的签：一天一支，当天再点显示同一支，次日 0 点"
                           "换新；跨天一轮不重复（48 支走完再轮回）。签只跟日期有关，不涉及任何个人信息。）"),
            divinationHost);
        m_divinationEnabled->setChecked(current.divinationEnabled);
        divinationForm->addRow(m_divinationEnabled);
        m_divinationSpeak = new ToggleSwitch(
            QStringLiteral("抽签时念出来（念一遍「抽签中...」起手，再接签题、四句签诗与解签"
                           "（复用语音报时的音色与音频通道）。默认关闭。）"), divinationHost);
        m_divinationSpeak->setChecked(current.divinationSpeak);
        divinationForm->addRow(m_divinationSpeak);
        auto *divinationPreview = new QPushButton(QStringLiteral("试听今天的签"), divinationHost);
        divinationPreview->setToolTip(QStringLiteral(
            "按当前配置立刻抽一次并出声（不动签号：还是今天那一支）"));
        connect(divinationPreview, &QPushButton::clicked, this, [this, current]() {
            Config preview = current;
            preview.divinationSpeak = m_divinationSpeak->isChecked();
            emit divinationPreviewRequested(preview);
        });
        addSettingRow(divinationForm, QStringLiteral("试听今天的签"),
                      QStringLiteral("按当前配置立刻走一遍抽签（含「抽签中...」与念签文）。"
                                     "不改签号：还是今天那一支，只是让你先听听声音。"),
                      divinationPreview);
        m_divinationHint = new ToggleSwitch(
            QStringLiteral("每天提醒一次（当天还没抽签时，第一次点桌宠冒一行「今日的签还没看」。"
                           "一天只提示一次，不会主动弹窗打扰。）"), divinationHost);
        m_divinationHint->setChecked(current.divinationHint);
        divinationForm->addRow(m_divinationHint);
        connect(m_divinationEnabled, &QCheckBox::toggled, this, [this](bool on) {
            m_divinationHint->setEnabled(on);
            m_divinationSpeak->setEnabled(on);
        });
        m_divinationHint->setEnabled(current.divinationEnabled);
        m_divinationSpeak->setEnabled(current.divinationEnabled);

        // 待办提醒（旧版 todo_reminder_* 三行）
        QWidget *todoHost = formHost(this);
        auto *todoForm = new QFormLayout(todoHost);
        m_todoReminderEnabled = new ToggleSwitch(
            QStringLiteral("待办提醒（到点通过气泡或桌面通知提醒；待办条目在右键菜单「待办提醒」"
                           "面板中管理。）"), todoHost);
        m_todoReminderEnabled->setChecked(current.todoReminderEnabled);
        todoForm->addRow(m_todoReminderEnabled);
        m_todoReminderLead = new QSpinBox(todoHost);
        m_todoReminderLead->setRange(0, 60);
        m_todoReminderLead->setSuffix(QStringLiteral(" 分钟"));
        m_todoReminderLead->setValue(qBound(0, current.todoReminderLeadMinutes, 60));
        addSettingRow(todoForm, QStringLiteral("提前提醒"),
                      QStringLiteral("到点前提前提醒的分钟数（0~60，0 = 不提前，仅准点提醒一次）。"),
                      m_todoReminderLead);
        m_todoReminderSpeak = new ToggleSwitch(
            QStringLiteral("语音播报（到点时把提醒念出来；音色 / 语速 / 音量与「语音报时」共用同一套"
                           "（设置 → TTS），本项只控制开与关。免打扰期间不出声，也不在结束后补播。）"),
            todoHost);
        m_todoReminderSpeak->setChecked(current.todoReminderSpeak);
        todoForm->addRow(m_todoReminderSpeak);
        connect(m_todoReminderEnabled, &QCheckBox::toggled, this, [this](bool on) {
            m_todoReminderLead->setEnabled(on);
            m_todoReminderSpeak->setEnabled(on);
        });
        m_todoReminderLead->setEnabled(current.todoReminderEnabled);
        m_todoReminderSpeak->setEnabled(current.todoReminderEnabled);

        // 主动识屏（旧版 D89 口径：唯一总开关是「看看屏幕」页签里的「主动识屏」功能卡；
        // 设置行分「节奏 / 什么时候看 / 看哪些软件 / 细调」四组）。
        m_proScreenEnabled = new ToggleSwitch(this);
        m_proScreenEnabled->setObjectName(QStringLiteral("proScreenEnabled"));
        m_proScreenEnabled->setChecked(current.proactiveScreenEnabled);
        m_proScreenEnabled->hide();
        connect(m_dshEnabled, &QCheckBox::toggled, m_proScreenEnabled, &QWidget::setEnabled);
        m_proScreenEnabled->setEnabled(current.dshEnabled);

        QWidget *proRhythmHost = formHost(this);
        proRhythmHost->setObjectName(QStringLiteral("featureSettings_proactive"));
        auto *proRhythmForm = new QFormLayout(proRhythmHost);
        m_proScreenPreset = new QComboBox(proRhythmHost);
        m_proScreenPreset->setObjectName(QStringLiteral("proScreenPreset"));
        m_proScreenPreset->addItem(QStringLiteral("平衡（推荐）"), QStringLiteral("balanced"));
        m_proScreenPreset->addItem(QStringLiteral("安静"), QStringLiteral("quiet"));
        m_proScreenPreset->addItem(QStringLiteral("活跃"), QStringLiteral("active"));
        m_proScreenPreset->addItem(QStringLiteral("自定义参数"), QStringLiteral("custom"));
        const int presetIndex = m_proScreenPreset->findData(current.proactiveScreenPreset);
        m_proScreenPreset->setCurrentIndex(presetIndex >= 0 ? presetIndex : 0);
        addSettingRow(proRhythmForm, QStringLiteral("陪伴节奏预设"),
                      QStringLiteral("平衡 45s/5min/15次；安静 90s/10min/8次；活跃 20s/3min/25次"
                                     "（停留/冷却/每日上限）。"),
                      m_proScreenPreset);

        QWidget *proWhenHost = formHost(this);
        proWhenHost->setObjectName(QStringLiteral("featureSettings_proactive"));
        auto *proWhenForm = new QFormLayout(proWhenHost);
        m_proScreenRequireIdle = new ToggleSwitch(
            QStringLiteral("仅当我闲置时触发（勾选后，敲键盘/动鼠标时不打扰。）"), proWhenHost);
        m_proScreenRequireIdle->setObjectName(QStringLiteral("proScreenRequireIdle"));
        m_proScreenRequireIdle->setChecked(current.proactiveScreenRequireIdle);
        proWhenForm->addRow(m_proScreenRequireIdle);

        m_proScreenMinIdle = new QSpinBox(proWhenHost);
        m_proScreenMinIdle->setObjectName(QStringLiteral("proScreenMinIdle"));
        m_proScreenMinIdle->setRange(5, 3600);
        m_proScreenMinIdle->setValue(qBound(5, current.proactiveScreenMinIdleSeconds, 3600));
        m_proScreenMinIdle->setSuffix(QStringLiteral(" 秒"));
        addSettingRow(proWhenForm, QStringLiteral("闲置判定秒数"),
                      QStringLiteral("勾选上方后，闲置该秒数才触发。"), m_proScreenMinIdle);

        m_proScreenAllowMouseThrough = new ToggleSwitch(
            QStringLiteral("鼠标穿透时仍识屏（桌宠处于鼠标穿透状态时是否继续工作。）"), proWhenHost);
        m_proScreenAllowMouseThrough->setObjectName(QStringLiteral("proScreenAllowMouseThrough"));
        m_proScreenAllowMouseThrough->setChecked(current.proactiveScreenAllowMouseThrough);
        proWhenForm->addRow(m_proScreenAllowMouseThrough);

        m_proScreenPreCue = new ToggleSwitch(
            QStringLiteral("触发前先兆提示（触发前先冒一句「让我看看……」。）"), proWhenHost);
        m_proScreenPreCue->setObjectName(QStringLiteral("proScreenPreCue"));
        m_proScreenPreCue->setChecked(current.proactiveScreenPreCue);
        proWhenForm->addRow(m_proScreenPreCue);

        QWidget *proWhoHost = formHost(this);
        proWhoHost->setObjectName(QStringLiteral("featureSettings_proactive"));
        auto *proWhoForm = new QFormLayout(proWhoHost);
        m_proScreenWhitelist = new QPlainTextEdit(proWhoHost);
        m_proScreenWhitelist->setPlaceholderText(QStringLiteral("msedge.exe\ntitle:*会议*"));
        m_proScreenWhitelist->setPlainText(current.proactiveScreenWhitelist.join(QLatin1Char('\n')));
        m_proScreenWhitelist->setMaximumHeight(96);
        m_proScreenWhitelist->setMinimumHeight(72);
        addSettingRow(proWhoForm, QStringLiteral("白名单（每行一条）"),
                      QStringLiteral("进程名（如 msedge.exe）= 关注这个软件；title:关键词 = 只关注标题"
                                     "含该词的窗口。留空 = 不识屏。"),
                      m_proScreenWhitelist, true);

        m_proScreenAddBtn = new QPushButton(QStringLiteral("从当前前台窗口添加…"), proWhoHost);
        m_proScreenAddBtn->setObjectName(QStringLiteral("proScreenAddBtn"));
        addSettingRow(proWhoForm, QStringLiteral("快捷添加"),
                      QStringLiteral("点击后 3 秒内切换到目标窗口，自动采样进程名/标题。"),
                      m_proScreenAddBtn);

        m_proScreenClearMemBtn = new QPushButton(QStringLiteral("清除陪伴记忆"), proWhoHost);
        m_proScreenClearMemBtn->setObjectName(QStringLiteral("proScreenClearMemBtn"));
        addSettingRow(proWhoForm, QStringLiteral("清空陪伴记忆"),
                      QStringLiteral("只存进程名和活动分类（不落标题、不存截图），可随时清空。"),
                      m_proScreenClearMemBtn);

        m_proAddTimer.setSingleShot(true);
        connect(&m_proAddTimer, &QTimer::timeout, this, &SettingsDialog::doProAddForeground);
        connect(m_proScreenAddBtn, &QPushButton::clicked, this, [this]() {
            m_proScreenAddBtn->setEnabled(false);
            m_proScreenAddBtn->setText(QStringLiteral("请在 3 秒内切换到目标窗口…"));
            m_proAddTimer.start(3000);
        });
        connect(m_proScreenClearMemBtn, &QPushButton::clicked, this, [this]() {
            const QString path = m_userDataDir.isEmpty()
                                     ? QString()
                                     : QDir(m_userDataDir).filePath(
                                           QStringLiteral("proactive_screen_memory.json"));
            proactive::ProactiveMemory memory(path);
            if (!memory.clear()) {
                QMessageBox::warning(this, QStringLiteral("陪伴记忆"),
                                     QStringLiteral("未能清空陪伴记忆：主程序可能正在写入它，"
                                                    "或文件被安全软件占用，请稍后重试。"));
                return;
            }
            QMessageBox::information(this, QStringLiteral("陪伴记忆"),
                                     QStringLiteral("已清空主动识屏的短期陪伴记忆。"));
        });

        QWidget *proAdvHost = formHost(this);
        proAdvHost->setObjectName(QStringLiteral("featureSettings_proactive"));
        auto *proAdvForm = new QFormLayout(proAdvHost);
        m_proScreenDryRun = new ToggleSwitch(
            QStringLiteral("试运行（只记日志、不花钱）（开启后满足条件只写日志、不调用模型、"
                           "不消耗额度。）"), proAdvHost);
        m_proScreenDryRun->setObjectName(QStringLiteral("proScreenDryRun"));
        m_proScreenDryRun->setChecked(current.proactiveScreenDryRun);
        proAdvForm->addRow(m_proScreenDryRun);

        m_proScreenDwell = new QSpinBox(proAdvHost);
        m_proScreenDwell->setObjectName(QStringLiteral("proScreenDwell"));
        m_proScreenDwell->setRange(15, 600);
        m_proScreenDwell->setValue(current.proactiveScreenDwellSeconds);
        m_proScreenDwell->setSuffix(QStringLiteral(" 秒"));
        addSettingRow(proAdvForm, QStringLiteral("在同一窗口停多久才看（秒）"),
                      QStringLiteral("同一前台窗口持续停留该时长才可能触发。"), m_proScreenDwell);

        m_proScreenCooldown = new QDoubleSpinBox(proAdvHost);
        m_proScreenCooldown->setObjectName(QStringLiteral("proScreenCooldown"));
        m_proScreenCooldown->setRange(0.5, 120.0);
        m_proScreenCooldown->setDecimals(1);
        m_proScreenCooldown->setSingleStep(0.5);
        m_proScreenCooldown->setValue(current.proactiveScreenCooldownMinutes);
        m_proScreenCooldown->setSuffix(QStringLiteral(" 分钟"));
        addSettingRow(proAdvForm, QStringLiteral("两次搭话至少间隔"),
                      QStringLiteral("两次关怀的最短间隔，支持秒/分钟。"), m_proScreenCooldown);

        m_proScreenMinInterval = new QSpinBox(proAdvHost);
        m_proScreenMinInterval->setObjectName(QStringLiteral("proScreenMinInterval"));
        m_proScreenMinInterval->setRange(30, 3600);
        m_proScreenMinInterval->setValue(qBound(30, current.proactiveScreenMinRequestIntervalSeconds, 3600));
        m_proScreenMinInterval->setSuffix(QStringLiteral(" 秒"));
        addSettingRow(proAdvForm, QStringLiteral("两次识屏最短间隔（秒）"),
                      QStringLiteral("免费模型的硬保护，不建议调太小。"), m_proScreenMinInterval);

        m_proScreenCap = new QSpinBox(proAdvHost);
        m_proScreenCap->setRange(1, 9999);
        m_proScreenCap->setValue(current.proactiveScreenDailyCap);
        m_proScreenCap->setSuffix(QStringLiteral(" 次/天"));
        addSettingRow(proAdvForm, QStringLiteral("每日请求上限"),
                      QStringLiteral("DeepSeek 视觉单次约 ¥0.003；上限 9999 约等于不限。"), m_proScreenCap);

        auto syncProEnabled = [this](bool enabled) {
            m_proScreenDryRun->setEnabled(enabled);
            m_proScreenPreset->setEnabled(enabled);
            m_proScreenWhitelist->setEnabled(enabled);
            m_proScreenMinInterval->setEnabled(enabled);
            m_proScreenRequireIdle->setEnabled(enabled);
            m_proScreenMinIdle->setEnabled(enabled && m_proScreenRequireIdle->isChecked());
            m_proScreenAllowMouseThrough->setEnabled(enabled);
            m_proScreenPreCue->setEnabled(enabled);
            m_proScreenAddBtn->setEnabled(enabled);
            m_proScreenClearMemBtn->setEnabled(enabled);
            const bool custom = m_proScreenPreset->currentData().toString() == QLatin1String("custom");
            m_proScreenDwell->setEnabled(enabled && custom);
            m_proScreenCooldown->setEnabled(enabled && custom);
            m_proScreenCap->setEnabled(enabled && custom);
        };
        connect(m_proScreenEnabled, &QCheckBox::toggled, this, syncProEnabled);
        connect(m_proScreenPreset, &QComboBox::currentIndexChanged, this,
                [this, syncProEnabled](int) { syncProEnabled(m_proScreenEnabled->isChecked()); });
        connect(m_proScreenRequireIdle, &QCheckBox::toggled, this,
                [this, syncProEnabled](bool) { syncProEnabled(m_proScreenEnabled->isChecked()); });
        syncProEnabled(current.proactiveScreenEnabled);

        // 功能模块激活（M4-T37，对齐旧版 feature_activation / settings_features）：只列可停用模块，
        // pinned 模块恒激活，开关归各自设置页；保存后即时生效（无需重启）。
        // M4-T100：一张模块一张卡（徽标 / 一句话说明 / 「对应：」/「· 保存后生效」/
        // 依赖小字），看看屏幕关掉时主动识屏勾选框禁用（D89）。
        QWidget *featureHost = formHost(this);
        auto *featureForm = new QVBoxLayout(featureHost);
        featureForm->setContentsMargins(0, 0, 0, 0);
        featureForm->setSpacing(8);
        // 当前启用集预览与 isActive 同源（pendingEnabled）：盘上合法值优先，
        // 未判定时跟随冻结快照，未冻结才回落迁移基线。
        const QStringList enabledFeatures =
            featureactivation::pendingEnabled(current.featureActivation);
        const QStringList baselineFeatures = enabledFeatures;
        m_featurePending.clear();
        for (const QString &id : enabledFeatures) {
            for (const featureactivation::FeatureSpec &spec : featureactivation::features()) {
                if (spec.id == id && !spec.pinned)
                    m_featurePending.insert(id);
            }
        }
        struct FeatureCardWidgets {
            QCheckBox *check = nullptr;
            QLabel *pending = nullptr;
            QLabel *depHint = nullptr;
        };
        QHash<QString, FeatureCardWidgets> featureCards;
        auto badgeText = [](const featureactivation::FeatureSpec &spec) {
            QStringList badges;
            if (spec.needsBrain)
                badges.append(QStringLiteral("对接"));
            else if (spec.needsNetwork)
                badges.append(QStringLiteral("联网"));
            if (spec.needsPaid)
                badges.append(QStringLiteral("可能要花钱/凭据"));
            if (spec.needsExternalProcess)
                badges.append(QStringLiteral("会拉起外部程序"));
            return badges.join(QStringLiteral(" · "));
        };
        auto specName = [](const QString &id) {
            for (const featureactivation::FeatureSpec &s : featureactivation::features())
                if (s.id == id)
                    return s.name;
            return id;
        };
        for (const featureactivation::FeatureSpec &spec : featureactivation::features()) {
            if (spec.pinned)
                continue;
            QWidget *cardHost = featureHost;
            QVBoxLayout *cardLayout = featureForm;
            auto *frame = new QFrame(cardHost);
            frame->setObjectName(QStringLiteral("featureCard_") + spec.id);
            featureFrames.insert(spec.id, frame);
            auto *outer = new QHBoxLayout(frame);
            outer->setContentsMargins(14, 12, 14, 12);
            outer->setSpacing(12);
            auto *main = new QVBoxLayout;
            main->setContentsMargins(0, 0, 0, 0);
            main->setSpacing(4);
            auto *head = new QHBoxLayout;
            head->setSpacing(8);
            auto *label = new QLabel(spec.name, frame);
            label->setObjectName(QStringLiteral("settingLabel"));
            head->addWidget(label, 0);
            auto *pending = new QLabel(QStringLiteral("· 保存后生效"), frame);
            pending->setObjectName(QStringLiteral("settingHint"));
            pending->hide();
            head->addWidget(pending, 0);
            const QString badge = badgeText(spec);
            if (!badge.isEmpty()) {
                auto *badgeLabel = new QLabel(badge, frame);
                badgeLabel->setObjectName(QStringLiteral("settingHint"));
                head->addWidget(badgeLabel, 0);
            }
            head->addStretch(1);
            main->addLayout(head);
            auto *desc = new QLabel(spec.desc, frame);
            desc->setObjectName(QStringLiteral("settingHint"));
            desc->setWordWrap(true);
            main->addWidget(desc);
            if (!spec.entryNames.isEmpty()) {
                auto *entries = new QLabel(
                    QStringLiteral("对应：") + spec.entryNames.join(QStringLiteral("、")), frame);
                entries->setObjectName(QStringLiteral("settingHint"));
                entries->setWordWrap(true);
                main->addWidget(entries);
            }
            auto *depHint = new QLabel(frame);
            depHint->setObjectName(QStringLiteral("settingHint"));
            depHint->setWordWrap(true);
            depHint->hide();
            main->addWidget(depHint);
            outer->addLayout(main, 1);
            auto *check = new ToggleSwitch(frame);
            check->setObjectName(QStringLiteral("feature_") + spec.id);
            check->setAccessibleName(QStringLiteral("启用") + spec.name);
            const bool activeNow = spec.id == QLatin1String("proactive")
                                       ? (current.proactiveScreenEnabled
                                          && enabledFeatures.contains(spec.id))
                                       : enabledFeatures.contains(spec.id);
            check->setChecked(activeNow);
            check->setToolTip(spec.desc);
            if (spec.id == QLatin1String("proactive")) {
                connect(check, &QCheckBox::toggled, this, [this](bool on) {
                    if (m_proScreenEnabled != nullptr)
                        m_proScreenEnabled->setChecked(on);
                });
            }
            const QString cardId = spec.id;
            connect(check, &QCheckBox::toggled, this, [this, cardId](bool on) {
                if (on)
                    m_featurePending.insert(cardId);
                else
                    m_featurePending.remove(cardId);
            });
            m_featureChecks.insert(spec.id, check);
            outer->addWidget(check, 0, Qt::AlignTop);
            cardLayout->addWidget(frame);
            featureCards.insert(spec.id, FeatureCardWidgets{check, pending, depHint});
        }
        auto refreshFeatureHints = [this, featureCards, baselineFeatures, specName]() {
            QStringList enabled;
            for (auto it = featureCards.constBegin(); it != featureCards.constEnd(); ++it) {
                if (it.value().check != nullptr && it.value().check->isChecked())
                    enabled.append(it.key());
            }
            const auto resolved = featureactivation::resolveDependenciesDetailed(enabled);
            QHash<QString, QStringList> dependents;
            for (auto it = resolved.blocked.constBegin(); it != resolved.blocked.constEnd(); ++it) {
                const QString name = specName(it.key());
                for (const QString &missing : it.value())
                    dependents[missing].append(QStringLiteral("「%1」").arg(name));
            }
            for (auto it = featureCards.constBegin(); it != featureCards.constEnd(); ++it) {
                const FeatureCardWidgets &w = it.value();
                const bool checked = w.check != nullptr && w.check->isChecked();
                if (w.pending != nullptr)
                    w.pending->setVisible(checked != baselineFeatures.contains(it.key()));
                if (w.depHint != nullptr) {
                    const QStringList deps = dependents.value(it.key());
                    const QString depText = deps.isEmpty()
                                                ? QString()
                                                : deps.join(QStringLiteral("、"))
                                                      + QStringLiteral("需要它才能用");
                    w.depHint->setText(depText);
                    w.depHint->setVisible(!depText.isEmpty());
                }
            }
            // D89：看看屏幕是主动识屏的前置——关掉前者，后者的开关不可选。
            auto vision = featureCards.value(QStringLiteral("vision")).check;
            auto proactive = featureCards.value(QStringLiteral("proactive")).check;
            if (vision != nullptr && proactive != nullptr)
                proactive->setEnabled(vision->isChecked());
        };
        for (auto it = featureCards.constBegin(); it != featureCards.constEnd(); ++it)
            connect(it.value().check, &QCheckBox::toggled, this, refreshFeatureHints);
        refreshFeatureHints();
        featureHost->hide();  // 旧版没有独立「功能模块」页；激活卡分别挂到业务页
        if (m_liveFeatureHost != nullptr) m_liveFeatureHost->hide();
        if (m_agentFeatureHost != nullptr) m_agentFeatureHost->hide();

        tabCards[QStringLiteral("dsh/live")].append(featureFrames.value(QStringLiteral("live")));
        if (auto *card = featureFrames.value(QStringLiteral("vision")))
            tabCards[QStringLiteral("features/look_screen")].append(card);
        if (auto *card = featureFrames.value(QStringLiteral("proactive")))
            tabCards[QStringLiteral("features/look_screen")].append(card);
        QList<QWidget *> proSections;
        proSections << makeCard(QStringLiteral("主动识屏 · 节奏"), proRhythmHost)
                    << makeCard(QStringLiteral("主动识屏 · 什么时候看"), proWhenHost)
                    << makeCard(QStringLiteral("主动识屏 · 看哪些软件"), proWhoHost)
                    << makeCard(QStringLiteral("主动识屏 · 细调（高级）"), proAdvHost);
        for (QWidget *section : proSections)
            tabCards[QStringLiteral("features/look_screen")].append(section);
        auto syncProRowsVisible = [proSections](bool on) {
            for (QWidget *section : proSections) {
                if (section != nullptr)
                    section->setVisible(on);
            }
        };
        if (m_proScreenEnabled != nullptr) {
            connect(m_proScreenEnabled, &QCheckBox::toggled, this, syncProRowsVisible);
            syncProRowsVisible(m_proScreenEnabled->isChecked());
        }

        if (auto *card = featureFrames.value(QStringLiteral("file_interpret")))
            tabCards[QStringLiteral("features/file_interpret")].append(card);
        QWidget *fileSection = fileHost != nullptr
                                   ? makeCard(QStringLiteral("拖文件解读"), fileHost)
                                   : nullptr;
        if (fileSection != nullptr)
            tabCards[QStringLiteral("features/file_interpret")].append(fileSection);
        if (QCheckBox *fileCheck = m_featureChecks.value(QStringLiteral("file_interpret"), nullptr)) {
            auto syncFileRowsVisible = [fileSection](bool on) {
                if (fileSection != nullptr)
                    fileSection->setVisible(on);
            };
            connect(fileCheck, &QCheckBox::toggled, this, syncFileRowsVisible);
            syncFileRowsVisible(fileCheck->isChecked());
        }
        tabCards[QStringLiteral("features/translate")].append(
            makeCard(QStringLiteral("翻译服务"), transHost));
        tabCards[QStringLiteral("features/chime")].append(
            makeCard(QStringLiteral("语音报时"), chimeHost));
        tabCards[QStringLiteral("features/festival")].append(
            makeCard(QStringLiteral("何时提醒"), festivalWhenHost));
        tabCards[QStringLiteral("features/festival")].append(
            makeCard(QStringLiteral("提醒哪些日子"), festivalCatsHost));
        tabCards[QStringLiteral("features/festival")].append(
            makeCard(QStringLiteral("怎么提醒"), festivalHowHost));
        tabCards[QStringLiteral("features/festival")].append(
            makeCard(QStringLiteral("你的生日"), festivalBirthHost));
        tabCards[QStringLiteral("features/festival")].append(
            makeCard(QStringLiteral("少用项"), festivalRareHost));
        tabCards[QStringLiteral("features/todo")].append(
            makeCard(QStringLiteral("待办提醒"), todoHost));
        // 旧版「互动」域页签：天气 / 趣味（每日一签）。
        tabCards[QStringLiteral("interaction/weather")].append(
            makeCard(QStringLiteral("天气"), weatherHost));
        tabCards[QStringLiteral("interaction/divination")].append(
            makeCard(QStringLiteral("抽签"), divinationHost));
    }

    // ════ Agent 联动：表达风格（台词模式）+ Agent 联动开关与自定义 Agent（M4-T22）════
    {
        // ---- 表达风格 ----
        QWidget *styleHost = formHost(this);
        auto *styleForm = new QFormLayout(styleHost);
        m_dialogueMode = new QComboBox(styleHost);
        m_dialogueMode->setObjectName(QStringLiteral("dialogueModeSelect"));
        m_dialogueMode->addItem(QStringLiteral("默认模式"), QStringLiteral("legacy"));
        m_dialogueMode->addItem(QStringLiteral("桌宠女仆模式"), QStringLiteral("whale_maid"));
        m_dialogueMode->addItem(QStringLiteral("自定义台词"), QStringLiteral("custom"));
        m_dialogueMode->setCurrentIndex(
            qMax(0, m_dialogueMode->findData(current.dialogueMode)));
        addSettingRow(
            styleForm, QStringLiteral("表达风格"),
            QStringLiteral("控制桌宠自言自语、候选内容和主动气泡的说话方式；同时覆盖 Agent 状态、"
                           "审批、提问、错误、模型访问失败等所有气泡。内置「默认模式」与「桌宠女仆模式」"
                           "不可编辑；选择「自定义台词」后，可粘贴下方 JSON 一键导入全部弹窗文案。"),
            m_dialogueMode);
        // 专属文案对象分层（M4-T61，旧版 dialogue_scope）：默认全局或某 Agent 专属。
        m_dialogueAgentKeys = {QStringLiteral("dsh"), QStringLiteral("claude"),
                               QStringLiteral("cursor"), QStringLiteral("opencode")};
        for (const agentlink::CustomAgent &agent :
             agentlink::customAgents(current.agentLink)) {
            if (!m_dialogueAgentKeys.contains(agent.key))
                m_dialogueAgentKeys.append(agent.key);
        }
        m_dialogueScope = new QComboBox(styleHost);
        m_dialogueScope->setObjectName(QStringLiteral("dialogueScopeSelect"));
        m_dialogueScope->addItem(QStringLiteral("默认（全局文案）"), QStringLiteral("global"));
        const QStringList agentLabels{QStringLiteral("DSH"), QStringLiteral("Claude Code"),
                                      QStringLiteral("Cursor"), QStringLiteral("OpenCode")};
        for (int i = 0; i < 4 && i < m_dialogueAgentKeys.size(); ++i)
            m_dialogueScope->addItem(agentLabels.at(i), m_dialogueAgentKeys.at(i));
        for (int i = 4; i < m_dialogueAgentKeys.size(); ++i)
            m_dialogueScope->addItem(m_dialogueAgentKeys.at(i), m_dialogueAgentKeys.at(i));
        const int lastScopeIndex = m_dialogueScope->findData(current.dialogueLastScope);
        if (lastScopeIndex >= 0) {
            m_dialogueScope->setCurrentIndex(lastScopeIndex);
            m_currentDialogueScope = current.dialogueLastScope;
        }
        m_dialogueScope->setEnabled(current.dialogueMode == QLatin1String("custom"));
        addSettingRow(
            styleForm, QStringLiteral("专属文案对象(仅在自定义模式生效)"),
            QStringLiteral("下方逐事件编辑针对的对象：默认（全局文案）或某 Agent 的专属文案。"
                           "留空的事件自动沿用全局（或默认模式）文案。"),
            m_dialogueScope);

        // 逐事件编辑的 JSON 源（测试与同步仍需要它；旧版界面不单独出这一行）
        m_dialoguePhrasesEdit = new QPlainTextEdit(styleHost);
        m_dialoguePhrasesEdit->setObjectName(QStringLiteral("dialoguePhrasesEdit"));
        m_dialoguePhrasesEdit->setMinimumHeight(130);
        m_dialoguePhrasesEdit->setPlaceholderText(QStringLiteral(
            "{ \"global\": { \"thinking\": [\"自定义：{name} 正在思考…\"] }, \"agents\": {} }"));
        m_dialoguePhrasesInitial =
            current.dialoguePhrases.isEmpty()
                ? QString()
                : QString::fromUtf8(
                      QJsonDocument(current.dialoguePhrases).toJson(QJsonDocument::Indented));
        m_dialoguePhrasesEdit->setPlainText(m_dialoguePhrasesInitial);
        m_dialogueLayers.insert(QStringLiteral("global"), m_dialoguePhrasesInitial);
        if (m_currentDialogueScope != QLatin1String("global")) {
            const QJsonObject agentLayer = current.dialoguePhrases
                                               .value(QStringLiteral("agents"))
                                               .toObject()
                                               .value(m_currentDialogueScope)
                                               .toObject();
            const QString agentJson = agentLayer.isEmpty()
                                          ? QStringLiteral("{}")
                                          : QString::fromUtf8(QJsonDocument(agentLayer)
                                                                 .toJson(QJsonDocument::Indented));
            m_dialogueLayers.insert(m_currentDialogueScope, agentJson);
            m_dialoguePhrasesEdit->setPlainText(agentJson);
        }
        m_dialoguePhrasesEdit->hide();
        connect(m_dialogueScope, &QComboBox::currentIndexChanged, this,
                &SettingsDialog::onDialogueScopeChanged);
        connect(m_dialogueMode, &QComboBox::currentIndexChanged, this, [this](int) {
            if (m_dialogueScope != nullptr)
                m_dialogueScope->setEnabled(m_dialogueMode->currentData().toString()
                                            == QLatin1String("custom"));
        });
        connect(m_dialoguePhrasesEdit, &QPlainTextEdit::textChanged, this,
                &SettingsDialog::reloadPhraseEditsFromJson);

        // 弹窗文案模板（JSON）导入导出（M4-T61，旧版 persona-phrases/v1）。
        auto *templateBox = new QWidget(styleHost);
        auto *templateBoxLayout = new QVBoxLayout(templateBox);
        templateBoxLayout->setContentsMargins(0, 0, 0, 0);
        templateBoxLayout->setSpacing(6);
        m_templateImportEdit = new QPlainTextEdit(templateBox);
        m_templateImportEdit->setObjectName(QStringLiteral("dialogueTemplateImportEdit"));
        m_templateImportEdit->setMinimumHeight(72);
        m_templateImportEdit->setMaximumHeight(150);
        m_templateImportEdit->setPlaceholderText(
            QStringLiteral("粘贴 persona-phrases/v1 JSON 模板到这里，然后点击「导入模板」"));
        templateBoxLayout->addWidget(m_templateImportEdit);
        auto *templateButtons = new QHBoxLayout();
        m_templateExportBtn = new QPushButton(QStringLiteral("一键复制模板"), templateBox);
        m_templateExportBtn->setObjectName(QStringLiteral("dialogueTemplateExportButton"));
        m_templateImportBtn = new QPushButton(QStringLiteral("导入模板"), templateBox);
        m_templateImportBtn->setObjectName(QStringLiteral("dialogueTemplateImportButton"));
        connect(m_templateExportBtn, &QPushButton::clicked, this,
                &SettingsDialog::onExportPersonaTemplate);
        connect(m_templateImportBtn, &QPushButton::clicked, this,
                &SettingsDialog::onImportPersonaTemplate);
        templateButtons->addWidget(m_templateExportBtn);
        templateButtons->addWidget(m_templateImportBtn);
        templateButtons->addStretch(1);
        templateBoxLayout->addLayout(templateButtons);
        addSettingRow(
            styleForm, QStringLiteral("弹窗文案模板（JSON）"),
            QStringLiteral("一键复制当前全部弹窗内容模板到剪贴板；把复制的 JSON 粘贴回「导入模板」"
                           "可一次覆盖所有「自定义台词」，也可以直接发给 AI 依角色卡改写。事件留空时"
                           "自动沿用默认模式文案；模板占位符会自动读取上游事件字段。"),
            templateBox, true);

        // ---- 逐事件文案（R42，旧版「自定义台词（逐事件文案）」默认折叠可折叠组）----
        // 每个事件一个文本框；与上面的自定义台词 JSON 同源同步，保留 JSON/模板导入导出能力。
        QWidget *phrasesHost = formHost(this);
        auto *phrasesLayout = new QVBoxLayout(phrasesHost);
        phrasesLayout->setContentsMargins(0, 0, 0, 0);
        m_phrasesToggle = new QToolButton(phrasesHost);
        m_phrasesToggle->setObjectName(QStringLiteral("dialoguePhrasesGroupToggle"));
        m_phrasesToggle->setCheckable(true);
        m_phrasesToggle->setChecked(false);
        m_phrasesToggle->setArrowType(Qt::RightArrow);
        m_phrasesToggle->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        m_phrasesToggle->setText(QStringLiteral("自定义台词（逐事件文案）"));
        m_phrasesToggle->setToolTip(QStringLiteral(
            "每个事件各说什么，逐条改；不改也能正常用。搜索命中时自动展开。"));
        phrasesLayout->addWidget(m_phrasesToggle);
        if (QLabel *phraseDesc =
                settingsguide::makeDescriptionLabel(QStringLiteral("自定义台词（逐事件文案）"), phrasesHost))
            phrasesLayout->addWidget(phraseDesc);
        m_phrasesBody = new QWidget(phrasesHost);
        auto *phrasesBodyLayout = new QVBoxLayout(m_phrasesBody);
        phrasesBodyLayout->setContentsMargins(0, 0, 0, 0);
        QWidget *phrasesFormHost = formHost(this);
        auto *phrasesForm = new QFormLayout(phrasesFormHost);
        for (const QString &key : persona::phraseKeys()) {
            auto *edit = new QPlainTextEdit(m_phrasesBody);
            edit->setObjectName(QStringLiteral("phraseEdit_") + key);
            edit->setMinimumHeight(48);
            edit->setMaximumHeight(120);
            const QString hint = personatemplate::dialogueParamsHint(key);
            edit->setPlaceholderText(
                hint.isEmpty()
                    ? QStringLiteral("留空使用基础模式台词；本事件无可替换参数")
                    : QStringLiteral("留空使用基础模式台词；本事件支持：") + hint);
            auto *row = new QWidget(m_phrasesBody);
            row->setObjectName(QStringLiteral("phraseRow_") + key);
            row->setToolTip(QStringLiteral("留空则使用基础模式台词。可用参数：")
                            + (hint.isEmpty() ? QStringLiteral("无") : hint));
            auto *rowLayout = new QVBoxLayout(row);
            rowLayout->setContentsMargins(0, 0, 0, 0);
            rowLayout->setSpacing(3);
            rowLayout->addWidget(new QLabel(persona::dialogueEventLabel(key), row));
            rowLayout->addWidget(edit);
            phrasesForm->addRow(row);
            m_phraseEdits.insert(key, edit);
            m_phraseRows.insert(key, row);
            connect(edit, &QPlainTextEdit::textChanged, this,
                    &SettingsDialog::syncJsonFromPhraseEdits);
        }
        phrasesBodyLayout->addWidget(makeCard(QStringLiteral("事件气泡文案"), phrasesFormHost));
        phrasesLayout->addWidget(m_phrasesBody);
        m_phrasesBody->setVisible(false);
        connect(m_phrasesToggle, &QToolButton::toggled, this, [this](bool open) {
            m_phrasesBody->setVisible(open);
            m_phrasesToggle->setArrowType(open ? Qt::DownArrow : Qt::RightArrow);
        });
        reloadPhraseEditsFromJson();

        // ---- Agent 联动 ----
        QWidget *linkHost = formHost(this);
        auto *linkForm = new QFormLayout(linkHost);
        m_agentDsh = new ToggleSwitch(QStringLiteral("启用 DSH 联动（监听旧版 DSH 桥接事件）"),
                                   linkHost);
        m_agentDsh->setObjectName(QStringLiteral("agentDshCheck"));
        m_agentDsh->setChecked(agentlink::agentLinkFlag(current.agentLink, QStringLiteral("dsh")));
        linkForm->addRow(m_agentDsh);
        m_pnpmBin = new QLineEdit(current.pnpmBin, linkHost);
        m_pnpmBin->setObjectName(QStringLiteral("pnpmBinEdit"));
        m_pnpmBin->setPlaceholderText(QStringLiteral("留空 = 自动发现（也可用 DSH_PNPM_BIN）"));
        linkForm->addRow(QStringLiteral("pnpm 入口（手动指定）"), m_pnpmBin);
        linkForm->addRow(makeHint(QStringLiteral(
            "开启 DSH 联动时弹窗授权后一键安装内置桥接插件到 ~/.dsh/profiles，"
            "关闭时自动卸载；找不到 pnpm 时可在此填写 pnpm.cmd / pnpm.exe / pnpm.cjs 的完整路径。")));
        linkForm->addRow(makeHint(QStringLiteral(
            "只读监听本地 JSONL 事件文件（不访问外网）：DSH 读取旧版桥接插件写的 "
            "%1/dsh*.jsonl；桌宠按事件切换状态并弹对应台词气泡（思考中 / 开始干活 / "
            "等待确认 / 出错 / 完成）。").arg(QDir::toNativeSeparators(
            agentlink::bridgeDirFor(userDataDir)))));
        m_agentClaude = new ToggleSwitch(
            QStringLiteral("启用 Claude Code 联动（开启时询问是否注入 ~/.claude/settings.json hooks）"),
            linkHost);
        m_agentClaude->setObjectName(QStringLiteral("agentClaudeCheck"));
        m_agentClaude->setChecked(agentlink::agentLinkFlag(current.agentLink, QStringLiteral("claude")));
        linkForm->addRow(m_agentClaude);
        m_agentCursor = new ToggleSwitch(
            QStringLiteral("启用 Cursor 联动（只读扫描 ~/.cursor/projects 下 24h 内的 agent-transcripts）"),
            linkHost);
        m_agentCursor->setObjectName(QStringLiteral("agentCursorCheck"));
        m_agentCursor->setChecked(agentlink::agentLinkFlag(current.agentLink, QStringLiteral("cursor")));
        linkForm->addRow(m_agentCursor);
        m_agentOpenCode = new ToggleSwitch(
            QStringLiteral("启用 OpenCode 联动（只读 ~/.local/share/opencode/opencode.db 事件表）"),
            linkHost);
        m_agentOpenCode->setObjectName(QStringLiteral("agentOpenCodeCheck"));
        m_agentOpenCode->setChecked(agentlink::agentLinkFlag(current.agentLink, QStringLiteral("opencode")));
        linkForm->addRow(m_agentOpenCode);
        linkForm->addRow(makeHint(QStringLiteral(
            "三个内置 Agent 均只读本地事件；统一事件通道为 %1/<agent>.jsonl。"
            "Claude Code 需授权注入官方 hooks（只删本桌宠标记的条目，用户自有 hooks 不碰）；"
            "Cursor 每 30s 发现新 transcript、不回放历史；OpenCode 按 rowid 增量并过滤子代理会话。")
            .arg(QDir::toNativeSeparators(
                agentlink::BuiltinAgentMonitors::eventsDirFor(userDataDir)))));

        QWidget *agentListHost = formHost(this);
        m_agentListHost = agentListHost;
        m_agentListLayout = new QVBoxLayout(agentListHost);
        m_agentListLayout->setContentsMargins(0, 0, 0, 0);
        m_agentListLayout->setSpacing(8);
        for (const agentlink::CustomAgent &agent : agentlink::customAgents(current.agentLink))
            addAgentRow(agent.key, agent.name, agent.path);
        auto *addAgentBtn = new QPushButton(QStringLiteral("添加自定义 Agent"), agentListHost);
        addAgentBtn->setObjectName(QStringLiteral("agentRowAdd"));
        addAgentBtn->setAutoDefault(false);
        addAgentBtn->setDefault(false);
        connect(addAgentBtn, &QPushButton::clicked, this, [this]() {
            addAgentRow(QString(), QString(), QString());
        });
        m_agentListLayout->addWidget(addAgentBtn);
        linkForm->addRow(makeHint(QStringLiteral(
            "自定义联动 Agent：只读监听你指定的事件文件（统一协议 JSONL，每行 "
            "{\"state\":\"working\"} 或 {\"event\":\"PreToolUse\",\"tool\":\"bash\"}）；"
            "key 为小写字母数字（如 gemini），最多 8 个。")));
        linkForm->addRow(agentListHost);
        // 旧版设置页只留联动模块卡；per-agent 开关与模块总开关不再单列（控件保留供保存/测试）。
        linkHost->hide();
        agentListHost->hide();

        if (auto *agentCard = featureFrames.value(QStringLiteral("agent_link")))
            tabCards[QStringLiteral("agent/main")].append(agentCard);
        tabCards[QStringLiteral("agent/main")].append(
            makeCard(QStringLiteral("文案风格与模板"), styleHost));
        tabCards[QStringLiteral("agent/main")].append(
            makeCard(QString(), phrasesHost));
    }

    // ════ 更新与关于 ════
    {
        // 在线更新（M4-T41，旧版 update_settings.UpdatePage 口径）：当前版本 / 状态 /
        // 检查更新 / 下载并安装 / 打开下载页 / 进度条 / 新版本说明。
        QWidget *updateHost = formHost(this);
        auto *updateLayout = new QVBoxLayout(updateHost);
        updateLayout->setContentsMargins(0, 0, 0, 0);
        updateLayout->setSpacing(8);
        updateLayout->addWidget(makeHint(QStringLiteral(
            "当前版本 v" PET_CPP_VERSION "。更新检查优先使用 GitHub API，连接失败时自动切换到 CDN 镜像。")));
        m_updateStatus = new QLabel(QStringLiteral("尚未检查更新"), updateHost);
        m_updateStatus->setObjectName(QStringLiteral("updateStatus"));
        m_updateStatus->setWordWrap(true);
        updateLayout->addWidget(m_updateStatus);

        auto *actionRow = new QWidget(updateHost);
        auto *actionLayout = new QHBoxLayout(actionRow);
        actionLayout->setContentsMargins(0, 0, 0, 0);
        actionLayout->setSpacing(8);
        m_updateCheck = new QPushButton(QStringLiteral("检查更新"), actionRow);
        m_updateCheck->setObjectName(QStringLiteral("checkUpdateButton"));
        m_updateInstall = new QPushButton(QStringLiteral("下载并安装"), actionRow);
        m_updateInstall->setObjectName(QStringLiteral("installUpdateButton"));
        m_updateInstall->setEnabled(false);
        m_updatePage = new QPushButton(QStringLiteral("打开下载页"), actionRow);
        m_updatePage->setObjectName(QStringLiteral("manualUpdateButton"));
        m_updatePage->setEnabled(false);
        actionLayout->addWidget(m_updateCheck);
        actionLayout->addWidget(m_updateInstall);
        actionLayout->addWidget(m_updatePage);
        actionLayout->addStretch(1);
        updateLayout->addWidget(actionRow);

        m_updateProgress = new QProgressBar(updateHost);
        m_updateProgress->setObjectName(QStringLiteral("updateProgress"));
        m_updateProgress->setRange(0, 100);
        m_updateProgress->setValue(0);
        m_updateProgress->setTextVisible(true);
        m_updateProgress->hide();
        updateLayout->addWidget(m_updateProgress);

        auto *notesTitle = new QLabel(QStringLiteral("新版本说明"), updateHost);
        notesTitle->setObjectName(QStringLiteral("updateNotesTitle"));
        updateLayout->addWidget(notesTitle);
        m_updateNotes = new QLabel(QStringLiteral("检查到新版本后，这里会显示版本说明。"), updateHost);
        m_updateNotes->setObjectName(QStringLiteral("updateNotes"));
        m_updateNotes->setWordWrap(true);
        m_updateNotes->setTextInteractionFlags(Qt::TextSelectableByMouse |
                                               Qt::TextSelectableByKeyboard);
        updateLayout->addWidget(m_updateNotes);

        connect(m_updateCheck, &QPushButton::clicked, this, [this]() {
            if (m_updateBusy)
                return;
            m_updateBusy = true;
            m_updateDownloading = false;
            m_updateCheck->setEnabled(false);
            m_updateInstall->setEnabled(false);
            m_updateStatus->setText(QStringLiteral("正在检查更新…"));
            emit updateCheckRequested();
        });
        connect(m_updateInstall, &QPushButton::clicked, this, [this]() {
            if (m_updateBusy || !m_updateCanInstall)
                return;
            emit updateInstallRequested();
        });
        connect(m_updatePage, &QPushButton::clicked, this,
                &SettingsDialog::updateOpenDownloadPageRequested);

        QWidget *aboutHost = formHost(this);
        auto *aboutForm = new QFormLayout(aboutHost);
        auto *versionLabel = new QLabel(QStringLiteral("C++ 桌宠 v" PET_CPP_VERSION), aboutHost);
        aboutForm->addRow(QStringLiteral("当前版本"), versionLabel);
        auto *updateHint = makeHint(QStringLiteral(
            "手动「检查更新」在托盘菜单与右键「工具与帮助」里；"
            "启动后自动检查可在「常规」页打开。"));
        aboutForm->addRow(updateHint);
        auto *githubBtn = new QPushButton(QStringLiteral("GitHub 项目页"), aboutHost);
        connect(githubBtn, &QPushButton::clicked, this, []() {
            QDesktopServices::openUrl(QUrl(QStringLiteral("https://github.com/PangBai-x/dsh-pet-desktop-cpp")));
        });
        aboutForm->addRow(githubBtn);

        // 作者账号（M4-T83，旧版 settings_about.build_author_section）：挂在「更新」页底部的
        // 只读分区——不写配置、不参与重置写回。
        auto *authorHost = new QWidget(this);
        auto *authorLayout = new QVBoxLayout(authorHost);
        authorLayout->setContentsMargins(0, 0, 0, 0);
        authorLayout->setSpacing(6);
        int authorIndex = 0;
        for (const authors::Account &account : authors::accounts())
            authorLayout->addWidget(buildAuthorRow(account, authorIndex++, authorHost));
        tabCards[QStringLiteral("update/main")].append(
            makeCard(QStringLiteral("在线更新"), updateHost));
        tabCards[QStringLiteral("update/main")].append(
            makeCard(QStringLiteral("关于桌宠"), aboutHost));
        tabCards[QStringLiteral("update/main")].append(
            makeCard(QStringLiteral("作者账号"), authorHost));
    }

    // ════ 角色与素材：已安装角色包 + 在线清单分件下载安装（M4-T46）════
    {
        auto *packs = new PacksPanel(
            m_userDataDir, current.character, QStringLiteral(PET_CPP_VERSION), {}, this);
        packs->setAssetsDir(m_assetsDir);
        {
            // 卡片标题里的角色显示名：用户别名 > 素材 manifest name（空 = 退回包自带 name）。
            const QHash<QString, QString> aliases = current.characterAliases;
            const QString assetsDir = m_assetsDir;
            const QString userDataDir = m_userDataDir;
            packs->setDisplayNameResolver([aliases, assetsDir, userDataDir](const QString &cid) {
                const QString canon = packreg::canonicalCharacterId(cid);
                const QString alias = aliases.value(canon).trimmed();
                if (!alias.isEmpty())
                    return alias;
                for (const QString &root : {userDataDir, assetsDir}) {
                    if (root.isEmpty())
                        continue;
                    const QDir base(
                        QDir(root).filePath(QStringLiteral("characters/%1").arg(canon)));
                    for (const QString &rel :
                         {QStringLiteral("videos/manifest.json"), QStringLiteral("manifest.json")}) {
                        QFile manifest(base.filePath(rel));
                        if (!manifest.open(QIODevice::ReadOnly))
                            continue;
                        const QJsonDocument doc = QJsonDocument::fromJson(manifest.readAll());
                        if (!doc.isObject())
                            continue;
                        const QString name =
                            doc.object().value(QStringLiteral("name")).toString().trimmed();
                        if (!name.isEmpty())
                            return name;
                    }
                }
                return QString();
            });
        }
        m_packsPanel = packs;
        connect(packs, &PacksPanel::packsChanged, this, [this]() {
            // 装/激活后角色 id 目录可能新增，同步「角色」下拉（保留当前选中）。
            const QString selected = m_character != nullptr
                                         ? m_character->currentData().toString()
                                         : QString();
            if (m_character != nullptr) {
                m_character->clear();
                collectCharacters(m_assetsDir, selected);
            }
            emit packsChanged();
        });
        tabCards[QStringLiteral("pet/packs")].append(makeCard(QString(), packs));
    }

    // ---- 按旧版九域装配页面（顺序与页签名同旧版侧栏）----
    {
        auto tabsOf = [&tabCards](const QList<QPair<QString, QString>> &order) {
            QList<QPair<QString, QList<QWidget *>>> out;
            for (const auto &entry : order) {
                const QList<QWidget *> cards = tabCards.value(entry.first);
                if (!cards.isEmpty())
                    out.append({entry.second, cards});
            }
            return out;
        };
        auto appendPage = [this, &tabsOf](const QString &title, bool withTabs,
                                         const QList<QPair<QString, QString>> &order) {
            const auto tabs = tabsOf(order);
            if (tabs.isEmpty())
                return;
            QList<QWidget *> flat;
            for (const auto &tab : tabs) {
                for (QWidget *w : tab.second)
                    flat.append(w);
            }
            if (withTabs && tabs.size() > 1)
                m_pages->addWidget(makeTabsPage(title, tabs));
            else
                m_pages->addWidget(makePage(title, flat));
        };
        appendPage(QStringLiteral("常规"), true, {
            {QStringLiteral("general/startup"), QStringLiteral("启动")},
            {QStringLiteral("general/window"), QStringLiteral("窗口与系统")},
            {QStringLiteral("general/capture"), QStringLiteral("直播捕获")},
        });
        appendPage(QStringLiteral("桌宠"), true, {
            {QStringLiteral("pet/display"), QStringLiteral("显示")},
            {QStringLiteral("pet/motion"), QStringLiteral("动作与碰撞")},
            {QStringLiteral("pet/packs"), QStringLiteral("角色与素材")},
        });
        appendPage(QStringLiteral("互动"), true, {
            {QStringLiteral("interaction/click"), QStringLiteral("点击与音效")},
            {QStringLiteral("interaction/position"), QStringLiteral("定位")},
            {QStringLiteral("interaction/self_talk"), QStringLiteral("自言自语")},
            {QStringLiteral("interaction/weather"), QStringLiteral("天气")},
            {QStringLiteral("interaction/divination"), QStringLiteral("趣味")},
            {QStringLiteral("interaction/hotkeys"), QStringLiteral("快捷键")},
        });
        appendPage(QStringLiteral("菜单"), true, {
            {QStringLiteral("menu/layout"), QStringLiteral("菜单编排")},
            {QStringLiteral("menu/appearance"), QStringLiteral("外观")},
        });
        appendPage(QStringLiteral("功能"), true, {
            {QStringLiteral("features/todo"), QStringLiteral("待办提醒")},
            {QStringLiteral("features/look_screen"), QStringLiteral("看看屏幕")},
            {QStringLiteral("features/file_interpret"), QStringLiteral("文件识别")},
            {QStringLiteral("features/translate"), QStringLiteral("截图翻译")},
            {QStringLiteral("features/chime"), QStringLiteral("语音报时")},
            {QStringLiteral("features/festival"), QStringLiteral("节日提醒")},
        });
        appendPage(QStringLiteral("DSH 连接"), true, {
            {QStringLiteral("dsh/connection"), QStringLiteral("连接")},
            {QStringLiteral("dsh/notify"), QStringLiteral("通知与朗读")},
            {QStringLiteral("dsh/window"), QStringLiteral("对话窗口")},
            {QStringLiteral("dsh/live"), QStringLiteral("直播弹幕")},
        });
        appendPage(QStringLiteral("Agent 联动"), false,
                   {{QStringLiteral("agent/main"), QString()}});
        appendPage(QStringLiteral("TTS"), false, {{QStringLiteral("tts/main"), QString()}});
        appendPage(QStringLiteral("更新"), false, {{QStringLiteral("update/main"), QString()}});
    }

    // ---- 侧栏切换分页 + 搜索 ----
    connect(m_sidebar, &QListWidget::currentRowChanged, m_pages,
            &QStackedWidget::setCurrentIndex);
    m_sidebar->setCurrentRow(0);
    m_pages->setCurrentIndex(0);
    // 「已修改」标记要先于搜索索引建好：标记行自身不进索引（见 rebuildSearchIndex）。
    installDefaultMarks();
    rebuildSearchIndex();
    connect(m_searchEdit, &QLineEdit::textChanged, this, &SettingsDialog::onSearchChanged);
    auto *findShortcut = new QShortcut(QKeySequence::Find, this);
    connect(findShortcut, &QShortcut::activated, this, [this]() {
        m_searchEdit->setFocus();
        m_searchEdit->selectAll();
    });
    m_searchEdit->installEventFilter(this);
    connect(m_searchEdit, &QLineEdit::returnPressed, this, [this]() { jumpToSearchMatch(1); });

#ifdef Q_OS_WIN
    applySettingsNativeCaption(this, palette);
#endif
}

namespace {

QString translationProviderLabel(const QString &type) {
    if (type == QLatin1String("baidu"))
        return QStringLiteral("百度通用文本翻译");
    if (type == QLatin1String("baidu_llm"))
        return QStringLiteral("百度大模型文本翻译");
    return QStringLiteral("阿里云机器翻译通用版");
}

QString translationCredFieldName(const QString &type) {
    return type == QLatin1String("aliyun") ? QStringLiteral("access_key_id")
                                           : QStringLiteral("appid");
}

}  // namespace

int SettingsDialog::translationCardIndex(const QString &id) const {
    for (int i = 0; i < m_translationCards.size(); ++i) {
        if (m_translationCards.at(i).id == id)
            return i;
    }
    return -1;
}

void SettingsDialog::syncTranslationFromWidgets() {
    for (TranslationCard &card : m_translationCards) {
        if (card.credEdit != nullptr)
            card.cred = card.credEdit->text();
        if (card.secretEdit != nullptr)
            card.secret = card.secretEdit->text();
    }
}

void SettingsDialog::rebuildTranslationCards() {
    if (m_translationListHost == nullptr || m_translationListLayout == nullptr)
        return;
    // 清掉旧卡片控件（模型数据已在 syncTranslationFromWidgets 里收口）。
    while (QLayoutItem *item = m_translationListLayout->takeAt(0)) {
        if (item->widget() != nullptr)
            item->widget()->deleteLater();
        delete item;
    }
    for (TranslationCard &card : m_translationCards) {
        card.frame = nullptr;
        card.credEdit = nullptr;
        card.secretEdit = nullptr;
        card.reveal = nullptr;
        card.up = nullptr;
        card.down = nullptr;
        card.remove = nullptr;
    }
    for (int i = 0; i < m_translationCards.size(); ++i) {
        TranslationCard &card = m_translationCards[i];
        const QString fieldName = translationCredFieldName(card.type);
        auto *frame = new QFrame(m_translationListHost);
        frame->setObjectName(QStringLiteral("translationCard"));
        auto *v = new QVBoxLayout(frame);
        v->setContentsMargins(12, 10, 12, 10);
        v->setSpacing(6);

        auto *titleRow = new QHBoxLayout();
        titleRow->setSpacing(6);
        auto *title = new QLabel(
            QStringLiteral("供应商 %1 · %2").arg(i + 1).arg(translationProviderLabel(card.type)),
            frame);
        title->setObjectName(QStringLiteral("sectionTitle"));
        titleRow->addWidget(title);
        titleRow->addStretch(1);
        auto *up = new QPushButton(QStringLiteral("上移"), frame);
        auto *down = new QPushButton(QStringLiteral("下移"), frame);
        auto *remove = new QPushButton(QStringLiteral("移除"), frame);
        for (QPushButton *button : {up, down, remove}) {
            button->setAutoDefault(false);
            button->setDefault(false);
            titleRow->addWidget(button);
        }
        up->setEnabled(i > 0);
        down->setEnabled(i < m_translationCards.size() - 1);
        const QString id = card.id;
        connect(up, &QPushButton::clicked, this, [this, id]() { moveTranslationProvider(id, -1); });
        connect(down, &QPushButton::clicked, this, [this, id]() { moveTranslationProvider(id, +1); });
        connect(remove, &QPushButton::clicked, this, [this, id]() { removeTranslationProvider(id); });
        v->addLayout(titleRow);
        // M4-T88：供应商小卡的组描述（标题带编号，走「供应商 」前缀兜底那句）
        if (QLabel *desc = settingsguide::makeDescriptionLabel(title->text(), frame))
            v->addWidget(desc);

        auto *orderHint = new QLabel(frame);
        orderHint->setObjectName(QStringLiteral("settingHint"));
        orderHint->setWordWrap(true);
        orderHint->setText(i == m_translationCards.size() - 1
                               ? QStringLiteral("当前第 %1 优先（最后一家）；前面都失败才用它。").arg(i + 1)
                               : QStringLiteral("当前第 %1 优先；失败才换下一家。").arg(i + 1));
        v->addWidget(orderHint);

        auto *credRow = new QHBoxLayout();
        credRow->setSpacing(8);
        auto *credLabel = new QLabel(fieldName, frame);
        credLabel->setMinimumWidth(96);
        auto *credEdit = new QLineEdit(frame);
        credEdit->setObjectName(
            QStringLiteral("translationCredEdit_%1_%2").arg(card.type).arg(i));
        credEdit->setPlaceholderText(fieldName);
        credEdit->setText(card.cred);
        credRow->addWidget(credLabel);
        credRow->addWidget(credEdit, 1);
        v->addLayout(credRow);

        auto *secretRow = new QHBoxLayout();
        secretRow->setSpacing(8);
        auto *secretLabel = new QLabel(QStringLiteral("key"), frame);
        secretLabel->setMinimumWidth(96);
        auto *secretEdit = new QLineEdit(frame);
        secretEdit->setEchoMode(QLineEdit::Password);
        secretEdit->setPlaceholderText(QStringLiteral("key"));
        secretEdit->setText(card.secret);
        auto *reveal = new QPushButton(QStringLiteral("显示"), frame);
        reveal->setAutoDefault(false);
        reveal->setDefault(false);
        reveal->setCheckable(true);
        connect(reveal, &QPushButton::toggled, this, [secretEdit, reveal](bool shown) {
            secretEdit->setEchoMode(shown ? QLineEdit::Normal : QLineEdit::Password);
            reveal->setText(shown ? QStringLiteral("隐藏") : QStringLiteral("显示"));
        });
        secretRow->addWidget(secretLabel);
        secretRow->addWidget(secretEdit, 1);
        secretRow->addWidget(reveal);
        v->addLayout(secretRow);

        auto *secretHint = new QLabel(frame);
        secretHint->setObjectName(QStringLiteral("settingHint"));
        secretHint->setWordWrap(true);
        if (!card.secret.trimmed().isEmpty()
            && !secret::secretPersisted(secret::secretRefFor(card.id))) {
            secretHint->setText(QStringLiteral("仅在本次运行有效（系统钥匙串不可用）。"));
        }
        secretHint->setVisible(!secretHint->text().isEmpty());
        v->addWidget(secretHint);

        card.frame = frame;
        card.title = title;
        card.orderHint = orderHint;
        card.secretHint = secretHint;
        card.credEdit = credEdit;
        card.secretEdit = secretEdit;
        card.reveal = reveal;
        card.up = up;
        card.down = down;
        card.remove = remove;
        m_translationListLayout->addWidget(frame);
    }
    if (m_translationEmptyHint != nullptr)
        m_translationEmptyHint->setVisible(m_translationCards.isEmpty());
}

void SettingsDialog::addTranslationProvider(const QString &type) {
    if (type != QLatin1String("baidu") && type != QLatin1String("baidu_llm")
        && type != QLatin1String("aliyun"))
        return;
    syncTranslationFromWidgets();
    // 新实例稳定 id：baidu → baidu-2 → baidu-3…（已移除但还没保存的 id 也算占用，
    // 否则「移除再加回同一家」会复用 id、保存时把刚填的密钥清掉——旧版同坑）。
    QSet<QString> taken;
    for (const TranslationCard &card : m_translationCards)
        taken.insert(card.id);
    for (const QString &removed : m_removedTranslationIds)
        taken.insert(removed);
    QString id = type;
    int index = 2;
    while (taken.contains(id)) {
        id = QStringLiteral("%1-%2").arg(type).arg(index);
        ++index;
    }
    TranslationCard card;
    card.id = id;
    card.type = type;
    m_translationCards.append(card);
    rebuildTranslationCards();
}

void SettingsDialog::removeTranslationProvider(const QString &id) {
    const int index = translationCardIndex(id);
    if (index < 0)
        return;
    syncTranslationFromWidgets();
    m_translationCards.removeAt(index);
    if (!m_removedTranslationIds.contains(id))
        m_removedTranslationIds.append(id);
    rebuildTranslationCards();
}

void SettingsDialog::moveTranslationProvider(const QString &id, int step) {
    const int index = translationCardIndex(id);
    if (index < 0)
        return;
    const int target = index + step;
    if (target < 0 || target >= m_translationCards.size())
        return;
    syncTranslationFromWidgets();
    m_translationCards.swapItemsAt(index, target);
    rebuildTranslationCards();
}

void SettingsDialog::addAgentRow(const QString &key, const QString &name, const QString &path) {
    if (m_agentListLayout == nullptr || m_agentRows.size() >= 8)
        return;
    auto *row = new QWidget(m_agentListHost);
    auto *layout = new QHBoxLayout(row);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(6);
    auto *keyEdit = new QLineEdit(key, row);
    keyEdit->setObjectName(QStringLiteral("agentRowKey"));
    keyEdit->setPlaceholderText(QStringLiteral("key（如 gemini）"));
    keyEdit->setMaximumWidth(110);
    auto *nameEdit = new QLineEdit(name, row);
    nameEdit->setObjectName(QStringLiteral("agentRowName"));
    nameEdit->setPlaceholderText(QStringLiteral("显示名"));
    nameEdit->setMaximumWidth(140);
    auto *pathEdit = new QLineEdit(path, row);
    pathEdit->setObjectName(QStringLiteral("agentRowPath"));
    pathEdit->setPlaceholderText(QStringLiteral("事件文件路径（JSONL）"));
    auto *pickBtn = new QPushButton(QStringLiteral("选文件…"), row);
    pickBtn->setAutoDefault(false);
    pickBtn->setDefault(false);
    auto *removeBtn = new QPushButton(QStringLiteral("移除"), row);
    removeBtn->setAutoDefault(false);
    removeBtn->setDefault(false);
    layout->addWidget(keyEdit);
    layout->addWidget(nameEdit);
    layout->addWidget(pathEdit, 1);
    layout->addWidget(pickBtn);
    layout->addWidget(removeBtn);
    connect(pickBtn, &QPushButton::clicked, this, [this, pathEdit]() {
        const QString picked = QFileDialog::getOpenFileName(
            this, QStringLiteral("选择自定义 Agent 事件文件"), m_userDataDir,
            QStringLiteral("JSONL 事件文件 (*.jsonl);;所有文件 (*)"));
        if (!picked.isEmpty())
            pathEdit->setText(picked);
    });
    connect(removeBtn, &QPushButton::clicked, this, [this, row]() {
        for (int i = 0; i < m_agentRows.size(); ++i) {
            if (m_agentRows.at(i).row == row) {
                m_agentRows.removeAt(i);
                break;
            }
        }
        row->deleteLater();
    });
    AgentRow entry;
    entry.row = row;
    entry.key = keyEdit;
    entry.name = nameEdit;
    entry.path = pathEdit;
    m_agentRows.append(entry);
    // 插在「添加自定义 Agent」按钮前面
    m_agentListLayout->insertWidget(m_agentListLayout->count() - 1, row);
}

void SettingsDialog::collectCharacters(const QString &assetsDir, const QString &currentId) {
    // 内置素材库在前（同 id 内置优先）；用户导入的角色包根（M4-T10-7）；旧版数据目录
    // 已装的角色 / 角色包（M4-T93，只读发现，带 [旧版] 标记）。
    struct Root {
        QString path;
        QString tag;
    };
    QList<Root> roots;
    if (!assetsDir.isEmpty())
        roots.append({QDir(assetsDir).filePath(QStringLiteral("characters")), QString()});
    if (!m_userDataDir.isEmpty())
        roots.append({QDir(m_userDataDir).filePath(QStringLiteral("characters")),
                      assetsDir.isEmpty() ? QString() : QStringLiteral("[导入]")});
    QSet<QString> seen;
    for (const Root &root : roots) {
        const QDir charsDir(root.path);
        const QFileInfoList dirs =
            charsDir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
        for (const QFileInfo &dirInfo : dirs) {
            const QString id = CharacterLibrary::canonicalId(dirInfo.fileName());
            if (id.isEmpty() || seen.contains(id))
                continue;
            if (!charroots::isUsableCharacterDir(dirInfo.absoluteFilePath()))
                continue;
            seen.insert(id);
            // B10：与托盘/右键同一口径——用户别名 > manifest name > 角色 id
            const QString fallback = CharacterLibrary::manifestDisplayName(
                m_assetsDir, m_userDataDir, id);
            const QString display = charalias::displayName(
                id, fallback.isEmpty() ? id : fallback, m_base.characterAliases);
            m_character->addItem(QStringLiteral("%1（%2）%3").arg(display, id, root.tag), id);
        }
    }
    const QString canonical = CharacterLibrary::canonicalId(currentId);
    int index = m_character->findData(canonical);
    if (index < 0) {
        m_character->addItem(canonical, canonical);
        index = m_character->count() - 1;
    }
    m_character->setCurrentIndex(index);
}

clicksound::ClickSoundPack SettingsDialog::clickSoundPackFromUi() const {
    clicksound::ClickSoundPack pack;
    const QString mode = m_clickSoundPackMode != nullptr
                             ? m_clickSoundPackMode->currentData().toString()
                             : QStringLiteral("builtin:default");
    if (mode.startsWith(QStringLiteral("builtin:"))) {
        pack.kind = QStringLiteral("builtin");
        pack.id = mode.mid(8);
    } else {
        pack.kind = mode;
        pack.id = QStringLiteral("custom");
        pack.path = m_clickSoundPackPath != nullptr ? m_clickSoundPackPath->text() : QString();
    }
    return clicksound::cleanPack(pack);
}

Config SettingsDialog::festivalPreviewConfig() const {
    Config cfg = m_base;
    cfg.festivalReminderEnabled = m_festivalEnabled->isChecked();
    cfg.festivalReminderCn = m_festivalCn->isChecked();
    cfg.festivalReminderSolarTerms = m_festivalSolarTerms->isChecked();
    cfg.festivalReminderWest = m_festivalWest->isChecked();
    cfg.festivalReminderMode = cleanFestivalMode(m_festivalMode->currentData().toString());
    cfg.festivalReminderCount =
        qBound(kFestivalMinCount, m_festivalCount->value(), kFestivalMaxCount);
    cfg.festivalReminderTimes = m_festivalTimes->text().trimmed();
    cfg.festivalReminderShowQuote = m_festivalShowQuote->isChecked();
    cfg.festivalReminderSpeak = m_festivalSpeak->isChecked();
    cfg.festivalReminderAnimation = m_festivalAnimation->isChecked();
    cfg.festivalBirthday = cleanFestivalBirthday(m_festivalBirthday->text());
    cfg.festivalCustomQuotesCn = m_festivalCustomCn->toPlainText();
    cfg.festivalCustomQuotesWest = m_festivalCustomWest->toPlainText();
    // 报时「立即试听」共用同一界面副本（M4-T47）。
    if (m_chimeVolume != nullptr)
        cfg.chimeVolume = m_chimeVolume->value();
    if (m_chimeCustomZh != nullptr)
        cfg.chimeCustomQuotesZh = m_chimeCustomZh->toPlainText();
    if (m_chimeCustomEn != nullptr)
        cfg.chimeCustomQuotesEn = m_chimeCustomEn->toPlainText();
    if (m_chimeShowBubble != nullptr)
        cfg.chimeShowBubble = m_chimeShowBubble->isChecked();
    if (m_chimeShowQuote != nullptr)
        cfg.chimeShowQuote = m_chimeShowQuote->isChecked();
    if (m_chimeCustomTimes != nullptr)
        cfg.chimeCustomTimes = m_chimeCustomTimes->text().trimmed();
    if (m_chimeEdgeVoice != nullptr)
        cfg.edgeTtsVoice = EdgeTts::normalizeVoice(m_chimeEdgeVoice->currentData().toString());
    if (m_chimeEdgeRate != nullptr)
        cfg.edgeTtsRate = m_chimeEdgeRate->value();
    if (m_chimeEdgePitch != nullptr)
        cfg.edgeTtsPitch = m_chimeEdgePitch->value();
    return cfg;
}

void SettingsDialog::syncDshBridgeCheck(bool on) {
    if (m_agentDsh == nullptr)
        return;
    m_agentDsh->blockSignals(true);
    m_agentDsh->setChecked(on);
    m_agentDsh->blockSignals(false);
}

QJsonObject SettingsDialog::mergedDialoguePhrases(QString *error) const {
    QHash<QString, QString> layers = m_dialogueLayers;
    if (m_dialoguePhrasesEdit != nullptr)
        layers.insert(m_currentDialogueScope, m_dialoguePhrasesEdit->toPlainText());
    const QString globalText = layers.value(QStringLiteral("global")).trimmed();
    QJsonObject result;
    if (!globalText.isEmpty()) {
        QJsonParseError err{};
        const QJsonDocument doc = QJsonDocument::fromJson(globalText.toUtf8(), &err);
        if (err.error != QJsonParseError::NoError || !doc.isObject()) {
            if (error != nullptr)
                *error = QStringLiteral("自定义台词不是有效的 JSON 对象：\n%1")
                             .arg(err.errorString());
            return {};
        }
        result = persona::normalizeDialoguePhrases(doc.object());
    }
    QJsonObject agents = result.value(QStringLiteral("agents")).toObject();
    for (auto it = layers.constBegin(); it != layers.constEnd(); ++it) {
        if (it.key() == QLatin1String("global"))
            continue;
        const QString text = it.value().trimmed();
        if (text.isEmpty() || text == QLatin1String("{}"))
            continue;
        QJsonParseError err{};
        const QJsonDocument doc = QJsonDocument::fromJson(text.toUtf8(), &err);
        if (err.error != QJsonParseError::NoError || !doc.isObject()) {
            if (error != nullptr)
                *error = QStringLiteral("Agent「%1」的专属台词不是有效的 JSON 对象")
                             .arg(it.key());
            return {};
        }
        agents.insert(it.key(), persona::normalizeDialoguePhrases(doc.object()));
    }
    const bool alreadyLayered = result.contains(QStringLiteral("global"))
                                || result.contains(QStringLiteral("agents"));
    QJsonObject layered;
    layered.insert(QStringLiteral("global"),
                   alreadyLayered ? result.value(QStringLiteral("global")).toObject() : result);
    layered.insert(QStringLiteral("agents"), agents);
    persona::migrateDialoguePhrases(layered);
    return layered;
}

void SettingsDialog::reloadPhraseEditsFromJson() {
    if (m_phraseEdits.isEmpty() || m_dialoguePhrasesEdit == nullptr)
        return;
    m_syncingPhraseEdits = true;
    const QJsonDocument doc =
        QJsonDocument::fromJson(m_dialoguePhrasesEdit->toPlainText().trimmed().toUtf8());
    QJsonObject obj = doc.isObject() ? doc.object() : QJsonObject();
    const bool globalScope = m_currentDialogueScope == QLatin1String("global");
    if (globalScope && obj.contains(QStringLiteral("global")))
        obj = obj.value(QStringLiteral("global")).toObject();
    const QSet<QString> publicEvents = persona::publicDialogueEvents();
    for (auto it = m_phraseEdits.constBegin(); it != m_phraseEdits.constEnd(); ++it) {
        const QJsonValue value = obj.value(it.key());
        QStringList lines;
        if (value.isArray()) {
            for (const QJsonValue &item : value.toArray()) {
                if (item.isString() && !item.toString().trimmed().isEmpty())
                    lines.append(item.toString().trimmed());
            }
        } else if (value.isString() && !value.toString().trimmed().isEmpty()) {
            lines.append(value.toString().trimmed());
        }
        it.value()->setPlainText(lines.join(QLatin1Char('\n')));
        if (QWidget *row = m_phraseRows.value(it.key(), nullptr))
            row->setVisible(globalScope || !publicEvents.contains(it.key()));
    }
    m_syncingPhraseEdits = false;
}

void SettingsDialog::syncJsonFromPhraseEdits() {
    if (m_syncingPhraseEdits || m_phraseEdits.isEmpty() || m_dialoguePhrasesEdit == nullptr)
        return;
    m_syncingPhraseEdits = true;
    const QJsonDocument doc =
        QJsonDocument::fromJson(m_dialoguePhrasesEdit->toPlainText().trimmed().toUtf8());
    QJsonObject root = doc.isObject() ? doc.object() : QJsonObject();
    const bool globalScope = m_currentDialogueScope == QLatin1String("global");
    const bool layered = globalScope && root.contains(QStringLiteral("global"));
    QJsonObject target = layered ? root.value(QStringLiteral("global")).toObject() : root;
    for (auto it = m_phraseEdits.constBegin(); it != m_phraseEdits.constEnd(); ++it) {
        QStringList cleaned;
        for (const QString &raw : it.value()->toPlainText().split(QLatin1Char('\n'))) {
            const QString line = raw.trimmed().left(240);
            if (!line.isEmpty())
                cleaned.append(line);
            if (cleaned.size() >= 8)
                break;
        }
        if (cleaned.isEmpty())
            target.remove(it.key());
        else
            target.insert(it.key(), QJsonArray::fromStringList(cleaned));
    }
    if (layered) {
        root.insert(QStringLiteral("global"), target);
        if (!root.contains(QStringLiteral("agents")))
            root.insert(QStringLiteral("agents"), QJsonObject());
    } else {
        root = target;
    }
    const QString json = QString::fromUtf8(QJsonDocument(root).toJson(QJsonDocument::Indented));
    m_dialoguePhrasesEdit->setPlainText(json);
    m_dialogueLayers.insert(m_currentDialogueScope, json);
    m_syncingPhraseEdits = false;
}

void SettingsDialog::onDialogueScopeChanged() {
    if (m_dialogueScope == nullptr || m_dialoguePhrasesEdit == nullptr)
        return;
    m_dialogueLayers.insert(m_currentDialogueScope, m_dialoguePhrasesEdit->toPlainText());
    m_currentDialogueScope = m_dialogueScope->currentData().toString();
    m_dialoguePhrasesEdit->setPlainText(
        m_dialogueLayers.value(m_currentDialogueScope,
                               m_currentDialogueScope == QLatin1String("global")
                                   ? QString()
                                   : QStringLiteral("{}")));
    m_dialoguePhrasesEdit->setPlaceholderText(
        m_currentDialogueScope == QLatin1String("global")
            ? QStringLiteral("{ \"global\": { \"thinking\": [\"...\"] }, \"agents\": {} }")
            : QStringLiteral("{ \"thinking\": [\"专属 %1 的台词…\"] }")
                  .arg(m_currentDialogueScope));
    reloadPhraseEditsFromJson();
}

void SettingsDialog::onExportPersonaTemplate() {
    const QJsonObject doc = personatemplate::buildTemplate(
        QJsonObject(), m_dialogueMode->currentData().toString(), m_dialogueAgentKeys);
    QApplication::clipboard()->setText(
        QString::fromUtf8(QJsonDocument(doc).toJson(QJsonDocument::Indented))
        + QStringLiteral("\n"));
    QMessageBox::information(
        this, QStringLiteral("导出成功"),
        QStringLiteral("模板已复制到剪贴板（%1）：可直接粘贴给 AI 依角色卡改写，"
                       "或粘贴回「导入模板」一键导回。")
            .arg(QString::fromLatin1(personatemplate::kVersion)));
}

void SettingsDialog::onImportPersonaTemplate() {
    if (m_templateImportEdit == nullptr)
        return;
    const personatemplate::ImportResult parsed =
        personatemplate::parseTemplate(m_templateImportEdit->toPlainText());
    if (!parsed.ok) {
        QMessageBox::warning(this, QStringLiteral("导入失败"), parsed.error);
        return;
    }
    const QJsonObject merged = parsed.phrases;
    const QJsonObject globalLayer =
        merged.contains(QStringLiteral("global"))
            ? merged.value(QStringLiteral("global")).toObject()
            : merged;
    m_dialogueLayers.insert(
        QStringLiteral("global"),
        QString::fromUtf8(QJsonDocument(globalLayer).toJson(QJsonDocument::Indented)));
    const QJsonObject agents = merged.value(QStringLiteral("agents")).toObject();
    for (auto it = agents.constBegin(); it != agents.constEnd(); ++it) {
        m_dialogueLayers.insert(
            it.key(),
            QString::fromUtf8(QJsonDocument(it.value().toObject()).toJson(QJsonDocument::Indented)));
    }
    if (m_dialogueMode != nullptr) {
        const int modeIndex = m_dialogueMode->findData(QStringLiteral("custom"));
        if (modeIndex >= 0)
            m_dialogueMode->setCurrentIndex(modeIndex);
    }
    if (m_dialoguePhrasesEdit != nullptr)
        m_dialoguePhrasesEdit->setPlainText(m_dialogueLayers.value(m_currentDialogueScope));
    reloadPhraseEditsFromJson();
    if (m_templateImportEdit != nullptr)
        m_templateImportEdit->clear();
    QMessageBox::information(this, QStringLiteral("导入成功"),
                             QStringLiteral("已导入弹窗文案模板，保存设置后生效。"));
}

void SettingsDialog::updateChatBgRows() {
    if (m_chatBgSelect == nullptr)
        return;
    const QString value = m_chatBgSelect->currentData().toString();
    if (m_chatBgCustomRow != nullptr)
        m_chatBgCustomRow->setVisible(value == QLatin1String("custom"));
    if (m_chatBgCropLabel != nullptr)
        m_chatBgCropLabel->setText(QStringLiteral("裁切取景（%1）").arg(chatBgStyleLabel()));
    if (m_chatBgCropBtn != nullptr) {
        // 仅「填充裁剪」支持自定义取景；有有效背景值才可点（旧版同口径）。
        const bool cover = m_chatBgFill == nullptr
                           || m_chatBgFill->currentData().toString() == QLatin1String("cover");
        const bool hasImage = !chatBgValueFromUi().isEmpty();
        m_chatBgCropBtn->setEnabled(cover && hasImage);
    }
}

QString SettingsDialog::chatBgStyleLabel() const {
    // 展示名取自「对话窗口」下拉的文案，去掉括号里的补充（肥鱼牌小手机（紧凑经典）→
    // 肥鱼牌小手机），与旧版 CHAT_UI_STYLE_LABELS 一致。
    const QString text = m_chatUiStyle != nullptr ? m_chatUiStyle->currentText() : QString();
    const int paren = text.indexOf(QStringLiteral("（"));
    return paren > 0 ? text.left(paren) : text;
}

void SettingsDialog::captureChatBg() {
    if (m_chatBgSelect == nullptr || m_chatBgOpacity == nullptr || m_chatBgFill == nullptr)
        return;
    m_chatBgByStyle.insert(m_chatBgStyle,
                           {chatBgValueFromUi().left(1000),
                            chatbg::clampOpacity(m_chatBgOpacity->value()),
                            chatbg::normalizeFill(m_chatBgFill->currentData().toString())});
}

void SettingsDialog::loadChatBg() {
    if (m_chatBgSelect == nullptr || m_chatBgPath == nullptr || m_chatBgOpacity == nullptr
        || m_chatBgFill == nullptr) {
        return;
    }
    const ChatBgStyle state = m_chatBgByStyle.value(m_chatBgStyle);
    // 程序化赋值全部静音：切换风格不算编辑（旧版 _loading_background 同义）。
    const QSignalBlocker selectBlocker(m_chatBgSelect);
    const QSignalBlocker pathBlocker(m_chatBgPath);
    const QSignalBlocker opacityBlocker(m_chatBgOpacity);
    const QSignalBlocker fillBlocker(m_chatBgFill);
    int index = m_chatBgSelect->findData(state.value);
    if (!state.value.isEmpty() && index < 0) {
        // 内置主题列表里没有的值（自定义图片路径 / 已下线的内置主题）按自定义图片处理
        index = m_chatBgSelect->findData(QStringLiteral("custom"));
    }
    m_chatBgSelect->setCurrentIndex(index >= 0 ? index : 0);
    m_chatBgPath->setText(m_chatBgSelect->currentData().toString() == QLatin1String("custom")
                              ? state.value
                              : QString());
    m_chatBgOpacity->setValue(state.opacity);
    const int fillIndex = m_chatBgFill->findData(state.fill);
    m_chatBgFill->setCurrentIndex(fillIndex >= 0 ? fillIndex : 0);
}

void SettingsDialog::onChatUiStyleChanged() {
    if (m_chatUiStyle == nullptr)
        return;
    // 旧版 _on_chat_ui_style_changed：先把控件上的值收回「刚才那种窗口」，再载入新选的
    // 那种窗口自己的一套。
    captureChatBg();
    m_chatBgStyle = m_chatUiStyle->currentData().toString() == QLatin1String("classic")
                        ? QStringLiteral("classic")
                        : QStringLiteral("modern");
    loadChatBg();
    updateChatBgRows();
}

QString SettingsDialog::chatBgValueFromUi() const {
    if (m_chatBgSelect == nullptr)
        return QString();
    const QString value = m_chatBgSelect->currentData().toString();
    if (value == QLatin1String("custom"))
        return m_chatBgPath != nullptr ? m_chatBgPath->text().trimmed() : QString();
    return value;
}

void SettingsDialog::browseChatBg() {
    const QString path = QFileDialog::getOpenFileName(
        this, QStringLiteral("选择对话背景图片"), QString(),
        QStringLiteral("图片 (*.png *.jpg *.jpeg *.webp *.bmp *.gif);;所有文件 (*)"));
    if (!path.isEmpty())
        m_chatBgPath->setText(QDir::toNativeSeparators(path));
}

void SettingsDialog::cropChatBg() {
    const QString value = chatBgValueFromUi();
    const QString path = chatbg::resolveImagePath(value, m_assetsDir);
    const QPixmap pixmap(path);
    if (value.isEmpty() || pixmap.isNull()) {
        QMessageBox::information(
            this, QStringLiteral("桌宠设置"),
            QStringLiteral("当前背景没有可用图片，先选择内置主题或填写有效的图片路径。"));
        return;
    }
    // 初始选区：已保存的自定义取景 > 主题默认焦点 > 中央竖条；结果记入工作副本
    // m_chatBgCrops，保存设置时一并落盘（重置 = 删除该背景的自定义条目）。
    const QRectF initial = chatbg::focusRect(value, m_chatBgCrops);
    // 选区形状 = 当前要调的那种窗口的形状（旧版按风格传 CHAT_UI_VIEW_ASPECT）。
    CropDialog dialog(pixmap, initial, chatbg::viewAspectFor(m_chatBgStyle), this);
    dialog.setWindowTitle(QStringLiteral("裁切聊天背景 · %1").arg(chatBgStyleLabel()));
    if (dialog.exec() != QDialog::Accepted)
        return;
    if (dialog.resetRequested()) {
        m_chatBgCrops.remove(value);
    } else {
        const QRectF box = dialog.cropBox();
        m_chatBgCrops.insert(
            value,
            QRectF(qRound(box.x() * 10000.0) / 10000.0,
                   qRound(box.y() * 10000.0) / 10000.0,
                   qRound(box.width() * 10000.0) / 10000.0,
                   qRound(box.height() * 10000.0) / 10000.0));
    }
}

void SettingsDialog::accept() {
    const double minInterval = m_selfTalkMin->value();
    const double maxInterval = m_selfTalkMax->value();
    if (minInterval > maxInterval) {
        QMessageBox::warning(this, QStringLiteral("桌宠设置"),
                             QStringLiteral("自动自言自语的最小间隔不能大于最大间隔。"));
        m_selfTalkMin->setFocus();
        return;
    }

    // 旧版 `_write_config` 口径（D90）：保存前从磁盘重读，吸收设置窗打开期间主进程写下的、
    // 对话框未暴露的字段改动（托盘 / 右键开关、窗口位置等）；已暴露字段仍以对话框为准
    // （last-writer-wins）。读不到 / 坏 JSON 时退回打开时的快照。
    Config out = m_base;
    if (!m_configFilePath.trimmed().isEmpty()) {
        QFile file(m_configFilePath);
        if (file.open(QIODevice::ReadOnly)) {
            QJsonParseError parseError{};
            const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &parseError);
            if (parseError.error == QJsonParseError::NoError && doc.isObject())
                out = Config::fromJson(doc.object());
        }
    }
    out.autoUpdateEnabled = m_autoUpdate->isChecked();
#ifdef Q_OS_WIN
    out.runElevated = m_runElevated->isChecked();
#else
    out.runElevated = false;
#endif
    // 对话窗外观（M4-T32 / M4-T88）：风格 + 两种窗口各写各的背景键 + 卡片不透明度/取景。
    captureChatBg();  // 控件上当前的值先收回它所属的那种窗口
    out.chatUiStyle = m_chatUiStyle->currentData().toString() == QLatin1String("classic")
                          ? QStringLiteral("classic")
                          : QStringLiteral("modern");
    const ChatBgStyle modernBg = m_chatBgByStyle.value(QStringLiteral("modern"));
    out.chatBackground = modernBg.value;
    out.chatBackgroundOpacity = modernBg.opacity;
    out.chatBackgroundFill = modernBg.fill;
    const ChatBgStyle classicBg = m_chatBgByStyle.value(QStringLiteral("classic"));
    out.classicChatBackground = classicBg.value;
    out.classicChatBackgroundOpacity = classicBg.opacity;
    out.classicChatBackgroundFill = classicBg.fill;
    out.chatCardOpacity = chatbg::clampCardOpacity(m_chatCardOpacity->value());
    out.chatBgCrops = chatbg::cleanCrops(chatbg::cropsToJson(m_chatBgCrops));
#ifdef Q_OS_WIN
    out.autoHideFullscreen = m_autoHideFullscreen->isChecked();
    out.fullscreenPassthrough = m_fullscreenPassthrough->isChecked();
    out.hideFromCapture = m_hideFromCapture->isChecked();
    out.streamCaptureMode = m_streamCaptureMode->isChecked();
#endif
    out.onTop = m_onTop != nullptr ? m_onTop->isChecked() : true;
    out.allowCrossScreen = m_allowCrossScreen->isChecked();
    out.systemNotificationsEnabled = m_systemNotifications->isChecked();
    out.networkInfoMenuEnabled = m_networkInfoMenu->isChecked();
#ifdef Q_OS_MACOS
    out.showDockIcon = m_showDockIcon->isChecked();
#else
    out.showDockIcon = true;
#endif
    {
        // 功能页 staged 写回（旧版 FeaturesPage.write_to_config）：仅当勾选的
        // 可停用模块集合与盘上待生效值不同才整值提交；未知模块 ID 原样保留在末尾，
        // 形状损坏且未改动时一字不动。
        const QJsonValue rawActivation = out.featureActivation;
        QSet<QString> diskToggle;
        for (const QString &id : featureactivation::pendingEnabled(rawActivation)) {
            for (const featureactivation::FeatureSpec &spec : featureactivation::features()) {
                if (spec.id == id && !spec.pinned)
                    diskToggle.insert(id);
                if (spec.id == id)
                    break;
            }
        }
        QStringList enabledFeatures;
        QSet<QString> checkedToggle;
        for (const featureactivation::FeatureSpec &spec : featureactivation::features()) {
            if (spec.pinned)
                continue;
            if (m_featurePending.contains(spec.id)) {
                enabledFeatures.append(spec.id);
                checkedToggle.insert(spec.id);
            }
        }
        if (checkedToggle != diskToggle) {
            QStringList unknown;
            if (rawActivation.isObject()
                && rawActivation.toObject().value(QStringLiteral("enabled")).isArray()) {
                const featureactivation::Normalized norm =
                    featureactivation::normalizeEnabled(
                        rawActivation.toObject().value(QStringLiteral("enabled")));
                if (norm.valid)
                    unknown = norm.unknown;
            }
            out.featureActivation =
                featureactivation::makeActivationBlockWithUnknown(enabledFeatures, unknown);
        }
    }
    out.pnpmBin = m_pnpmBin->text().trimmed();
    out.voiceInputMaxSeconds = qBound(10, m_voiceMaxSeconds->value(), 240);
    collision::Settings cs;
    cs.enabled = m_collisionEnabled->isChecked();
    cs.restitution = m_collisionRestitution->value();
    cs.friction = m_collisionFriction->value();
    cs.massScale = m_collisionMassScale->value();
    cs.impulseCap = m_collisionImpulseCap->value();
    cs.soundEnabled = m_collisionSoundEnabled->isChecked();
    cs.soundVolume = m_collisionSoundVolume->value();
    out.collision = collision::clean(cs);
    out.edgeProbeEnabled = m_edgeProbe->isChecked();
    out.character = m_character->currentData().toString();
    out.clickSoundEnabled = m_clickSoundEnabled->isChecked();
    out.clickSoundVolume = m_clickSoundVolume->value();
    out.clickSoundPack = clickSoundPackFromUi();
    out.clickShowSelfTalk = m_clickShowSelfTalk->isChecked();
    out.selfTalkEnabled = m_selfTalkEnabled->isChecked();
    out.selfTalkMinInterval = minInterval;
    out.selfTalkMaxInterval = maxInterval;
    out.selfTalkDurationSeconds = m_selfTalkDuration->value();

    QStringList texts;
    const QStringList lines = m_selfTalkTexts->toPlainText().split(QLatin1Char('\n'));
    for (const QString &raw : lines) {
        QString line = raw.trimmed();
        if (line.isEmpty())
            continue;
        if (line.size() > 120)
            line = line.left(120);
        if (!texts.contains(line))
            texts.append(line);
    }
    if (texts.isEmpty())
        texts = Config::defaultSelfTalkTexts();  // 留空回退默认台词（与旧版口径一致）
    out.selfTalkTexts = texts;
    out.selfTalkImageDir = m_selfTalkImageDir->text().trimmed().left(500);
    out.selfTalkImageChance = qBound(0, m_selfTalkImageChance->value(), 100);
    out.selfTalkImageScale = qBound(50, m_selfTalkImageScale->value(), 300);
    out.menuEasterEggEnabled = m_eggEnabled->isChecked();
    out.menuEasterEggTitle = m_eggTitle->text().trimmed().left(40);
    if (out.menuEasterEggTitle.isEmpty())
        out.menuEasterEggTitle = QStringLiteral("厉害了我的宝");
    out.menuEasterEggHint = m_eggHint->text().trimmed().left(20);
    if (out.menuEasterEggHint.isEmpty())
        out.menuEasterEggHint = QStringLiteral("请点击");
    out.menuEasterEggAvatar = m_eggAvatar->text().trimmed().left(500);
    if (out.menuEasterEggAvatar.isEmpty())
        out.menuEasterEggAvatar = QStringLiteral("assets/dafeiyu/ojingjing.jpg");
    out.menuEasterEggImageDir = m_funImageDir->text().trimmed().left(500);
    out.selfTalkSpeakEnabled = m_selfTalkSpeak->isChecked();
    // 点击动画台词绑定 + 台词自动预缓存（M4-T33）。
    out.characterProfiles = clicktalk::cleanProfiles(m_clickTalkProfiles);
    out.selfTalkVoicePrecacheEnabled = m_selfTalkPrecache->isChecked();
    out.dragPhysics = m_dragPhysics->isChecked();
    out.throwStrength = m_throwStrength->currentData().toString();
    out.noMove = m_noMove->isChecked();
    out.playbackSpeed = m_playbackSpeed->currentData().toDouble();
    out.animationGapSeconds = qBound(0.0, m_animationGap->value(), 3600.0);
    out.idleLowFpsEnabled = m_idleLowFpsCheck->isChecked();
    out.idleLowFpsThreshold = qBound(1.0, m_idleLowFpsThreshold->value(), 3600.0);
    out.scale = m_petScale->currentData().toDouble();
    out.bubbleTextScale = qBound(50, m_bubbleTextScale->value(), 300);
    out.selfTalkBubbleStyle =
        bubblestyle::cleanStyle(m_bubbleStyle->currentData().toString());
    out.petOpacity = qBound(10, m_petOpacity->value(), 100);
    out.lockPosition = m_lockPosition->isChecked();
    out.shiftDrag = m_shiftDrag->isChecked();
    out.dropGravity = m_dropGravity->isChecked();
    out.slingshotEnabled = m_slingshot->isChecked();
    out.dshEnabled = m_dshEnabled->isChecked();
    out.dshBaseUrl = dsh::normalizeBaseUrl(m_dshBaseUrl->text());
    out.dshToken = m_dshToken->text().trimmed();
    out.dshEntry = dsh::normalizeEntry(m_dshEntry->text());
    if (m_fileInterpret != nullptr) {
        out.fileInterpretEnabled = m_fileInterpret->isChecked();
        out.fileInterpretProgressInterval = m_fileInterpretInterval->value();
    }
    out.chatReplyVoiceEnabled = m_replyRead->isChecked();
    out.chatReplyVoiceVolume = m_voiceVolume->value();
    out.edgeTtsVoice = EdgeTts::normalizeVoice(m_edgeVoice->currentData().toString());
    out.edgeTtsRate = m_edgeRate->value();
    out.edgeTtsPitch = m_edgePitch->value();
    out.hotkeyLookScreen = hotkey::normalize(m_hotkeyLookScreen->text());
    out.hotkeyScreenCapture = hotkey::normalize(m_hotkeyScreenCapture->text());
    out.hotkeyVoiceRecord = hotkey::normalize(m_hotkeyVoiceRecord->text());
    out.hotkeyVoiceSend = hotkey::normalize(m_hotkeyVoiceSend->text());
    out.hotkeyVoiceCapture = hotkey::normalize(m_hotkeyVoiceCapture->text());
    out.chimeEnabled = m_chimeEnabled->isChecked();
    out.chimeSchedule = cleanChimeSchedule(m_chimeSchedule->currentData().toString());
    out.chimeCustomTimes = m_chimeCustomTimes->text().trimmed();
    out.chimeShowBubble = m_chimeShowBubble->isChecked();
    out.chimeShowQuote = m_chimeShowQuote->isChecked();
    out.chimeVolume = qBound(0, m_chimeVolume->value(), 100);
    out.chimeCustomQuotesZh = m_chimeCustomZh->toPlainText();
    out.chimeCustomQuotesEn = m_chimeCustomEn->toPlainText();
    out.festivalReminderEnabled = m_festivalEnabled->isChecked();
    out.festivalReminderCn = m_festivalCn->isChecked();
    out.festivalReminderSolarTerms = m_festivalSolarTerms->isChecked();
    out.festivalReminderWest = m_festivalWest->isChecked();
    out.festivalReminderMode = cleanFestivalMode(m_festivalMode->currentData().toString());
    out.festivalReminderCount = m_festivalCount->value();
    out.festivalReminderTimes = m_festivalTimes->text().trimmed();
    out.festivalReminderShowQuote = m_festivalShowQuote->isChecked();
    out.festivalReminderSpeak = m_festivalSpeak->isChecked();
    out.festivalReminderAnimation = m_festivalAnimation->isChecked();
    out.festivalBirthday = cleanFestivalBirthday(m_festivalBirthday->text());
    out.festivalCustomQuotesCn = m_festivalCustomCn->toPlainText();
    out.festivalCustomQuotesWest = m_festivalCustomWest->toPlainText();
    out.divinationEnabled = m_divinationEnabled->isChecked();
    out.todoReminderEnabled = m_todoReminderEnabled->isChecked();
    out.todoReminderLeadMinutes = qBound(0, m_todoReminderLead->value(), 60);
    out.todoReminderSpeak = m_todoReminderSpeak->isChecked();
    out.dialogueLastScope = m_currentDialogueScope;
    out.divinationHint = m_divinationHint->isChecked();
    out.divinationSpeak = m_divinationSpeak->isChecked();
    out.weatherEnabled = m_weatherEnabled->isChecked();
    out.weatherCity = weather::normalizeCityName(m_weatherCity->text());
    QStringList weatherCities;
    for (const QString &raw : m_weatherCityList->toPlainText().split(QLatin1Char('\n'))) {
        const QString city = weather::normalizeCityName(raw);
        if (!city.isEmpty() && !weatherCities.contains(city))
            weatherCities.append(city);
    }
    out.weatherCityList = weather::normalizeCityList(weatherCities);
    // 旧版 save_weather_settings：当前城市必须落在列表里（列表未满时补入）；
    // 地区码表随列表收敛，删掉再重加同名城市不会带着旧码。
    if (!out.weatherCity.isEmpty() && out.weatherCityList.size() < weather::kMaxCities) {
        bool listed = false;
        for (const QString &city : out.weatherCityList) {
            if (weather::sameCity(city, out.weatherCity)) {
                listed = true;
                break;
            }
        }
        if (!listed)
            out.weatherCityList.append(out.weatherCity);
    }
    out.weatherCityCodes = weather::retainCodesForCities(out.weatherCityCodes,
                                                          out.weatherCityList);
    // 主动识屏（M4-T12d）：白名单逐行 trim 去重；频控参数仅自定义预设时取编辑值，
    // 预设档交给 effectiveProactiveConfig 覆盖。
    out.proactiveScreenEnabled = m_proScreenEnabled->isChecked();
    out.proactiveScreenDryRun = m_proScreenDryRun->isChecked();
    out.proactiveScreenPreset = m_proScreenPreset->currentData().toString();
    out.proactiveScreenMinRequestIntervalSeconds = m_proScreenMinInterval->value();
    out.proactiveScreenRequireIdle = m_proScreenRequireIdle->isChecked();
    out.proactiveScreenMinIdleSeconds = m_proScreenMinIdle->value();
    out.proactiveScreenAllowMouseThrough = m_proScreenAllowMouseThrough->isChecked();
    out.proactiveScreenPreCue = m_proScreenPreCue->isChecked();
    QStringList proWhitelist;
    const QStringList proLines =
        m_proScreenWhitelist->toPlainText().split(QLatin1Char('\n'));
    for (const QString &raw : proLines) {
        const QString line = raw.trimmed();
        if (!line.isEmpty() && !proWhitelist.contains(line))
            proWhitelist.append(line);
    }
    out.proactiveScreenWhitelist = proWhitelist;
    if (out.proactiveScreenPreset == QLatin1String("custom")) {
        out.proactiveScreenDwellSeconds = m_proScreenDwell->value();
        out.proactiveScreenCooldownMinutes = m_proScreenCooldown->value();
        out.proactiveScreenDailyCap = m_proScreenCap->value();
    }

    // 截图翻译（M4-T20）：供应商条目写回 Config（只存编号）；密钥按条目 id 写系统
    // 钥匙串——与初始值不同才算改过（改过且非空=替换、清空=删除、没动过=不碰，
    // 钥匙串读不出来时一次普通保存不会把密钥清掉；旧版同口径）。
    syncTranslationFromWidgets();
    out.translationProviders.clear();
    for (const TranslationCard &card : m_translationCards) {
        TranslationProvider provider;
        provider.id = card.id;
        provider.type = card.type;
        provider.cred = card.cred.trimmed().left(
            card.type == QLatin1String("aliyun") ? 128 : 64);
        out.translationProviders.append(provider);
        const QString secretText = card.secret.trimmed();
        if (secretText != card.initialSecret) {
            const QString ref = secret::secretRefFor(card.id);
            if (!secretText.isEmpty())
                secret::writeSecret(ref, secretText);
            else
                secret::removeSecret(ref);
        }
    }
    {
        QSet<QString> kept;
        for (const TranslationProvider &provider : out.translationProviders)
            kept.insert(provider.id);
        for (const QString &removedId : m_removedTranslationIds) {
            if (!kept.contains(removedId))
                secret::removeSecret(secret::secretRefFor(removedId));
        }
        m_removedTranslationIds.clear();
    }

    // 表达风格 + 分层自定义台词（M4-T61）：global + 专属对象层合并后清洗。
    out.dialogueMode = persona::cleanMode(m_dialogueMode->currentData().toString());
    {
        QString error;
        const QJsonObject merged = mergedDialoguePhrases(&error);
        if (!error.isEmpty()) {
            QMessageBox::warning(this, QStringLiteral("桌宠设置"), error);
            return;
        }
        const QString canonical =
            QString::fromUtf8(QJsonDocument(merged).toJson(QJsonDocument::Compact));
        out.dialoguePhrases =
            canonical == QString::fromUtf8(
                             QJsonDocument(m_base.dialoguePhrases).toJson(QJsonDocument::Compact))
                ? m_base.dialoguePhrases
                : merged;
    }
    // Agent 联动（M4-T35）：四内置开关 + 自定义 Agent 列表；
    // Claude hooks 写入外部配置前必须弹窗征得同意，拒绝/失败则回滚开关。
    // 模块未激活时整块跳过（旧版口径：不写 agent_link，不触发桥接安装/卸载）。
    if (featureactivation::isActive(QStringLiteral("agent_link"))) {
        QJsonObject link = m_base.agentLink;
        const bool wasDsh = agentlink::agentLinkFlag(m_base.agentLink, QStringLiteral("dsh"));
        const bool nowDsh = m_agentDsh->isChecked();
        link.insert(QStringLiteral("dsh"), nowDsh);
        // 授权 + 后台安装/卸载由控制器执行；拒绝/失败会回滚此项（M4-T57）。
        if (wasDsh != nowDsh)
            emit dshBridgeToggleRequested(nowDsh);
        link.insert(QStringLiteral("claude"), m_agentClaude->isChecked());
        link.insert(QStringLiteral("cursor"), m_agentCursor->isChecked());
        link.insert(QStringLiteral("opencode"), m_agentOpenCode->isChecked());
        const bool wasClaude = agentlink::agentLinkFlag(m_base.agentLink, QStringLiteral("claude"));
        const bool nowClaude = m_agentClaude->isChecked();
        if (nowClaude && !wasClaude) {
            const auto answer = QMessageBox::question(
                this, QStringLiteral("开启 Claude Code 联动"),
                QStringLiteral("开启联动需要在 ~/.claude/settings.json 中配置事件 hooks，\n"
                               "用于在 Agent 干活时同步通知桌宠播放对应动作。\n\n"
                               "是否允许注入 hooks 配置？（关闭联动时会自动移除）"));
            if (answer != QMessageBox::Yes) {
                QMessageBox::warning(this, QStringLiteral("开启 Claude Code 联动"),
                                     QStringLiteral("未授权注入 hooks，Claude Code 联动未开启。"));
                link.insert(QStringLiteral("claude"), false);
            } else if (!agentlink::ClaudeHooks::installHooks(
                           agentlink::BuiltinAgentMonitors::eventsDirFor(m_userDataDir))) {
                QMessageBox::warning(this, QStringLiteral("开启 Claude Code 联动"),
                                     QStringLiteral("hooks 配置写入失败，Claude Code 联动未开启。"));
                link.insert(QStringLiteral("claude"), false);
            }
        } else if (!nowClaude && wasClaude) {
            if (!agentlink::ClaudeHooks::uninstallHooks())
                qWarning().noquote() << "Claude hooks 卸载未完全成功";
        }
        QJsonArray agents;
        for (const AgentRow &row : m_agentRows) {
            QJsonObject item;
            item.insert(QStringLiteral("key"), row.key->text().trimmed().toLower());
            item.insert(QStringLiteral("name"), row.name->text().trimmed());
            item.insert(QStringLiteral("path"), row.path->text().trimmed());
            agents.append(item);
        }
        link.insert(QStringLiteral("custom_agents"), agents);
        out.agentLink = agentlink::cleanAgentLink(link);
    }

    // 菜单外观 + 菜单编排（M4-T21）：外观按控件收集；布局与默认等价时编辑器返回空=无覆写。
    {
        const MenuAppearance defaults;
        out.menuAppearance.theme = m_menuTheme->currentData().toString();
        out.menuAppearance.density = m_menuDensity->currentData().toString();
        out.menuAppearance.cornerRadius = m_menuRadius->currentData().toInt();
        out.menuAppearance.uiFont = m_menuFont->currentData().toString();
        out.menuAppearance.uiFontSize = m_menuFontSize->currentData().toInt();
        out.menuAppearance.translucent = m_menuTranslucent->isChecked();
        out.menuAppearance.opacity = qBound(0.72, m_menuOpacity->value(), 1.0);
        out.menuAppearance.lightBackground = MenuAppearance::cleanColor(
            m_menuColorEdits.value(QStringLiteral("light_background"))->text(),
            defaults.lightBackground);
        out.menuAppearance.lightForeground = MenuAppearance::cleanColor(
            m_menuColorEdits.value(QStringLiteral("light_foreground"))->text(),
            defaults.lightForeground);
        out.menuAppearance.lightHover = MenuAppearance::cleanColor(
            m_menuColorEdits.value(QStringLiteral("light_hover"))->text(),
            defaults.lightHover);
        out.menuAppearance.darkBackground = MenuAppearance::cleanColor(
            m_menuColorEdits.value(QStringLiteral("dark_background"))->text(),
            defaults.darkBackground);
        out.menuAppearance.darkForeground = MenuAppearance::cleanColor(
            m_menuColorEdits.value(QStringLiteral("dark_foreground"))->text(),
            defaults.darkForeground);
        out.menuAppearance.darkHover = MenuAppearance::cleanColor(
            m_menuColorEdits.value(QStringLiteral("dark_hover"))->text(),
            defaults.darkHover);
        out.menuLayout =
            m_menuEditor != nullptr ? m_menuEditor->layoutOverride() : QJsonObject();
    }

    // 开机自启（M4-T10-1）：即时写系统（注册表），不走 Config。失败显式提示。
    const bool wantAutostart = m_autostart->isChecked();
    out.autostartWanted = wantAutostart;
    if (wantAutostart != AutoStart::isEnabled()) {
        const bool ok = wantAutostart ? AutoStart::enable() : AutoStart::disable();
        if (!ok) {
            QMessageBox::warning(this, QStringLiteral("桌宠设置"),
                                 QStringLiteral("开机自启设置未生效（可能被安全软件或组策略拦截），"
                                                "请检查权限后重试。"));
            m_autostart->setChecked(AutoStart::isEnabled());
            return;
        }
    }

    // M4-T91：保存回调（旧版 settings_close_flow 口径）。落盘失败不关窗——默认留在窗口里
    // 继续编辑，另一条出口是明确放弃并关闭（不重试、不自动回滚，由用户决定）。
    if (m_saveHandler && !m_saveHandler(out)) {
        QMessageBox box(this);
        box.setIcon(QMessageBox::Warning);
        box.setWindowTitle(QStringLiteral("保存失败"));
        box.setText(QStringLiteral("配置未能写入磁盘，改动可能在重启后丢失。"));
        box.setInformativeText(QStringLiteral(
            "选择「继续编辑」则窗口保留原样，本次改动一个字节都不会丢；"
            "选择「放弃未保存的改动并关闭」只关窗口、不再写盘：本次改动一项都没写入。"));
        auto *keep = box.addButton(QStringLiteral("继续编辑"), QMessageBox::AcceptRole);
        auto *discard = box.addButton(QStringLiteral("放弃未保存的改动并关闭"),
                                      QMessageBox::DestructiveRole);
        box.setDefaultButton(keep);
        box.setEscapeButton(keep);
        box.exec();
        if (box.clickedButton() != discard)
            return;
        QDialog::reject();
        return;
    }
    emit settingsApplied(out);
    QDialog::accept();
}


namespace {

/// 控件自身参与搜索的文本（文案 + 提示 + 选项 + objectName）。
QString searchableWidgetText(QWidget *widget) {
    QStringList parts;
    if (auto *label = qobject_cast<QLabel *>(widget)) {
        parts << label->text();
    } else if (auto *check = qobject_cast<QCheckBox *>(widget)) {
        parts << check->text();
    } else if (auto *button = qobject_cast<QPushButton *>(widget)) {
        parts << button->text() << button->toolTip();
    } else if (auto *toolButton = qobject_cast<QToolButton *>(widget)) {
        parts << toolButton->text() << toolButton->toolTip();
    } else if (auto *line = qobject_cast<QLineEdit *>(widget)) {
        parts << line->text() << line->placeholderText();
    } else if (auto *edit = qobject_cast<QPlainTextEdit *>(widget)) {
        parts << edit->placeholderText();
    } else if (auto *combo = qobject_cast<QComboBox *>(widget)) {
        for (int i = 0; i < combo->count(); ++i)
            parts << combo->itemText(i);
    } else if (auto *spin = qobject_cast<QAbstractSpinBox *>(widget)) {
        parts << spin->text();
    }
    parts << widget->objectName();
    return parts.join(QLatin1Char(' '));
}

/// 控件所在的表单 + 它在表里的锚点（控件自己，或装着它的那一整行复合控件）。
/// 不在表单里（如侧栏搜索框）返回 nullptr。
QFormLayout *enclosingForm(QWidget *control, QWidget **anchorOut, int *rowOut)
{
    QWidget *widget = control;
    while (widget != nullptr) {
        QWidget *parent = widget->parentWidget();
        if (parent == nullptr)
            return nullptr;
        if (auto *form = qobject_cast<QFormLayout *>(parent->layout())) {
            int row = -1;
            QFormLayout::ItemRole role = QFormLayout::LabelRole;
            form->getWidgetPosition(widget, &row, &role);
            if (row < 0)
                return nullptr;
            *anchorOut = widget;
            *rowOut = row;
            return form;
        }
        widget = parent;  // 嵌在 HBox 复合行里：往上找到装它的那一行为止
    }
    return nullptr;
}

/// 这一行的标题（「改回默认」按钮的无障碍名要用）：复选框自己的文字，或表单左列的标签。
QString rowTitle(QFormLayout *form, QWidget *anchor, int row)
{
    if (auto *check = qobject_cast<QCheckBox *>(anchor))
        return check->text();
    if (auto *item = form->itemAt(row, QFormLayout::LabelRole)) {
        if (auto *label = qobject_cast<QLabel *>(item->widget()))
            return label->text();
    }
    return QString();
}

}  // namespace

// ── 「已修改」标记 / 默认值小字 / 单项「改回默认」（M4-T87）────────────────────
// 旧版 settings_default_marks 的口径：默认值只有一个来源（Config::defaults()），
// 这里一个默认值都不写，只登记「哪个控件对应哪个出厂值」；只认开关 / 下拉 /
// 整数框 / 单行文本四类控件，其余整行不参与；单项重置只把控件设回默认值，
// 落盘时机跟这一行自己的保存语义（本窗统一在点「保存」时写回）。
void SettingsDialog::installDefaultMarks()
{
    const Config d = Config::defaults();
    const MenuAppearance &appearance = d.menuAppearance;
    // 下拉：默认值不在选项里时构造期会落到兜底下标，默认按同一个兜底取。
    auto comboData = [](QComboBox *combo, const QVariant &wanted, int fallbackIndex) {
        const int index = combo->findData(wanted);
        const QVariant data = combo->itemData(index >= 0 ? index : fallbackIndex);
        return data.isValid() ? data : wanted;
    };
    QList<QPair<QWidget *, QVariant>> entries;
    auto add = [&entries](QWidget *control, const QVariant &value) {
        if (control != nullptr)
            entries.append({control, value});
    };

    // 常规
    add(m_autostart, d.autostartWanted);  // 勾选态读的是系统注册表，默认仍比配置出厂值
    add(m_runElevated, d.runElevated);
    add(m_autoUpdate, d.autoUpdateEnabled);
    add(m_autoHideFullscreen, d.autoHideFullscreen);
    add(m_fullscreenPassthrough, d.fullscreenPassthrough);
    add(m_hideFromCapture, d.hideFromCapture);
    add(m_streamCaptureMode, d.streamCaptureMode);
    add(m_showDockIcon, d.showDockIcon);
    add(m_onTop, d.onTop);
    add(m_allowCrossScreen, d.allowCrossScreen);
    add(m_systemNotifications, d.systemNotificationsEnabled);
    add(m_networkInfoMenu, d.networkInfoMenuEnabled);
    // 显示
    add(m_petScale, comboData(m_petScale, d.scale, 1));
    add(m_bubbleTextScale, qBound(50, d.bubbleTextScale, 300));
    add(m_bubbleStyle,
        comboData(m_bubbleStyle, bubblestyle::cleanStyle(d.selfTalkBubbleStyle), 0));
    add(m_petOpacity, qBound(10, d.petOpacity, 100));
    // 动画与移动 / 拖拽与弹射 / 边缘探头 / 碰撞
    add(m_noMove, d.noMove);
    add(m_playbackSpeed, comboData(m_playbackSpeed, d.playbackSpeed, 2));
    add(m_idleLowFpsCheck, d.idleLowFpsEnabled);
    add(m_dragPhysics, d.dragPhysics);
    add(m_throwStrength,
        comboData(m_throwStrength, physics::normalizeThrowStrength(d.throwStrength), 1));
    add(m_dropGravity, d.dropGravity);
    add(m_slingshot, d.slingshotEnabled);
    add(m_lockPosition, d.lockPosition);
    add(m_shiftDrag, d.shiftDrag);
    add(m_edgeProbe, d.edgeProbeEnabled);
    add(m_collisionEnabled, d.collision.enabled);
    add(m_collisionSoundEnabled, d.collision.soundEnabled);
    // 点击与音效 / 自言自语 / 全局快捷键
    add(m_clickSoundEnabled, d.clickSoundEnabled);
    add(m_clickSoundVolume, qBound(0, d.clickSoundVolume, 100));
    add(m_clickShowSelfTalk, d.clickShowSelfTalk);
    add(m_selfTalkEnabled, d.selfTalkEnabled);
    add(m_selfTalkSpeak, d.selfTalkSpeakEnabled);
    add(m_selfTalkPrecache, d.selfTalkVoicePrecacheEnabled);
    add(m_selfTalkImageDir, d.selfTalkImageDir);
    add(m_selfTalkImageChance, qBound(0, d.selfTalkImageChance, 100));
    add(m_selfTalkImageScale, qBound(50, d.selfTalkImageScale, 300));
    add(m_hotkeyLookScreen, hotkey::normalize(d.hotkeyLookScreen));
    add(m_hotkeyScreenCapture, hotkey::normalize(d.hotkeyScreenCapture));
    add(m_hotkeyVoiceRecord, hotkey::normalize(d.hotkeyVoiceRecord));
    add(m_hotkeyVoiceSend, hotkey::normalize(d.hotkeyVoiceSend));
    add(m_hotkeyVoiceCapture, hotkey::normalize(d.hotkeyVoiceCapture));
    add(m_voiceMaxSeconds, qBound(10, d.voiceInputMaxSeconds, 240));
    // 菜单外观 / 彩蛋入口
    add(m_menuTheme, comboData(m_menuTheme, appearance.theme, 0));
    add(m_menuDensity, comboData(m_menuDensity, appearance.density, 0));
    add(m_menuRadius, comboData(m_menuRadius, appearance.cornerRadius, 0));
    add(m_menuFont, comboData(m_menuFont, appearance.uiFont, 0));
    add(m_menuFontSize, comboData(m_menuFontSize, appearance.uiFontSize, 0));
    add(m_menuTranslucent, appearance.translucent);
    const QStringList colorKeys = m_menuColorEdits.keys();
    for (const QString &key : colorKeys) {
        QString value;
        if (key == QLatin1String("light_background"))
            value = appearance.lightBackground;
        else if (key == QLatin1String("light_foreground"))
            value = appearance.lightForeground;
        else if (key == QLatin1String("light_hover"))
            value = appearance.lightHover;
        else if (key == QLatin1String("dark_background"))
            value = appearance.darkBackground;
        else if (key == QLatin1String("dark_foreground"))
            value = appearance.darkForeground;
        else if (key == QLatin1String("dark_hover"))
            value = appearance.darkHover;
        if (!value.isEmpty())
            add(m_menuColorEdits.value(key), value);
    }
    add(m_eggEnabled, d.menuEasterEggEnabled);
    add(m_eggTitle, d.menuEasterEggTitle);
    add(m_eggHint, d.menuEasterEggHint);
    add(m_eggAvatar, d.menuEasterEggAvatar);
    add(m_funImageDir, d.menuEasterEggImageDir);
    // DSH 连接 / 文件识别 / 回复朗读
    add(m_dshEnabled, d.dshEnabled);
    add(m_dshBaseUrl, d.dshBaseUrl);
    add(m_dshEntry, d.dshEntry);
    add(m_fileInterpret, d.fileInterpretEnabled);
    add(m_fileInterpretInterval,
        int(qBound(5.0, d.fileInterpretProgressInterval, 120.0)));
    add(m_replyRead, d.chatReplyVoiceEnabled);
    add(m_voiceVolume, qBound(0, d.chatReplyVoiceVolume, 100));
    add(m_edgeVoice, EdgeTts::normalizeVoice(d.edgeTtsVoice));
    add(m_edgeRate, qBound(-100, d.edgeTtsRate, 100));
    add(m_edgePitch, qBound(-50, d.edgeTtsPitch, 50));
    // 对话窗外观
    add(m_chatUiStyle, m_chatUiStyle != nullptr
                           ? m_chatUiStyle->itemData(
                                 d.chatUiStyle == QLatin1String("classic") ? 1 : 0)
                           : QVariant());
    add(m_chatBgOpacity, chatbg::clampOpacity(d.chatBackgroundOpacity));
    add(m_chatBgFill, comboData(m_chatBgFill, chatbg::normalizeFill(d.chatBackgroundFill), 0));
    add(m_chatCardOpacity, chatbg::clampCardOpacity(d.chatCardOpacity));
    // 语音报时
    add(m_chimeEnabled, d.chimeEnabled);
    add(m_chimeSchedule, comboData(m_chimeSchedule, cleanChimeSchedule(d.chimeSchedule), 0));
    add(m_chimeCustomTimes, d.chimeCustomTimes);
    add(m_chimeVolume, cleanChimeVolume(d.chimeVolume));
    add(m_chimeShowBubble, d.chimeShowBubble);
    add(m_chimeShowQuote, d.chimeShowQuote);
    add(m_chimeEdgeVoice, EdgeTts::normalizeVoice(d.edgeTtsVoice));
    add(m_chimeEdgeRate, qBound(-100, d.edgeTtsRate, 100));
    add(m_chimeEdgePitch, qBound(-50, d.edgeTtsPitch, 50));
    // 节日提醒
    add(m_festivalEnabled, d.festivalReminderEnabled);
    add(m_festivalSpeak, d.festivalReminderSpeak);
    add(m_festivalAnimation, d.festivalReminderAnimation);
    add(m_festivalCn, d.festivalReminderCn);
    add(m_festivalSolarTerms, d.festivalReminderSolarTerms);
    add(m_festivalWest, d.festivalReminderWest);
    add(m_festivalShowQuote, d.festivalReminderShowQuote);
    add(m_festivalMode,
        m_festivalMode != nullptr
            ? m_festivalMode->itemData(
                  cleanFestivalMode(d.festivalReminderMode) == QLatin1String("custom") ? 1 : 0)
            : QVariant());
    add(m_festivalCount, qBound(kFestivalMinCount, d.festivalReminderCount, kFestivalMaxCount));
    add(m_festivalTimes, d.festivalReminderTimes);
    add(m_festivalBirthday, d.festivalBirthday);
    // 天气 / 每日一签 / 待办提醒 / 主动识屏
    add(m_weatherEnabled, d.weatherEnabled);
    add(m_weatherCity, d.weatherCity);
    add(m_divinationEnabled, d.divinationEnabled);
    add(m_divinationHint, d.divinationHint);
    add(m_divinationSpeak, d.divinationSpeak);
    add(m_todoReminderEnabled, d.todoReminderEnabled);
    add(m_todoReminderLead, qBound(0, d.todoReminderLeadMinutes, 60));
    add(m_todoReminderSpeak, d.todoReminderSpeak);
    add(m_proScreenEnabled, d.proactiveScreenEnabled);
    add(m_proScreenDryRun, d.proactiveScreenDryRun);
    add(m_proScreenPreset, comboData(m_proScreenPreset, d.proactiveScreenPreset, 1));
    add(m_proScreenDwell, d.proactiveScreenDwellSeconds);
    add(m_proScreenCap, d.proactiveScreenDailyCap);
    add(m_proScreenMinInterval,
        qBound(30, d.proactiveScreenMinRequestIntervalSeconds, 3600));
    add(m_proScreenRequireIdle, d.proactiveScreenRequireIdle);
    add(m_proScreenMinIdle, qBound(5, d.proactiveScreenMinIdleSeconds, 3600));
    add(m_proScreenAllowMouseThrough, d.proactiveScreenAllowMouseThrough);
    add(m_proScreenPreCue, d.proactiveScreenPreCue);
    // Agent 联动
    add(m_dialogueMode, comboData(m_dialogueMode, d.dialogueMode, 0));
    add(m_agentDsh, agentlink::agentLinkFlag(d.agentLink, QStringLiteral("dsh")));
    add(m_agentClaude, agentlink::agentLinkFlag(d.agentLink, QStringLiteral("claude")));
    add(m_agentCursor, agentlink::agentLinkFlag(d.agentLink, QStringLiteral("cursor")));
    add(m_agentOpenCode, agentlink::agentLinkFlag(d.agentLink, QStringLiteral("opencode")));
    add(m_pnpmBin, d.pnpmBin);

    for (const auto &entry : entries) {
        QWidget *control = entry.first;
        if (!defaultmarks::controlValue(control).isValid())
            continue;  // 不是四类控件之一：整行不参与
        QWidget *anchor = nullptr;
        int anchorRow = -1;
        QFormLayout *form = enclosingForm(control, &anchor, &anchorRow);
        if (form == nullptr)
            continue;
        DefaultMark mark;
        mark.defaultValue = entry.second;
        mark.row = new QWidget(form->parentWidget());
        mark.row->setObjectName(QStringLiteral("settingMarkRow"));
        mark.row->setProperty("defaultMarkRow", true);
        auto *rowLayout = new QHBoxLayout(mark.row);
        rowLayout->setContentsMargins(0, 0, 0, 0);
        rowLayout->setSpacing(8);
        auto *modified = new QLabel(QStringLiteral("· 已修改"), mark.row);
        modified->setObjectName(QStringLiteral("settingHint"));
        mark.defaultLabel = new QLabel(mark.row);
        mark.defaultLabel->setObjectName(QStringLiteral("settingHint"));
        mark.reset = new QPushButton(QStringLiteral("改回默认"), mark.row);
        mark.reset->setObjectName(QStringLiteral("settingDefaultReset"));
        mark.reset->setAutoDefault(false);
        mark.reset->setDefault(false);
        mark.reset->setToolTip(QStringLiteral(
            "把这一项改回默认值。保存时机跟这一项自己的语义一致：保存设置时一并写回配置。"));
        const QString title = rowTitle(form, anchor, anchorRow);
        mark.reset->setAccessibleName(
            QStringLiteral("把「%1」改回默认值").arg(title.isEmpty() ? QStringLiteral("这一项") : title));
        rowLayout->addWidget(modified);
        rowLayout->addWidget(mark.defaultLabel);
        rowLayout->addWidget(mark.reset);
        rowLayout->addStretch(1);
        // 插在控件那一行的下面；下一行若是整行的灰说明，排到说明后面。
        int insertRow = anchorRow + 1;
        if (auto *item = form->itemAt(insertRow, QFormLayout::SpanningRole)) {
            if (auto *label = qobject_cast<QLabel *>(item->widget());
                label != nullptr && label->objectName() == QLatin1String("settingHint"))
                ++insertRow;
        }
        form->insertRow(insertRow, mark.row);
        mark.row->hide();
        // 任一受支持控件改动都整体刷新：有的行会连带改兄弟行的可用态（如节日提醒时间）
        const auto refresh = [this]() { refreshDefaultMarks(); };
        if (auto *check = qobject_cast<QCheckBox *>(control)) {
            connect(check, &QCheckBox::toggled, this, refresh);
        } else if (auto *combo = qobject_cast<QComboBox *>(control)) {
            connect(combo, qOverload<int>(&QComboBox::currentIndexChanged), this, refresh);
        } else if (auto *spin = qobject_cast<QSpinBox *>(control)) {
            connect(spin, &QSpinBox::valueChanged, this, refresh);
        } else if (auto *line = qobject_cast<QLineEdit *>(control)) {
            connect(line, &QLineEdit::textChanged, this, refresh);
        }
        connect(mark.reset, &QPushButton::clicked, this, [this, control]() {
            if (!m_defaultMarks.contains(control))
                return;
            defaultmarks::applyControlValue(control, m_defaultMarks.value(control).defaultValue);
            refreshDefaultMarks();
        });
        m_defaultMarks.insert(control, mark);
    }
    refreshDefaultMarks();
}

void SettingsDialog::refreshDefaultMarks()
{
    for (auto it = m_defaultMarks.begin(); it != m_defaultMarks.end(); ++it) {
        const QWidget *control = it.key();
        DefaultMark &mark = it.value();
        const QVariant current = defaultmarks::controlValue(control);
        const bool modified =
            current.isValid() && !defaultmarks::valuesEqual(current, mark.defaultValue);
        mark.defaultLabel->setText(
            modified ? QStringLiteral("默认：") + defaultmarks::defaultValueText(control, mark.defaultValue)
                     : QString());
        mark.row->setHidden(!modified);
        mark.reset->setVisible(modified && control->isEnabled());
    }
}

QWidget *SettingsDialog::defaultMarkRow(const QWidget *control) const
{
    const auto it = m_defaultMarks.constFind(control);
    return it != m_defaultMarks.constEnd() ? it.value().row : nullptr;
}

void SettingsDialog::rebuildSearchIndex() {
    m_searchEntries.clear();
    m_searchWidgets.clear();
    m_searchFeatureByKey.clear();
    // 控件所属功能模块（featureCard_<id> / featureSettings_<id>），用于未激活模块重定向。
    auto owningFeature = [](QWidget *widget) {
        for (QWidget *p = widget; p != nullptr; p = p->parentWidget()) {
            const QString name = p->objectName();
            if (name.startsWith(QStringLiteral("featureCard_")))
                return name.mid(QStringLiteral("featureCard_").size());
            if (name.startsWith(QStringLiteral("featureSettings_")))
                return name.mid(QStringLiteral("featureSettings_").size());
        }
        return QString();
    };
    auto featureText = [](const QString &id) {
        for (const featureactivation::FeatureSpec &spec : featureactivation::features()) {
            if (spec.id != id)
                continue;
            return QStringList{spec.name, spec.desc,
                               spec.entryNames.join(QStringLiteral("、")),
                               spec.searchAliases.join(QStringLiteral(" "))}
                .join(QLatin1Char(' '));
        }
        return QString();
    };
    for (int page = 0; page < m_pages->count(); ++page) {
        auto *scroll = qobject_cast<QScrollArea *>(m_pages->widget(page));
        QWidget *body = scroll != nullptr ? scroll->widget() : m_pages->widget(page);
        if (body == nullptr)
            continue;
        QLabel *pageTitle = m_pages->widget(page)->findChild<QLabel *>(QStringLiteral("pageTitle"));
        if (pageTitle == nullptr)
            pageTitle = body->findChild<QLabel *>(QStringLiteral("settingsPageTitle"));
        const QString title = pageTitle != nullptr ? pageTitle->text() : QString();
        const QList<QFrame *> cards = body->findChildren<QFrame *>(QStringLiteral("settingsCard"));
        int autoId = 0;  // 页内唯一：此前每张卡重置导致后几张卡的匿名控件全被键冲突跳过
        for (QFrame *card : cards) {
            QStringList cardText{title};
            // 分区标题 / 组描述是卡片的兄弟（同挂在 section 容器下）。
            QWidget *sectionHost = card->parentWidget();
            if (sectionHost != nullptr) {
                for (QLabel *section :
                     sectionHost->findChildren<QLabel *>(QStringLiteral("sectionTitle"),
                                                         Qt::FindDirectChildrenOnly))
                    cardText << section->text();
                for (QLabel *desc :
                     sectionHost->findChildren<QLabel *>(QStringLiteral("sectionDescription"),
                                                         Qt::FindDirectChildrenOnly))
                    cardText << desc->text();
            }
            if (auto *section = card->findChild<QLabel *>(QStringLiteral("settingsSectionTitle")))
                cardText << section->text();
            // 组描述（标题下那句「这里是什么」）算进卡片文本：搜说明里的词也能到
            for (QLabel *desc : card->findChildren<QLabel *>(QStringLiteral("settingSectionDesc")))
                cardText << desc->text();
            for (QLabel *label : card->findChildren<QLabel *>(QStringLiteral("settingLabel")))
                cardText << label->text();
            for (QLabel *hint : card->findChildren<QLabel *>(QStringLiteral("settingHint"))) {
                // 「已修改」标记行里的小字不进索引（随控件值变，不是设置项）
                if (hint->parentWidget() != nullptr
                    && hint->parentWidget()->property("defaultMarkRow").toBool()) {
                    continue;
                }
                cardText << hint->text();
            }
            for (QWidget *widget : card->findChildren<QWidget *>()) {
                const QString objName = widget->objectName();
                if (objName == QLatin1String("settingsPageTitle")
                    || objName == QLatin1String("pageTitle")
                    || objName == QLatin1String("sectionTitle")
                    || objName == QLatin1String("sectionDescription")
                    || objName == QLatin1String("settingsSectionTitle")
                    || objName == QLatin1String("settingSectionDesc")
                    || objName == QLatin1String("settingHint")
                    || objName == QLatin1String("settingLabel")
                    || objName == QLatin1String("settingMarkRow")
                    || objName == QLatin1String("settingDefaultReset")
                    || widget->property("defaultMarkRow").toBool())
                    continue;
                const QString key = objName.isEmpty()
                                        ? QStringLiteral("auto_%1_%2").arg(page).arg(autoId++)
                                        : objName;
                if (m_searchWidgets.contains(key))
                    continue;
                const QString own = searchableWidgetText(widget);
                // C14：模块勾选框补入 FeatureSpec.search_aliases / desc / 对应入口，
                // 搜「OCR」「screenshot」「TTS」等口语词直接命中对应模块卡。
                QString extra;
                if (objName.startsWith(QStringLiteral("feature_"))) {
                    const QString fid = objName.mid(QStringLiteral("feature_").size());
                    if (m_featureChecks.contains(fid))
                        extra = QLatin1Char(' ') + featureText(fid);
                }
                const QString text = cardText.join(QLatin1Char(' ')) + QLatin1Char(' ') + own + extra;
                if (text.trimmed().isEmpty())
                    continue;
                m_searchWidgets.insert(key, widget);
                const QString fid = owningFeature(widget);
                if (!fid.isEmpty())
                    m_searchFeatureByKey.insert(key, fid);
                m_searchEntries.append({key, text, page, fid});
            }
        }
        // 功能模块激活卡不再包在 settingsCard 里（D91 跟业务页），单独按卡片索引，
        // 让搜索别名（看看屏幕 / OCR / 直播弹幕 …）仍能找到对应模块开关。
        const QList<QFrame *> allFrames = body->findChildren<QFrame *>();
        for (QFrame *frame : allFrames) {
            const QString obj = frame->objectName();
            if (!obj.startsWith(QStringLiteral("featureCard_")))
                continue;
            const QString fid = obj.mid(QStringLiteral("featureCard_").size());
            QStringList cardText{title};
            for (QLabel *label : frame->findChildren<QLabel *>())
                cardText << label->text();
            cardText << featureText(fid);
            for (QWidget *widget : frame->findChildren<QWidget *>()) {
                const QString objName = widget->objectName();
                if (objName.isEmpty() || objName.startsWith(QStringLiteral("featureCard_")))
                    continue;
                if (widget->property("defaultMarkRow").toBool())
                    continue;
                const QString key = objName;
                if (m_searchWidgets.contains(key))
                    continue;
                const QString own = searchableWidgetText(widget);
                if (own.trimmed().isEmpty())
                    continue;
                const QString text = cardText.join(QLatin1Char(' ')) + QLatin1Char(' ') + own;
                m_searchWidgets.insert(key, widget);
                m_searchFeatureByKey.insert(key, fid);
                m_searchEntries.append({key, text, page, fid});
            }
        }
    }
}

void SettingsDialog::showEvent(QShowEvent *event) {
    QDialog::showEvent(event);
#ifdef Q_OS_WIN
    // 句柄首次映射后再下一次 DWM 属性：某些系统在窗口未显示前设置会被重置。
    applySettingsNativeCaption(this, uitheme::paletteForTheme(m_theme));
#endif
}

bool SettingsDialog::eventFilter(QObject *watched, QEvent *event) {
    if (watched == m_searchEdit && event->type() == QEvent::KeyPress) {
        auto *key = static_cast<QKeyEvent *>(event);
        if (key->modifiers() == Qt::NoModifier || key->modifiers() == Qt::KeypadModifier) {
            if (key->key() == Qt::Key_Down || key->key() == Qt::Key_Return
                || key->key() == Qt::Key_Enter) {
                jumpToSearchMatch(1);
                return true;
            }
            if (key->key() == Qt::Key_Up) {
                jumpToSearchMatch(-1);
                return true;
            }
        }
    }
    return QDialog::eventFilter(watched, event);
}

void SettingsDialog::onSearchChanged(const QString &query) {
    for (QPointer<QWidget> widget : m_searchWidgets.values()) {
        if (widget)
            widget->setProperty("searchMatch", false);
    }
    // C14：命中未激活模块的设置键 → 重定向到该模块的功能卡（勾选框），
    // 不把用户丢到已经停用的死设置行上；卡片自身还因前置缺失被禁用时，
    // 再退到缺失的前置模块卡（用户能真正点开的那一项）。
    QStringList enabledFeatures;
    for (auto it = m_featureChecks.constBegin(); it != m_featureChecks.constEnd(); ++it) {
        if (it.value() != nullptr && it.value()->isChecked())
            enabledFeatures.append(it.key());
    }
    QStringList keys;
    QSet<QString> seen;
    for (const QString &rawKey : settingssearch::findMatches(m_searchEntries, query)) {
        QString target = rawKey;
        const QString fid = m_searchFeatureByKey.value(rawKey);
        auto check = m_featureChecks.value(fid, nullptr);
        if (check != nullptr && !check->isChecked()) {
            target = QStringLiteral("feature_") + fid;
            const QPointer<QWidget> targetWidget = m_searchWidgets.value(target);
            if (targetWidget != nullptr && !targetWidget->isEnabled()) {
                QStringList probeFeatures = enabledFeatures;
                if (!probeFeatures.contains(fid))
                    probeFeatures.append(fid);  // 让 blocked 解算评估这个未激活模块
                const auto blocked =
                    featureactivation::resolveDependenciesDetailed(probeFeatures).blocked;
                const QStringList missing = blocked.value(fid);
                if (!missing.isEmpty()) {
                    const QString prereq = QStringLiteral("feature_") + missing.first();
                    if (m_searchWidgets.contains(prereq))
                        target = prereq;
                }
            }
        }
        if (!seen.contains(target) && m_searchWidgets.contains(target)) {
            seen.insert(target);
            keys.append(target);
        }
    }
    m_searchMatchKeys = keys;
    m_searchIndex = -1;
    // 逐事件文案组默认折叠：只要命中组内任一项或组标题就自动展开，
    // 不依赖当前 jumpTo 落在哪一项上（否则首项命中组标题时组内仍是隐藏的）。
    if (m_phrasesToggle != nullptr && !m_phrasesToggle->isChecked()
        && m_phrasesBody != nullptr) {
        for (const QString &key : keys) {
            QWidget *candidate = m_searchWidgets.value(key).data();
            if (candidate == m_phrasesToggle || m_phrasesBody->isAncestorOf(candidate)) {
                m_phrasesToggle->setChecked(true);
                break;
            }
        }
    }
    // 节日自定义文案折叠组同样在搜索命中组内控件时自动展开。
    if (m_festivalFoldToggle != nullptr && !m_festivalFoldToggle->isChecked()
        && m_festivalFoldBody != nullptr) {
        for (const QString &key : keys) {
            QWidget *candidate = m_searchWidgets.value(key).data();
            if (candidate == m_festivalFoldToggle
                || m_festivalFoldBody->isAncestorOf(candidate)) {
                m_festivalFoldToggle->setChecked(true);
                break;
            }
        }
    }
    if (query.trimmed().isEmpty()) {
        m_searchStatus->clear();
        m_searchStatus->hide();
        return;
    }
    if (m_searchMatchKeys.isEmpty()) {
        m_searchStatus->setText(QStringLiteral("未找到匹配的设置"));
        m_searchStatus->show();
        return;
    }
    m_searchStatus->setText(QStringLiteral("找到 %1 项匹配设置（Enter / ↓ 下一项，↑ 上一项）")
                                .arg(m_searchMatchKeys.size()));
    m_searchStatus->show();
    jumpToSearchMatch(1);
}

void SettingsDialog::jumpToSearchMatch(int delta) {
    if (m_searchMatchKeys.isEmpty())
        return;
    const int count = m_searchMatchKeys.size();
    m_searchIndex = (m_searchIndex + delta + count) % count;
    const QString key = m_searchMatchKeys.at(m_searchIndex);
    QWidget *widget = m_searchWidgets.value(key).data();
    settingssearch::Entry entry;
    for (const settingssearch::Entry &item : m_searchEntries) {
        if (item.key == key) {
            entry = item;
            break;
        }
    }
    if (widget == nullptr)
        return;
    // 逐事件文案组默认折叠：搜索命中其中任一编辑框时自动展开（旧版同口径）。
    if (m_phrasesBody != nullptr && (widget == m_phrasesToggle || m_phrasesBody->isAncestorOf(widget))
        && m_phrasesToggle != nullptr && !m_phrasesToggle->isChecked())
        m_phrasesToggle->setChecked(true);
    // 节日自定义文案折叠组：搜索命中组内控件时自动展开。
    if (m_festivalFoldBody != nullptr
        && (widget == m_festivalFoldToggle || m_festivalFoldBody->isAncestorOf(widget))
        && m_festivalFoldToggle != nullptr && !m_festivalFoldToggle->isChecked())
        m_festivalFoldToggle->setChecked(true);
    for (QPointer<QWidget> item : m_searchWidgets.values()) {
        if (item)
            item->setProperty("searchMatch", false);
    }
    for (QWidget *p = widget; p != nullptr; p = p->parentWidget()) {
        if (auto *tabs = dynamic_cast<TabContainerWidget *>(p)) {
            tabs->activateFor(widget);
            break;
        }
    }
    widget->setProperty("searchMatch", true);
    widget->style()->unpolish(widget);
    widget->style()->polish(widget);
    m_sidebar->setCurrentRow(entry.page);
    m_pages->setCurrentIndex(entry.page);
    if (auto *scroll = qobject_cast<QScrollArea *>(m_pages->widget(entry.page)))
        scroll->ensureWidgetVisible(widget);
    widget->setFocus(Qt::ShortcutFocusReason);
    m_searchStatus->setText(QStringLiteral("找到 %1 项 · 第 %2/%3 项（Enter / ↓ 下一项，↑ 上一项）")
                                .arg(count).arg(m_searchIndex + 1).arg(count));
}

void SettingsDialog::onResetDefaults() {
    if (m_configFilePath.trimmed().isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("重置设置失败"),
                             QStringLiteral("无法确定配置文件路径，设置未重置。"));
        return;
    }
    QMessageBox box(this);
    box.setIcon(QMessageBox::Warning);
    box.setWindowTitle(QStringLiteral("重置设置"));
    box.setText(QStringLiteral("将重置设置为默认值（不可撤销）。"));
    box.setInformativeText(QStringLiteral(
        "保留：AI 对话密钥、每个桌宠的档案、活跃状态与会话历史。\n"
        "开机自启按默认关闭，设置窗口将随即关闭。"));
    auto *confirm = box.addButton(QStringLiteral("重置设置"), QMessageBox::DestructiveRole);
    auto *cancel = box.addButton(QStringLiteral("取消"), QMessageBox::RejectRole);
    box.setDefaultButton(cancel);
    box.setEscapeButton(cancel);
    box.exec();
    if (box.clickedButton() != confirm)
        return;
    if (!settingsio::writeDefaults(m_configFilePath, m_base)) {
        QMessageBox::warning(this, QStringLiteral("重置设置失败"),
                             QStringLiteral("配置未能写入磁盘，设置未重置。\n\n") + m_configFilePath);
        return;
    }
    if (AutoStart::isEnabled())
        AutoStart::disable();
    emit externalConfigReset();
    closeAfterExternalWrite();
}

void SettingsDialog::onExportConfig() {
    const QString path = QFileDialog::getSaveFileName(
        this, QStringLiteral("导出配置"), QStringLiteral("dsh-pet-config.json"),
        QStringLiteral("JSON (*.json);;所有文件 (*)"));
    if (path.isEmpty())
        return;
    if (!settingsio::exportConfig(m_base, path)) {
        QMessageBox::warning(this, QStringLiteral("导出配置失败"),
                             QStringLiteral("配置未能写入所选文件。\n\n") + path);
        return;
    }
}

void SettingsDialog::onImportConfig() {
    if (m_configFilePath.trimmed().isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("导入配置失败"),
                             QStringLiteral("无法确定配置文件路径，导入未生效。"));
        return;
    }
    const QString path = QFileDialog::getOpenFileName(
        this, QStringLiteral("导入配置"), QString(),
        QStringLiteral("JSON (*.json);;所有文件 (*)"));
    if (path.isEmpty())
        return;
    const settingsio::ReadResult result = settingsio::readImportFile(path);
    if (result.status == settingsio::ReadStatus::InvalidJson) {
        QMessageBox::warning(this, QStringLiteral("导入配置失败"),
                             QStringLiteral("所选文件不是有效的 JSON 配置。\n\n") + path);
        return;
    }
    if (result.status == settingsio::ReadStatus::NotObject) {
        QMessageBox::warning(this, QStringLiteral("导入配置失败"),
                             QStringLiteral("所选文件的顶层不是键值结构，不是本应用的配置文件。\n\n") + path);
        return;
    }
    if (result.status == settingsio::ReadStatus::NoKnownKeys) {
        QMessageBox::warning(this, QStringLiteral("导入配置失败"),
                             QStringLiteral("文件里没有可识别的配置项，未做任何修改。"));
        return;
    }
    if (result.status != settingsio::ReadStatus::Ok) {
        QMessageBox::warning(this, QStringLiteral("导入配置失败"),
                             QStringLiteral("无法读取所选文件。\n\n") + path);
        return;
    }
    QMessageBox box(this);
    box.setIcon(QMessageBox::Warning);
    box.setWindowTitle(QStringLiteral("导入配置"));
    box.setText(QStringLiteral("将导入 %1 项设置并覆盖当前同名项（不可撤销）。")
                    .arg(result.known.size()));
    box.setInformativeText(QStringLiteral(
        "只导入本应用认识的配置键，未知键与 version 忽略；"
        "导入后设置窗口将随即关闭，运行中的桌宠自动应用新值。"));
    auto *confirm = box.addButton(QStringLiteral("导入"), QMessageBox::DestructiveRole);
    auto *cancel = box.addButton(QStringLiteral("取消"), QMessageBox::RejectRole);
    box.setDefaultButton(cancel);
    box.setEscapeButton(cancel);
    box.exec();
    if (box.clickedButton() != confirm)
        return;
    const Config imported = settingsio::applyImported(m_base, result.known);
    QSaveFile file(m_configFilePath);
    if (!file.open(QIODevice::WriteOnly)
        || file.write(QJsonDocument(imported.toJson()).toJson(QJsonDocument::Indented)) < 0
        || !file.commit()) {
        QMessageBox::warning(this, QStringLiteral("导入配置失败"),
                             QStringLiteral("配置未能写入磁盘，导入未生效。\n\n") + m_configFilePath);
        return;
    }
    // 旧版导入后同步系统登录项（与重置同一口径：系统自启是 OS 侧状态）。
    if (imported.autostartWanted != AutoStart::isEnabled()) {
        const bool ok = imported.autostartWanted ? AutoStart::enable() : AutoStart::disable();
        if (!ok) {
            QMessageBox::warning(this, QStringLiteral("开机自启设置失败"),
                                 QStringLiteral("配置已导入，但写入系统开机自启失败。\n"
                                                "可在设置页「开机自动启动桌宠」重试。"));
        }
    }
    closeAfterExternalWrite();
}

bool SettingsDialog::selectPage(const QString &pageName) {
    const QString wanted = pageName.trimmed();
    if (wanted.isEmpty() || m_sidebar == nullptr)
        return false;
    for (int i = 0; i < m_sidebar->count(); ++i) {
        const QString label = m_sidebar->item(i)->text();
        if (label == wanted || label.contains(wanted) || wanted.contains(label)) {
            m_sidebar->setCurrentRow(i);
            return true;
        }
    }
    // 页内页签（如 桌宠 / 角色与素材）：切到所属侧栏页后再点对应页签。
    for (int i = 0; i < m_sidebar->count(); ++i) {
        QWidget *page = m_pages->widget(i);
        if (page == nullptr)
            continue;
        for (QPushButton *tab : page->findChildren<QPushButton *>(QStringLiteral("settingsTaskTab"))) {
            if (tab->text() == wanted) {
                m_sidebar->setCurrentRow(i);
                tab->click();
                return true;
            }
        }
    }
    return false;
}

void SettingsDialog::closeAfterExternalWrite() {
    emit externalConfigWritten();
    QDialog::reject();  // 不触发 accept()，避免用控件里的旧值覆盖刚写盘的配置
}

// ── 更新页（M4-T41，旧版 update_settings.UpdatePage 口径）──────────────────

void SettingsDialog::doProAddForeground() {
    if (m_proScreenAddBtn != nullptr) {
        m_proScreenAddBtn->setEnabled(true);
        m_proScreenAddBtn->setText(QStringLiteral("从当前前台窗口添加…"));
    }
    const auto info = ForegroundWindow::foregroundInfo();
    if (!info.has_value()) {
        QMessageBox::information(this, QStringLiteral("添加前台窗口"),
                                 QStringLiteral("未能检测到有效的前台窗口，请将目标软件置顶后再试。"));
        return;
    }
    const QString proc = info->process.trimmed();
    const QString title = info->title.trimmed();
    QMessageBox box(this);
    box.setWindowTitle(QStringLiteral("添加到白名单"));
    box.setText(QStringLiteral("检测到前台窗口：\n进程：%1\n标题：%2\n\n"
                               "要按哪种方式关注它？")
                    .arg(proc.isEmpty() ? QStringLiteral("（未知）") : proc,
                         title.isEmpty() ? QStringLiteral("（空）") : title));
    QPushButton *byProc = box.addButton(QStringLiteral("按软件（推荐）"), QMessageBox::AcceptRole);
    QPushButton *byTitle = box.addButton(QStringLiteral("按标题关键词"), QMessageBox::ActionRole);
    box.addButton(QMessageBox::Cancel);
    box.exec();
    QStringList lines;
    for (const QString &raw : m_proScreenWhitelist->toPlainText().split(QLatin1Char('\n'))) {
        const QString line = raw.trimmed();
        if (!line.isEmpty())
            lines.append(line);
    }
    if (box.clickedButton() == byProc && !proc.isEmpty()) {
        if (!lines.contains(proc))
            lines.append(proc);
    } else if (box.clickedButton() == byTitle && !title.isEmpty()) {
        const QString rule = QStringLiteral("title:*%1*").arg(title);
        if (!lines.contains(rule))
            lines.append(rule);
    } else {
        return;
    }
    m_proScreenWhitelist->setPlainText(lines.join(QLatin1Char('\n')));
}

void SettingsDialog::refreshPacks() {
    if (m_packsPanel != nullptr)
        m_packsPanel->refresh();
}

void SettingsDialog::setUpdateChecking(bool checking) {
    m_updateBusy = checking;
    if (checking)
        m_updateDownloading = false;
    if (m_updateCheck != nullptr)
        m_updateCheck->setEnabled(!checking);
    if (m_updateInstall != nullptr)
        m_updateInstall->setEnabled(!checking && m_updateCanInstall && !m_updateDownloading);
    if (m_updateProgress != nullptr && checking) {
        m_updateProgress->hide();
        m_updateProgress->setValue(0);
    }
    if (checking && m_updateStatus != nullptr)
        m_updateStatus->setText(QStringLiteral("正在检查更新…"));
}

void SettingsDialog::setUpdateResult(bool ok, bool newer, const QString &status,
                                     const QString &notes, bool installable, bool hasPage) {
    m_updateBusy = false;
    m_updateDownloading = false;
    m_updateCanInstall = ok && newer && installable;
    if (m_updateCheck != nullptr)
        m_updateCheck->setEnabled(true);
    if (m_updateInstall != nullptr)
        m_updateInstall->setEnabled(m_updateCanInstall);
    if (m_updatePage != nullptr)
        m_updatePage->setEnabled(hasPage);
    if (m_updateStatus != nullptr)
        m_updateStatus->setText(status);
    if (m_updateNotes != nullptr) {
        m_updateNotes->setText(notes.isEmpty() ? QStringLiteral("暂无版本说明。") : notes);
    }
    if (m_updateProgress != nullptr) {
        m_updateProgress->hide();
        m_updateProgress->setValue(0);
    }
}

void SettingsDialog::setUpdateDownloading() {
    m_updateBusy = true;
    m_updateDownloading = true;
    if (m_updateCheck != nullptr)
        m_updateCheck->setEnabled(false);
    if (m_updateInstall != nullptr)
        m_updateInstall->setEnabled(false);
    if (m_updatePage != nullptr)
        m_updatePage->setEnabled(false);
    if (m_updateProgress != nullptr) {
        m_updateProgress->setValue(0);
        m_updateProgress->setFormat(QStringLiteral("0%"));
        m_updateProgress->show();
    }
    if (m_updateStatus != nullptr)
        m_updateStatus->setText(QStringLiteral("正在下载更新…"));
}

void SettingsDialog::setUpdateProgress(qint64 received, qint64 total) {
    if (m_updateProgress == nullptr)
        return;
    if (total > 0) {
        const int percent = int(qMin<qint64>(100, received * 100 / total));
        m_updateProgress->setValue(percent);
        m_updateProgress->setFormat(QStringLiteral("%1 / %2 MB")
                                        .arg(received / 1048576.0, 0, 'f', 1)
                                        .arg(total / 1048576.0, 0, 'f', 1));
    } else {
        m_updateProgress->setValue(0);
        m_updateProgress->setFormat(
            QStringLiteral("已下载 %1 MB").arg(received / 1048576.0, 0, 'f', 1));
    }
}

void SettingsDialog::setUpdateFailed(const QString &message) {
    m_updateBusy = false;
    const bool wasDownloading = m_updateDownloading;
    m_updateDownloading = false;
    if (m_updateCheck != nullptr)
        m_updateCheck->setEnabled(true);
    if (m_updateInstall != nullptr)
        m_updateInstall->setEnabled(m_updateCanInstall);
    if (m_updatePage != nullptr)
        m_updatePage->setEnabled(true);
    if (m_updateProgress != nullptr && wasDownloading) {
        m_updateProgress->hide();
        m_updateProgress->setValue(0);
    }
    if (m_updateStatus != nullptr)
        m_updateStatus->setText(message);
}

void SettingsDialog::setUpdateInstalling() {
    m_updateBusy = true;
    m_updateDownloading = false;
    if (m_updateCheck != nullptr)
        m_updateCheck->setEnabled(false);
    if (m_updateInstall != nullptr)
        m_updateInstall->setEnabled(false);
    if (m_updatePage != nullptr)
        m_updatePage->setEnabled(false);
    if (m_updateProgress != nullptr) {
        m_updateProgress->hide();
        m_updateProgress->setValue(0);
    }
    if (m_updateStatus != nullptr)
        m_updateStatus->setText(QStringLiteral("安装器已启动，软件将关闭并自动重启。"));
}

}  // namespace pet
