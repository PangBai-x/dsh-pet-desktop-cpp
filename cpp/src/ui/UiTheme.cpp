// 角色主题与三处界面样式（M4-T11，用户裁定：右键菜单 / AI 对话窗 / 设置窗
// 二次元风格化 + 配色自适应角色——大肥鱼蓝白、小克橙白）。
//
// 口径：
// - manifest `theme_color` 有效（#rgb / #rrggbb）优先；否则按 id 映射
//   （dafeiyu→#4a90d9 蓝白、xiaoke→#F49B35 橙白），未知回落蓝白；
// - 深一档/浅一档由主色现算（QColor darker/lighter），不逐角色手调；
// - QMenu 圆角依赖 WA_TranslucentBackground（调用方设置，见 PetWindow::showContextMenu）；
// - 对话气泡为 widget 真圆角（QLabel + border-radius QSS），不再走 QTextDocument。

#include "ui/UiTheme.h"

#include <QColor>
#include <QFont>
#include <QGuiApplication>
#include <QPalette>
#include <QHash>
#include <QStringList>

#include <algorithm>
#include <cmath>

namespace pet::uitheme {

namespace {

QColor mixColor(const QColor &a, const QColor &b, double t)
{
    const double w = qBound(0.0, t, 1.0);
    return QColor::fromRgbF(a.redF() * (1.0 - w) + b.redF() * w,
                            a.greenF() * (1.0 - w) + b.greenF() * w,
                            a.blueF() * (1.0 - w) + b.blueF() * w);
}

double linearChannel(int value)
{
    const double c = value / 255.0;
    return c <= 0.03928 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
}

double relativeLuminance(const QColor &color)
{
    return 0.2126 * linearChannel(color.red()) + 0.7152 * linearChannel(color.green())
           + 0.0722 * linearChannel(color.blue());
}

double contrastRatio(const QColor &a, const QColor &b)
{
    const double la = relativeLuminance(a);
    const double lb = relativeLuminance(b);
    const double lighter = qMax(la, lb);
    const double darker = qMin(la, lb);
    return (lighter + 0.05) / (darker + 0.05);
}

/// 把主色调整到在 bg 上达到至少 minRatio 的对比度（保证橙白主题按钮/文字也清晰可读）。
QColor ensureContrast(const QColor &base, const QColor &bg, double minRatio)
{
    if (!base.isValid())
        return base;
    if (contrastRatio(base, bg) >= minRatio)
        return base;
    const QColor black(Qt::black);
    const QColor white(Qt::white);
    const QColor target = contrastRatio(black, bg) >= contrastRatio(white, bg) ? black : white;
    double low = 0.0;
    double high = 1.0;
    for (int i = 0; i < 24; ++i) {
        const double mid = (low + high) / 2.0;
        if (contrastRatio(mixColor(base, target, mid), bg) >= minRatio)
            high = mid;
        else
            low = mid;
    }
    return mixColor(base, target, high);
}

bool isValidHexColor(const QString &value) {
    const QString trimmed = value.trimmed();
    if (!trimmed.startsWith(QLatin1Char('#')))
        return false;
    const int len = trimmed.size() - 1;
    if (len != 3 && len != 6)
        return false;
    for (const QChar ch : trimmed.mid(1)) {
        if (!ch.isLetterOrNumber())
            return false;
        const ushort code = ch.toUpper().unicode();
        if (!((code >= '0' && code <= '9') || (code >= 'A' && code <= 'F')))
            return false;
    }
    return true;
}

Theme derivedTheme(const QString &accent, const QString &displayName) {
    QColor base(accent.trimmed());
    if (!base.isValid())
        base = QColor(QStringLiteral("#4a90d9"));
    Theme theme;
    theme.accent = base.name();
    theme.accentDark = ensureContrast(base, QColor(QStringLiteral("#ffffff")), 4.5).name();
    theme.accentSoft = mixColor(QColor(QStringLiteral("#ffffff")), base, 0.18).name();
    theme.displayName = displayName;
    return theme;
}

/// 统一把旧 QSS 里硬编码的颜色按语义替换成主题色板（保留原布局与规则顺序）。
void recolorCss(QString &css, const QList<QPair<QStringList, QString>> &rules)
{
    for (const auto &rule : rules) {
        for (const QString &oldColor : rule.first) {
            if (!css.contains(oldColor))
                continue;
            css.replace(oldColor, rule.second);
        }
    }
}

}  // namespace

ThemePalette paletteForTheme(const Theme &theme)
{
    QColor accent(theme.accent.trimmed());
    if (!accent.isValid() || theme.accent.trimmed().isEmpty())
        accent = QColor(QStringLiteral("#4a90d9"));
    const QColor white(QStringLiteral("#ffffff"));
    const QColor black(QStringLiteral("#000000"));
    ThemePalette p;
    p.accent = accent.name();
    p.accentStrong = ensureContrast(accent, white, 4.5).name();
    p.accentHover = mixColor(QColor(p.accentStrong), black, 0.14).name();
    p.accentSoft = mixColor(white, accent, 0.18).name();
    p.accentSoftStrong = mixColor(white, accent, 0.30).name();
    p.accentBorder = mixColor(white, accent, 0.48).name();
    p.accentDisabled = mixColor(white, accent, 0.42).name();
    p.accentMuted = mixColor(QColor(p.accentStrong), white, 0.20).name();
    p.bg = mixColor(white, accent, 0.045).name();
    p.surface = QStringLiteral("#ffffff");
    p.surfaceAlt = mixColor(white, accent, 0.095).name();
    p.surfaceAlt2 = mixColor(white, accent, 0.16).name();
    p.surfaceHover = mixColor(white, accent, 0.22).name();
    p.surfaceSelected = mixColor(white, accent, 0.32).name();
    p.wash = mixColor(white, accent, 0.055).name();
    p.bubbleUser = mixColor(white, accent, 0.16).name();
    p.border = mixColor(white, accent, 0.25).name();
    p.borderStrong = mixColor(white, accent, 0.44).name();
    p.borderSoft = mixColor(white, accent, 0.12).name();
    p.ink = mixColor(QColor(QStringLiteral("#1c2431")), accent, 0.10).name();
    p.inkSoft = mixColor(QColor(QStringLiteral("#475468")), accent, 0.12).name();
    p.inkMuted = mixColor(QColor(QStringLiteral("#748196")), accent, 0.12).name();
    p.inkFaint = mixColor(QColor(QStringLiteral("#9aa7b9")), accent, 0.10).name();
    p.inkDisabled = mixColor(QColor(QStringLiteral("#b8c2d1")), accent, 0.08).name();

    p.darkBg = mixColor(QColor(QStringLiteral("#12161f")), accent, 0.10).name();
    p.darkSurface = mixColor(QColor(QStringLiteral("#1a1f2a")), accent, 0.09).name();
    p.darkSurfaceAlt = mixColor(QColor(QStringLiteral("#151a24")), accent, 0.09).name();
    p.darkHover = mixColor(QColor(QStringLiteral("#252d3b")), accent, 0.20).name();
    p.darkSelected = mixColor(QColor(QStringLiteral("#2b3647")), accent, 0.30).name();
    p.darkBorder = mixColor(QColor(QStringLiteral("#2c3544")), accent, 0.18).name();
    p.darkBorderSoft = mixColor(QColor(QStringLiteral("#232b38")), accent, 0.14).name();
    p.darkBorderStrong = mixColor(QColor(QStringLiteral("#3d495c")), accent, 0.24).name();
    p.darkInput = mixColor(QColor(QStringLiteral("#1c2330")), accent, 0.12).name();
    p.darkText = mixColor(QColor(QStringLiteral("#eef2f8")), accent, 0.05).name();
    p.darkTextSoft = mixColor(QColor(QStringLiteral("#c8d1df")), accent, 0.08).name();
    p.darkMuted = mixColor(QColor(QStringLiteral("#9aa6b8")), accent, 0.10).name();
    p.darkFaint = mixColor(QColor(QStringLiteral("#6d798c")), accent, 0.08).name();
    p.darkAccent = ensureContrast(mixColor(accent, white, 0.35), QColor(p.darkSurface), 4.5).name();
    p.darkAccentSoft = mixColor(QColor(p.darkSurface), accent, 0.28).name();
    p.darkScroll = mixColor(QColor(QStringLiteral("#4d596c")), accent, 0.12).name();
    p.darkScrollHover = mixColor(QColor(QStringLiteral("#6a778b")), accent, 0.12).name();
    return p;
}

Theme themeForCharacter(const QString &characterId, const QString &manifestThemeColor,
                        const QString &displayName) {
    if (isValidHexColor(manifestThemeColor))
        return derivedTheme(manifestThemeColor.trimmed(), displayName);
    if (characterId == QLatin1String("xiaoke"))
        return derivedTheme(QStringLiteral("#F49B35"), displayName);
    return derivedTheme(QStringLiteral("#4a90d9"), displayName);  // dafeiyu / 未知角色 → 蓝白
}

QString menuStyleSheet(const Theme &theme) {
    return menuStyleSheet(theme, pet::MenuAppearance::defaults(), false);
}

QString menuStyleSheet(const Theme &theme, const pet::MenuAppearance &appearance,
                       bool systemDark) {
    const int radius = qBound(6, appearance.cornerRadius, 18);
    const int fontSize = qBound(10, appearance.uiFontSize, 18);
    // R79：两套菜单（托盘 / 右键）统一收紧行高与内边距（原 2/3/5 与 3/4/6）。
    const int vPad = appearance.density == QLatin1String("compact")
                         ? 1
                         : (appearance.density == QLatin1String("spacious") ? 4 : 2);
    const int sepMargin = appearance.density == QLatin1String("compact")
                              ? 2
                              : (appearance.density == QLatin1String("spacious") ? 5 : 3);
    const double opacity = qBound(0.72, appearance.opacity, 1.0);
    const ThemePalette pal = paletteForTheme(theme);

    auto rgbaOf = [opacity](const QString &hex) -> QString {
        const QColor color(hex);
        if (!color.isValid())
            return hex;
        return QStringLiteral("rgba(%1, %2, %3, %4)")
            .arg(color.red())
            .arg(color.green())
            .arg(color.blue())
            .arg(qRound(opacity * 255.0));
    };

    if (appearance.theme == QLatin1String("theme")) {
        // 角色主题菜单：白底大圆角卡片 + 主题色描边 + 主题色悬停；图标描边也用主题色，
        // 蓝白 / 橙白一眼可辨。圆角/密度/字号/透明按外观微调。
        const QString background = appearance.translucent
                                       ? rgbaOf(QStringLiteral("#ffffff"))
                                       : QStringLiteral("#ffffff");
        const QString hoverBg = appearance.translucent
                                    ? rgbaOf(pal.accentSoft)
                                    : pal.accentSoft;
        return QStringLiteral(
                   "QMenu { background: %1; border: 1px solid %2; border-radius: %5px;"
                   "        padding: %6px 4px; icon-size: 16px; }"
                   "QMenu::item { padding: %7px 22px %7px 16px; border-radius: 8px;"
                   "              margin: 1px 3px; color: %9; font-size: %8px; }"
                   "QMenu::item:selected { background: %3; color: %4; }"
                   "QMenu::item:disabled { color: %10; }"
                   "QMenu::icon { padding-left: 4px; }"
                   "QMenu::indicator { width: 1px; height: 1px; image: none; }"
                   "QMenu::separator { height: 1px; background: %11; margin: %12px 8px; }"
                   "QMenu::right-arrow { width: 6px; height: 10px; margin-right: 6px; }")
            .arg(background, pal.accentBorder, hoverBg, pal.accentStrong)
            .arg(radius)
            .arg(vPad + 3)
            .arg(vPad + 4)
            .arg(fontSize)
            .arg(pal.ink)
            .arg(pal.inkDisabled)
            .arg(pal.border)
            .arg(sepMargin + 1);
    }

    // 浅色 / 深色 / 跟随系统：底色/文字仍按外观配置，但悬停与描边默认带角色主题色
    // （用户改过悬停色则尊重其自定义，旧版自定义配色不丢）。
    const bool dark = appearance.theme == QLatin1String("dark")
                      || (appearance.theme == QLatin1String("system") && systemDark);
    const pet::MenuAppearance defaults;
    const QString backgroundHex = dark ? appearance.darkBackground : appearance.lightBackground;
    const QString foreground = dark ? appearance.darkForeground : appearance.lightForeground;
    QString hover = dark ? appearance.darkHover : appearance.lightHover;
    if (hover == (dark ? defaults.darkHover : defaults.lightHover))
        hover = dark ? pal.darkSelected : pal.accentSoft;
    const QString selectedText = dark ? QStringLiteral("#ffffff") : pal.accentStrong;
    const QString separator = dark ? pal.darkBorder : pal.border;
    const QString disabled = dark ? pal.darkFaint : pal.inkFaint;
    const QString border = dark ? pal.darkBorderStrong : pal.accentBorder;
    const QString background =
        appearance.translucent ? rgbaOf(backgroundHex) : backgroundHex;
    const QString hoverBg = (appearance.translucent && hover.startsWith(QLatin1Char('#')))
                                ? rgbaOf(hover)
                                : hover;
    const QString fontStack = appearance.uiFont == QLatin1String("system")
                                  ? QStringLiteral("\"Microsoft YaHei UI\"")
                                  : QStringLiteral("\"%1\"").arg(appearance.uiFont);
    return QStringLiteral(
               "QMenu { background-color: %1; color: %2; border: 1px solid %12;"
               "        border-radius: %3px; padding: 5px;"
               "        font-family: %4; font-size: %5px; icon-size: 16px; }"
               "QMenu::item { min-height: 16px; padding: %6px 24px %6px 11px;"
               "              margin: 0; border: none; border-radius: 8px; }"
               "QMenu::item:selected { background-color: %7; color: %8; }"
               "QMenu::item:disabled { color: %9; }"
               "QMenu::icon { left: 7px; }"
               "QMenu::indicator { width: 1px; height: 1px; image: none; }"
               "QMenu::separator { height: 1px; background: %10; margin: %11px 4px; }"
               "QMenu::right-arrow { width: 6px; height: 10px; margin-right: 8px; }"
               "QMenu::scroller { height: 18px; background: %1; }")
        .arg(background, foreground)
        .arg(radius)
        .arg(fontStack)
        .arg(fontSize)
        .arg(vPad)
        .arg(hoverBg, selectedText, disabled, separator)
        .arg(sepMargin)
        .arg(border);
}

QFont menuFont(const pet::MenuAppearance &appearance) {
    QFont font = QGuiApplication::font();
    if (appearance.uiFont != QLatin1String("system") && !appearance.uiFont.isEmpty())
        font.setFamily(appearance.uiFont);
    font.setPixelSize(qBound(10, appearance.uiFontSize, 18));
    return font;
}

QString dialogStyleSheet(const Theme &theme) {
    return QStringLiteral(
               // 底座：浅灰白整窗 + 白卡片分组 + 主题色点缀
               "QDialog, QWidget#chatRoot { background: #f4f6fb; }"
               "QGroupBox { background: #ffffff; border: 1px solid #e3e8f1;"
               "            border-radius: 12px; margin-top: 12px; padding: 14px 12px 10px 12px;"
               "            font-size: 13px; font-weight: 600; color: %2; }"
               "QGroupBox::title { subcontrol-origin: margin; left: 12px; padding: 0 6px;"
               "                   color: %2; }"
               "QLabel { color: #3d4350; font-size: 13px; }"
               "QLineEdit, QPlainTextEdit, QSpinBox, QDoubleSpinBox, QComboBox {"
               "    background: #ffffff; border: 1px solid #d9dfeb; border-radius: 8px;"
               "    padding: 4px 8px; color: #2c313a; selection-background-color: %2; }"
               "QLineEdit:focus, QPlainTextEdit:focus, QSpinBox:focus,"
               "QDoubleSpinBox:focus, QComboBox:focus { border: 1px solid %1; }"
               "QComboBox::drop-down { border: none; width: 22px; }"
               "QComboBox QAbstractItemView { background: #ffffff;"
               "    border: 1px solid #d9dfeb; selection-background-color: %2;"
               "    selection-color: #ffffff; }"
               "QPushButton { background: #ffffff; border: 1px solid #d9dfeb;"
               "              border-radius: 8px; padding: 5px 14px; color: #3d4350;"
               "              font-size: 13px; }"
               "QPushButton:hover { background: #eef2f9; border: 1px solid %1;"
               "                    color: %2; }"
               "QPushButton:pressed { background: %3; }"
               "QCheckBox { color: #3d4350; spacing: 6px; }"
               "QCheckBox::indicator { width: 16px; height: 16px; }"
               "QScrollBar:vertical { background: transparent; width: 8px; margin: 2px; }"
               "QScrollBar::handle:vertical { background: #cfd6e4; border-radius: 4px;"
               "                              min-height: 30px; }"
               "QScrollBar::handle:vertical:hover { background: %1; }"
               "QScrollBar::add-line, QScrollBar::sub-line { height: 0; }")
        .arg(theme.accent, theme.accentDark, theme.accentSoft);
}

QString settingsStyleSheet(const Theme &theme) {
    // 旧版 pet/settings_theme_qss.py 1:1 移植（浅色底 + 深色覆盖，跟随系统深浅）。
    static const QString kLight = QStringLiteral(R"QSS(
QDialog {
    background: #fcfcfd;
    color: #202020;
    font-family: "SF Pro Text", ".AppleSystemUIFont", "PingFang SC", "Segoe UI", sans-serif;
    font-size: 13px;
}
QFrame#sidebarPane {
    background: #f7f7f8;
    border: none;
    border-right: 1px solid #e3e5e8;
}
QStackedWidget { background: #fcfcfd; }
QWidget#aiSettingsContent { background: transparent; }
QLineEdit#settingsSearch {
    min-height: 30px;
    padding: 0 8px;
    background: #f0f1f3;
    border: 1px solid transparent;
    border-radius: 15px;
    color: #202020;
}
QLineEdit#settingsSearch:focus {
    border: 2px solid #0a84ff;
    padding: 0 7px;
}
QPushButton#saveAndExit {
    min-height: 28px;
    padding: 2px 8px;
    text-align: left;
    background: transparent;
    border: none;
    border-radius: 8px;
    font-weight: 500;
}
QPushButton#saveAndExit:hover { background: #e9eaec; }
QLabel#searchStatus {
    padding: 0 5px;
    color: #777b80;
    font-size: 11px;
}
QLabel#settingsVersion { color: #8a8f96; font-size: 11px; padding-top: 4px; }
QFrame#updateStatusCard, QFrame#updateNotesCard { background: #ffffff; border: 1px solid #e2e4e8; border-radius: 12px; }
QLabel#updateCurrentVersion, QLabel#updateNotesTitle { color: #202124; font-weight: 600; }
QLabel#updateStatus, QLabel#updateIntro, QLabel#updateNotes { color: #62676d; }
QListWidget#settingsSidebar {
    background: transparent;
    border: none;
    outline: none;
    font-size: 13px;
    font-weight: 500;
}
QListWidget#settingsSidebar::item {
    min-height: 26px;
    padding: 4px 10px;
    border-radius: 9px;
    color: #4e4e4e;
}
QListWidget#settingsSidebar::item:hover {
    /* 悬停只是提示：贴向侧栏底色（#f7f7f8），不再和「已选中」(#e3e5e8) 抢同一档灰度。
       原先 #eceef1 与选中态只差 9/255，悬停行看起来就像被选中的那一行。 */
    background: #f1f2f4;
    color: #202020;
}
QWidget#settingsTaskTabBar {
    background: #f0f1f3;
    border: none;
    border-radius: 8px;
}
QPushButton#settingsTaskTab {
    min-height: 32px;
    padding: 0 16px;
    font-size: 13px;
    background: transparent;
    border: 1px solid transparent;
    border-radius: 6px;
    color: #60646a;
}
QPushButton#settingsTaskTab:hover { background: #e5e7ea; color: #202020; }
QPushButton#settingsTaskTab:checked {
    background: #ffffff;
    border-color: #d6d9de;
    color: #202020;
    font-weight: 600;
}
QPushButton#settingsTaskTab:focus { border: 2px solid #0a84ff; }
QListWidget#settingsSidebar::item:selected {
    background: #e3e5e8;
    color: #171717;
    /* 选中指示：3px 强调色左条（蓝色保留给选中，见视觉规范；色值由
       SETTINGS_SELECTION_ACCENT 现算，浅色档为对比度压深过一档）。左侧内边距同步减 3px，
       文字位置与未选中行逐像素一致，选中时不会左右跳。声明顺序在 :hover 之后——悬停
       已选中行时仍按选中态画（同特异性下后者覆盖）。 */
    border-left: 3px solid @selection-accent@;
    padding-left: 7px;
}
QLabel#pageTitle {
    font-size: 22px;
    font-weight: 600;
    color: #171717;
}
QLabel#sectionTitle {
    font-size: 15px;
    font-weight: 600;
    padding-top: 6px;
    color: #2b2b2b;
}
QLabel#sectionDescription {
    font-size: 12px;
    color: #8a8d93;
}
QFrame#settingsCard {
    background: #ffffff;
    border: 1px solid #e2e4e8;
    border-radius: 12px;
}
QFrame#cardSeparator {
    background: #eceef1;
    border: none;
    margin-left: 14px;
    margin-right: 14px;
}
QLabel#settingLabel {
    font-size: 13px;
    font-weight: 500;
    color: #252525;
}
QLabel#settingHint {
    font-size: 12px;
    font-weight: 400;
    color: #777777;
}
QLabel#settingLabel:disabled, QLabel#settingHint:disabled { color: #a6a8ac; }
SettingRow[searchMatch="true"], AuthorRow[searchMatch="true"] {
    background: #eaf3ff;
    border-radius: 8px;
}
QScrollArea#settingsScroll, QScrollArea#settingsScroll > QWidget > QWidget {
    background: transparent;
}
QLabel#quickLaunchCount, QLabel#menuLayoutEditorLabel, QLabel#menuLayoutPreviewLabel,
QLabel#menuLayoutEditorHint {
    color: #6f7378;
    font-size: 12px;
    font-weight: 500;
    padding-left: 2px;
}
QLabel#quickLaunchName { color: #252525; font-size: 13px; font-weight: 500; }
QLabel#quickLaunchDetail { color: #777777; font-size: 11px; }
QLabel#quickLaunchEmpty {
    color: #777777;
    background: #fbfbfb;
    border: 1px dashed #d9d9d9;
    border-radius: 8px;
}
QListWidget#quickLaunchList {
    background: #fbfbfb;
    border: 1px solid #d9d9d9;
    border-radius: 8px;
    outline: none;
    padding: 3px;
}
QListWidget#quickLaunchList::item {
    min-height: 30px;
    padding: 3px 7px;
    border-radius: 6px;
}
QListWidget#quickLaunchList::item:selected { background: #e8e8e8; color: #202020; }
QLabel#menuLayoutEditorHint { font-weight: 400; }
QFrame#menuLayoutEditorPanel, QFrame#menuLayoutPreviewPanel {
    background: #fbfbfc;
    border: 1px solid #e2e4e8;
    border-radius: 10px;
}
QFrame#imagePreviewDrawer {
    background: #ffffff;
    border: none;
    border-left: 1px solid #d9dce1;
}
QScrollArea#imagePreviewScroll, QScrollArea#imagePreviewScroll > QWidget > QWidget,
QWidget#imageMasonryFlow { background: transparent; }
QLabel#imagePreviewTitle { color: #202124; font-size: 16px; font-weight: 600; }
QLabel#imagePreviewCount, QLabel#imagePreviewPath { color: #777b80; font-size: 11px; }
QLabel#imagePreviewEmpty { color: #777b80; }
QPushButton#imagePreviewClose { background: transparent; border: none; font-size: 20px; }
QPushButton#imagePreviewClose:hover { background: #eceef1; }
QTreeWidget#menuLayoutTree, QTreeWidget#menuLayoutPreview {
    background: #ffffff;
    border: 1px solid #e2e4e8;
    border-radius: 10px;
    outline: none;
    padding: 4px;
}
QTreeWidget#menuLayoutTree::item, QTreeWidget#menuLayoutPreview::item {
    min-height: 28px;
    padding: 1px 5px;
    border-radius: 6px;
}
QTreeWidget#menuLayoutTree::item:hover { background: #f4f5f6; }
QTreeWidget#menuLayoutTree::item:selected {
    background: #e9eef5;
    color: #202020;
}
QTreeWidget#menuLayoutPreview::item:hover { background: transparent; }
QTreeWidget#menuLayoutTree QHeaderView::section {
    min-height: 28px;
    padding: 0 8px;
    background: #f7f7f8;
    border: none;
    border-bottom: 1px solid #e8e9ec;
    color: #6f7378;
    font-size: 12px;
    font-weight: 500;
}
QMenu {
    background: #ffffff;
    color: #202020;
    border: 1px solid #d7d9dd;
    border-radius: 8px;
    padding: 4px;
}
QMenu::item { min-height: 26px; padding: 2px 24px 2px 10px; border-radius: 6px; }
QMenu::item:selected { background: #edf2f7; }
QMenu::item:disabled { color: #a6a8ac; }
QPushButton {
    min-height: 26px;
    padding: 1px 12px;
    background: #ffffff;
    border: 1px solid #d0d0d0;
    border-radius: 7px;
    font-weight: 500;
}
QPushButton:hover { background: #f0f0f0; }
QPushButton:focus {
    border: 2px solid #0a84ff;
    padding: 0 11px;
}
QPushButton[settingsMenuButton="true"] { padding-right: 26px; }
QPushButton[settingsMenuButton="true"]:focus { padding-right: 25px; }
QPushButton#advancedSectionToggle {
    min-height: 40px;
    padding: 0 38px 0 14px;
    text-align: left;
    background: #ffffff;
    border: 1px solid #e2e4e8;
    border-radius: 10px;
    color: #252525;
    font-size: 13px;
    font-weight: 600;
}
QPushButton#advancedSectionToggle:hover { background: #f7f7f8; border-color: #d7d9dd; }
QPushButton#advancedSectionToggle:focus { border: 2px solid #0a84ff; }
QToolButton#dialoguePhrasesGroupToggle {
    min-height: 38px;
    padding: 0 12px;
    text-align: left;
    background: #ffffff;
    border: 1px solid #e2e4e8;
    border-radius: 10px;
    color: #252525;
    font-weight: 600;
}
QToolButton#dialoguePhrasesGroupToggle:hover { background: #f7f7f8; border-color: #d7d9dd; }
QLabel#disclosureChevron { color: #777b80; font-size: 18px; background: transparent; }
)QSS");
    static const QString kLightPatch = QStringLiteral(R"QSS(
        QPushButton { color: #202020; }
        QToolButton { color: #202020; }
        QCheckBox, QRadioButton, QComboBox, QListWidget, QTreeWidget, QTableView { color: #202020; }
)QSS");
    static const QString kDarkOverride = QStringLiteral(R"QSS(
QDialog { background: #202024; color: #e4e4e9; }
QFrame#sidebarPane { background: #26262b; border-right: 1px solid #34343a; }
QLabel#settingsVersion { color: #92929b; font-size: 11px; padding-top: 4px; }
QFrame#updateStatusCard, QFrame#updateNotesCard { background: #2a2a30; border: 1px solid #3a3a42; border-radius: 12px; }
QLabel#updateCurrentVersion, QLabel#updateNotesTitle { color: #f0f0f5; font-weight: 600; }
QLabel#updateStatus, QLabel#updateIntro, QLabel#updateNotes { color: #a8a8b0; }
QStackedWidget { background: #202024; }
QLineEdit#settingsSearch { background: #2e2e35; color: #e4e4e9; }
QPushButton#saveAndExit { color: #e4e4e9; }
QPushButton#saveAndExit:hover { background: #33333c; }
QListWidget#settingsSidebar::item { color: #b8b8c0; }
QListWidget#settingsSidebar::item:hover { background: #2e2e36; color: #f0f0f5; }
/* 选中指示：3px 强调色左条（蓝色保留给选中，见视觉规范；色值由
   SETTINGS_SELECTION_ACCENT 现算，浅色档为对比度压深过一档）。左侧内边距同步减 3px，
   文字位置与未选中行逐像素一致，选中时不会左右跳。声明顺序在 :hover 之后——悬停
   已选中行时仍按选中态画（同特异性下后者覆盖）。 */
QListWidget#settingsSidebar::item:selected {
    background: #3a3a46;
    color: #ffffff;
    border-left: 3px solid @selection-accent@;
    padding-left: 7px;
}
QWidget#settingsTaskTabBar {
    background: #292930;
    border: none;
    border-radius: 8px;
}
QPushButton#settingsTaskTab {
    min-height: 32px;
    padding: 0 16px;
    font-size: 13px;
    background: transparent;
    border: 1px solid transparent;
    border-radius: 6px;
    color: #aaaab3;
}
QPushButton#settingsTaskTab:hover { background: #33333b; color: #f0f0f5; }
QPushButton#settingsTaskTab:checked {
    background: #41414b;
    border-color: #50505b;
    color: #ffffff;
    font-weight: 600;
}
QPushButton#settingsTaskTab:focus { border: 2px solid #0a84ff; }
QLabel#pageTitle { color: #f0f0f5; }
QLabel#sectionTitle { color: #d8d8e0; }
QLabel#sectionDescription { color: #8e8e97; }
QFrame#settingsCard { background: #2a2a30; border: 1px solid #3a3a42; }
QFrame#cardSeparator { background: #33333a; }
QLabel#settingLabel { color: #e0e0e6; }
QLabel#settingHint { color: #9a9aa3; }
QLabel#quickLaunchName { color: #e0e0e6; }
QLabel#quickLaunchDetail, QLabel#quickLaunchCount, QLabel#quickLaunchEmpty,
QLabel#menuLayoutEditorLabel, QLabel#menuLayoutPreviewLabel,
QLabel#menuLayoutEditorHint { color: #a8a8b0; }
QLabel#quickLaunchEmpty { background: #26262c; border-color: #3c3c44; }
QFrame#menuLayoutEditorPanel, QFrame#menuLayoutPreviewPanel {
    background: #26262c; border: 1px solid #3c3c44; border-radius: 10px;
}
QFrame#imagePreviewDrawer {
    background: #242429; border: none; border-left: 1px solid #44444d;
}
QScrollArea#imagePreviewScroll, QScrollArea#imagePreviewScroll > QWidget > QWidget,
QWidget#imageMasonryFlow { background: transparent; }
QLabel#imagePreviewTitle { color: #f0f0f5; font-size: 16px; font-weight: 600; }
QLabel#imagePreviewCount, QLabel#imagePreviewPath { color: #9999a2; }
QLabel#imagePreviewEmpty { color: #9999a2; }
QPushButton#imagePreviewClose { background: transparent; border: none; font-size: 20px; }
QPushButton#imagePreviewClose:hover { background: #393940; }
QLabel#settingLabel:disabled, QLabel#settingHint:disabled { color: #66666e; }
SettingRow[searchMatch="true"], AuthorRow[searchMatch="true"] { background: #2c3a4e; }
QListWidget#quickLaunchList { background: #26262c; border: 1px solid #3c3c44; }
QListWidget#quickLaunchList::item:selected { background: #3a3a46; color: #ffffff; }
QTreeWidget#menuLayoutTree, QTreeWidget#menuLayoutPreview {
    background: #2a2a30;
    border-color: #3a3a42;
}
QTreeWidget#menuLayoutTree::item:hover { background: #303036; }
QTreeWidget#menuLayoutTree::item:selected { background: #3a3a46; color: #ffffff; }
QTreeWidget#menuLayoutTree QHeaderView::section {
    background: #303036;
    border-bottom-color: #404048;
    color: #a8a8b0;
}
QLabel#menuLayoutPreviewLabel { color: #a8a8b0; }
QMenu { background: #2a2a30; color: #e4e4e9; border: 1px solid #45454f; }
QMenu::item:selected { background: #3a3a46; }
QPushButton { background: #3a3a42; border: 1px solid #4a4a54; color: #e4e4e9; }
QPushButton:hover { background: #44444e; }
QPushButton#advancedSectionToggle {
    min-height: 40px; padding: 0 38px 0 14px; text-align: left;
    background: #2a2a30; border: 1px solid #3a3a42; border-radius: 10px;
    color: #e4e4e9; font-size: 13px; font-weight: 600;
}
QPushButton#advancedSectionToggle:hover { background: #303036; border-color: #45454d; }
QPushButton#advancedSectionToggle:focus { border: 2px solid #0a84ff; }
QToolButton#dialoguePhrasesGroupToggle {
    min-height: 38px;
    padding: 0 12px;
    text-align: left;
    background: #2a2a30;
    border: 1px solid #3a3a42;
    border-radius: 10px;
    color: #e4e4e9;
    font-weight: 600;
}
QToolButton#dialoguePhrasesGroupToggle:hover { background: #303036; border-color: #45454d; }
QLabel#disclosureChevron { color: #a8a8b0; font-size: 18px; background: transparent; }
QToolButton { color: #e4e4e9; }
QCheckBox, QRadioButton, QComboBox, QListWidget, QTreeWidget, QTableView { color: #e4e4e9; }
)QSS");
    static const QString kBrowser = QStringLiteral(R"QSS(
QLineEdit, QSpinBox, QDoubleSpinBox, QPlainTextEdit {
    background: #ffffff;
    color: #202124;
    border: 1px solid #cfd4da;
    border-radius: 7px;
    padding: 4px 8px;
    selection-background-color: #0a84ff;
    selection-color: #ffffff;
}
QLineEdit, QSpinBox, QDoubleSpinBox { min-height: 20px; }
QLineEdit:hover, QSpinBox:hover, QDoubleSpinBox:hover, QPlainTextEdit:hover {
    border-color: #aeb6c0;
}
QLineEdit:focus, QSpinBox:focus, QDoubleSpinBox:focus, QPlainTextEdit:focus {
    border: 2px solid #0a84ff;
    padding: 3px 7px;
}
QSpinBox::up-button, QDoubleSpinBox::up-button {
    width: 18px;
    border: none;
    border-left: 1px solid #e3e5e8;
    border-bottom: 1px solid #eceef0;
    border-top-right-radius: 6px;
}
QSpinBox::down-button, QDoubleSpinBox::down-button {
    width: 18px;
    border: none;
    border-left: 1px solid #e3e5e8;
    border-bottom-right-radius: 6px;
}
QScrollBar:vertical {
    width: 8px;
    margin: 0;
    background: transparent;
}
QScrollBar::handle:vertical {
    min-height: 24px;
    margin: 1px;
    background: #c4c8cc;
    border-radius: 4px;
}
QScrollBar::handle:vertical:hover { background: #9fa5ab; }
QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }
QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: transparent; }
QScrollBar:horizontal {
    height: 8px;
    margin: 0;
    background: transparent;
}
QScrollBar::handle:horizontal {
    min-width: 24px;
    margin: 1px;
    background: #c4c8cc;
    border-radius: 4px;
}
QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal { width: 0; }
)QSS");
    static const QString kDarkBrowser = QStringLiteral(R"QSS(
QLineEdit, QSpinBox, QDoubleSpinBox, QPlainTextEdit {
    background: #2e2e35; color: #e4e4e9; border: 1px solid #45454f;
}
QLineEdit:hover, QSpinBox:hover, QDoubleSpinBox:hover, QPlainTextEdit:hover { border-color: #56565f; }
QSpinBox::up-button, QDoubleSpinBox::up-button { border-left: 1px solid #45454f; border-bottom: 1px solid #45454f; }
QScrollBar::handle:vertical, QScrollBar::handle:horizontal { background: #55555e; }
QScrollBar::handle:vertical:hover, QScrollBar::handle:horizontal:hover { background: #6a6a74; }
)QSS");

    // 设置窗统一走角色主题浅色（蓝白 / 橙白）：旧版跟随系统深色在 Windows 深色模式下
    // 会整窗发黑，与角色主题不匹配（用户口径：设置窗不要黑色）。
    const bool dark = false;
    const ThemePalette pal = paletteForTheme(theme);
    QString css = kLight + kLightPatch;
    if (dark)
        css += kDarkOverride + kBrowser + kDarkBrowser;
    else
        css += kBrowser;
    const QString accentFocus = dark ? pal.darkAccent : pal.accentStrong;
    css.replace(QStringLiteral("@selection-accent@"), accentFocus);
    css.replace(QStringLiteral("#0a84ff"), accentFocus);
    // C++ 标准 QComboBox / 通用 QLabel 兼容（旧版下拉是自绘 ModernSelect，QSS 里没有）。
    if (dark) {
        css += QStringLiteral(
            "QLabel { color: %1; }"
            "QLabel[settingLabel=\"true\"] { font-size: 13px; font-weight: 500; color: %2; }"
            "QComboBox { background: %3; color: %1; border: 1px solid %4;"
            " border-radius: 7px; padding: 4px 24px 4px 8px; min-height: 20px; }"
            "QComboBox:hover { border-color: %5; }"
            "QComboBox:focus { border: 2px solid %6; padding: 3px 23px 3px 7px; }"
            "QComboBox::drop-down { border: none; width: 20px; }"
            "QComboBox QAbstractItemView { background: %7; color: %1;"
            " border: 1px solid %4; selection-background-color: %8;"
            " selection-color: #ffffff; }")
            .arg(pal.darkText, pal.darkText, pal.darkInput, pal.darkBorder,
                 pal.darkBorderStrong, pal.darkAccent, pal.darkSurface, pal.accentStrong);
    } else {
        css += QStringLiteral(
            "QLabel { color: %1; }"
            "QLabel[settingLabel=\"true\"] { font-size: 13px; font-weight: 500; color: %1; }"
            "QComboBox { background: #ffffff; color: %1; border: 1px solid %2;"
            " border-radius: 7px; padding: 4px 24px 4px 8px; min-height: 20px; }"
            "QComboBox:hover { border-color: %3; }"
            "QComboBox:focus { border: 2px solid %4; padding: 3px 23px 3px 7px; }"
            "QComboBox::drop-down { border: none; width: 20px; }"
            "QComboBox QAbstractItemView { background: #ffffff; color: %1;"
            " border: 1px solid %2; selection-background-color: %4;"
            " selection-color: #ffffff; }")
            .arg(pal.ink, pal.border, pal.borderStrong, pal.accentStrong);
    }
    // C++ 现有对象名兼容（逐步改名对齐旧版 objectName）。
    const QString pageTitleColor = dark ? pal.darkText : pal.ink;
    const QString sectionTitleColor = dark ? pal.darkTextSoft : pal.ink;
    const QString sectionDescColor = dark ? pal.darkMuted : pal.inkMuted;
    css += QStringLiteral(
               "QLabel#settingsPageTitle { font-size: 22px; font-weight: 600; color: %1;"
               " background: transparent; }"
               "QLabel#settingsSectionTitle { font-size: 15px; font-weight: 600; padding-top: 6px;"
               " color: %2; background: transparent; }"
               "QLabel#settingsSectionDesc { font-size: 12px; color: %3; background: transparent; }"
               "QLabel#sidebarVersion { color: %4; font-size: 11px; padding-top: 4px;"
               " background: transparent; }"
               "QLabel#sidebarBrand { color: %5; font-size: 15px; font-weight: 700;"
               " padding: 0 2px 2px 2px; background: transparent; }")
               .arg(pageTitleColor, sectionTitleColor, sectionDescColor,
                    dark ? pal.darkMuted : pal.inkMuted,
                    dark ? pal.darkAccent : pal.accentStrong);

    // ── 角色主题重着色：把旧版设置 QSS 里的中性灰替换为蓝白 / 橙白语义色板 ──
    const QList<QPair<QStringList, QString>> recolorRules = {
        // 浅色
        {{QStringLiteral("#fcfcfd")}, pal.bg},
        {{QStringLiteral("#fbfbfb"), QStringLiteral("#fbfbfc")}, pal.wash},
        {{QStringLiteral("#f7f7f8")}, pal.surfaceAlt},
        {{QStringLiteral("#f0f1f3")}, pal.surfaceAlt2},
        {{QStringLiteral("#f1f2f4"), QStringLiteral("#e9eaec"), QStringLiteral("#e5e7ea"),
          QStringLiteral("#f0f0f0"), QStringLiteral("#e8e8e8"), QStringLiteral("#f4f5f6")},
         pal.surfaceHover},
        {{QStringLiteral("#e3e5e8")}, pal.surfaceSelected},
        {{QStringLiteral("#eaf3ff"), QStringLiteral("#e9eef5"), QStringLiteral("#edf2f7")},
         pal.accentSoft},
        {{QStringLiteral("#e2e4e8"), QStringLiteral("#d9d9d9"), QStringLiteral("#d9dce1"),
          QStringLiteral("#cfd4da")},
         pal.border},
        {{QStringLiteral("#eceef1"), QStringLiteral("#eceef0"), QStringLiteral("#e8e9ec")},
         pal.borderSoft},
        {{QStringLiteral("#d6d9de"), QStringLiteral("#d7d9dd"), QStringLiteral("#d0d0d0"),
          QStringLiteral("#aeb6c0")},
         pal.borderStrong},
        {{QStringLiteral("#c4c8cc")}, pal.borderStrong},
        {{QStringLiteral("#9fa5ab")}, pal.inkMuted},
        {{QStringLiteral("#171717"), QStringLiteral("#202020"), QStringLiteral("#202124"),
          QStringLiteral("#2b2b2b"), QStringLiteral("#252525")},
         pal.ink},
        {{QStringLiteral("#4e4e4e")}, pal.inkSoft},
        {{QStringLiteral("#60646a"), QStringLiteral("#62676d"), QStringLiteral("#6f7378"),
          QStringLiteral("#777777"), QStringLiteral("#777b80"), QStringLiteral("#8a8d93"),
          QStringLiteral("#8a8f96")},
         pal.inkMuted},
        {{QStringLiteral("#a6a8ac")}, pal.inkDisabled},
        // 深色
        {{QStringLiteral("#202024")}, pal.darkBg},
        {{QStringLiteral("#2a2a30")}, pal.darkSurface},
        {{QStringLiteral("#26262b"), QStringLiteral("#26262c"), QStringLiteral("#242429")},
         pal.darkSurfaceAlt},
        {{QStringLiteral("#2e2e36"), QStringLiteral("#303036"), QStringLiteral("#33333b"),
          QStringLiteral("#33333c"), QStringLiteral("#393940"), QStringLiteral("#44444e")},
         pal.darkHover},
        {{QStringLiteral("#3a3a46"), QStringLiteral("#41414b")}, pal.darkSelected},
        {{QStringLiteral("#2c3a4e")}, pal.darkAccentSoft},
        {{QStringLiteral("#33333a"), QStringLiteral("#34343a"), QStringLiteral("#3a3a42"),
          QStringLiteral("#3c3c44"), QStringLiteral("#404048"), QStringLiteral("#44444d"),
          QStringLiteral("#45454d"), QStringLiteral("#45454f"), QStringLiteral("#4a4a54")},
         pal.darkBorder},
        {{QStringLiteral("#50505b"), QStringLiteral("#56565f")}, pal.darkBorderStrong},
        {{QStringLiteral("#2e2e35")}, pal.darkInput},
        {{QStringLiteral("#55555e")}, pal.darkScroll},
        {{QStringLiteral("#6a6a74")}, pal.darkScrollHover},
        {{QStringLiteral("#66666e")}, pal.darkFaint},
        {{QStringLiteral("#8e8e97"), QStringLiteral("#92929b"), QStringLiteral("#9999a2"),
          QStringLiteral("#9a9aa3"), QStringLiteral("#a8a8b0"), QStringLiteral("#aaaab3")},
         pal.darkMuted},
        {{QStringLiteral("#b8b8c0"), QStringLiteral("#d8d8e0")}, pal.darkTextSoft},
        {{QStringLiteral("#e0e0e6"), QStringLiteral("#e4e4e9"), QStringLiteral("#f0f0f5")},
         pal.darkText},
    };
    recolorCss(css, recolorRules);

    // ── 角色主题收尾：渐变侧栏 / 主题选中态 / 顶部与标题层级 ──
    const QString sidebarTop = dark ? pal.darkSurfaceAlt : pal.surfaceAlt;
    const QString sidebarBottom = dark ? pal.darkBg : pal.bg;
    const QString cardBg = dark ? pal.darkSurface : pal.surface;
    const QString selectedBg = dark ? pal.darkSelected : pal.accentSoft;
    const QString hoverBg = dark ? pal.darkHover : pal.surfaceHover;
    const QString searchBg = dark ? pal.darkInput : pal.surfaceAlt2;
    const QString tabCheckedBg = dark ? pal.darkSelected : QStringLiteral("#ffffff");
    const QString tabCheckedColor = dark ? QStringLiteral("#ffffff") : pal.accentStrong;
    const QString divider = dark ? pal.darkBorder : pal.borderSoft;
    css += QStringLiteral(
               "QDialog { background: %1; color: %2; }"
               "QStackedWidget { background: %1; }"
               "QFrame#sidebarPane { background: qlineargradient(x1:0, y1:0, x2:0, y2:1,"
               " stop:0 %3, stop:1 %4); border: none; border-right: 1px solid %5; }"
               "QListWidget#settingsSidebar::item { color: %6; }"
               "QListWidget#settingsSidebar::item:hover { background: %7; color: %2; }"
               "QListWidget#settingsSidebar::item:selected { background: %8; color: %2;"
               " border-left: 3px solid %9; padding-left: 7px; }"
               "QLineEdit#settingsSearch { background: %10; color: %2;"
               " border: 1px solid %5; }"
               "QLineEdit#settingsSearch:focus { border: 2px solid %9; }"
               "QWidget#settingsTaskTabBar { background: %11; }"
               "QPushButton#settingsTaskTab:checked { background: %12; color: %13;"
               " border: 1px solid %5; }"
               "QFrame#settingsCard, QFrame#updateStatusCard, QFrame#updateNotesCard {"
               " background: %14; border: 1px solid %5; }"
               "QFrame#cardSeparator { background: %5; }"
               "QLabel#pageTitle, QLabel#sectionTitle { color: %2; }"
               "QLabel#sectionDescription { color: %15; }"
               "QLabel#settingLabel { color: %2; }"
               "QLabel#settingHint { color: %15; }"
               "QLabel#packPreview { background: %16; border: 1px solid %5;"
               " border-radius: 8px; }"
               "QPushButton#saveAndExit:hover { background: %7; }"
               "QPushButton:focus { border: 2px solid %9; }"
               "QListWidget#settingsSidebar::item:selected:focus { border-left: 3px solid %9; }")
               .arg(dark ? pal.darkBg : pal.bg, dark ? pal.darkText : pal.ink, sidebarTop,
                    sidebarBottom, dark ? pal.darkBorder : pal.border,
                    dark ? pal.darkTextSoft : pal.inkSoft, hoverBg,
                    selectedBg, accentFocus, searchBg,
                    dark ? pal.darkSurfaceAlt : pal.surfaceAlt2, tabCheckedBg,
                    tabCheckedColor, cardBg, dark ? pal.darkMuted : pal.inkMuted,
                    dark ? pal.darkSurfaceAlt : pal.surfaceAlt);
    return css;
}

QString chatStyleSheet(const Theme &theme) {
    // 旧版 pet/chat/modern_styles.qss 的布局骨架 + 角色主题（大肥鱼蓝白 / 小克橙白）
    // 语义色板重着色：侧栏渐变、主题色气泡/主按钮/选中态与柔和描边。
    const ThemePalette pal = paletteForTheme(theme);
    QString css = QStringLiteral(R"QSS(
QDialog#chatWindow { background: transparent; color: #20242b; font-size: 13px; }
QFrame#chatShell { background: #ffffff; border: 1px solid #e1e4e9; border-radius: 14px; }
QFrame#chatSidebar {
    background: #f5f7fb; border: none; border-right: 1px solid #e7eaf0;
    border-top-left-radius: 13px; border-bottom-left-radius: 13px;
}
QWidget#chatMain { background: transparent; }
QLabel#chatBrand { color: #326de6; font-size: 17px; font-weight: 700; background: transparent; }
QPushButton#chatSidebarNewButton {
    min-height: 32px; max-height: 34px; border: 1px solid #e0e4eb; border-radius: 17px;
    background: #ffffff; color: #252a32; font-size: 13px; font-weight: 600; padding: 0 10px;
}
QPushButton#chatSidebarNewButton:hover { background: #f8faff; border-color: #ccd7ee; color: #326de6; }
QLabel#chatSessionTitle { color: #9299a5; font-size: 11px; padding: 8px 7px 1px 7px; background: transparent; }
QPushButton#chatBatchManageButton {
    border: none; background: transparent; color: #6c7686; font-size: 11px;
    padding: 2px 6px; border-radius: 6px;
}
QPushButton#chatBatchManageButton:hover { background: #e7ebf2; color: #326de6; }
QPushButton#chatBatchManageButton:checked { background: #e4ebfc; color: #326de6; }
QListWidget#chatSessionList { background: transparent; color: #303640; border: none; outline: none; padding: 0; font-size: 13px; }
QListWidget#chatSessionList::item { min-height: 30px; padding: 4px 10px; margin: 2px 0; border: none; border-radius: 9px; }
QListWidget#chatSessionList::item:disabled { color: #9ba2ae; background: transparent; font-size: 11px; padding-left: 8px; }
QListWidget#chatSessionList::item:hover { background: #edf1f7; }
QListWidget#chatSessionList::item:selected { background: #e4ebfc; color: #326de6; }
QFrame#chatBatchBar { background: transparent; border-top: 1px solid #e5e8ed; }
QFrame#chatBatchBar QPushButton {
    min-height: 28px; padding: 0 8px; border: none; border-radius: 8px;
    background: transparent; color: #303640; font-weight: 600; font-size: 12px;
}
QFrame#chatBatchBar QPushButton:hover { background: #e8ecf2; }
QPushButton#chatBatchDeleteButton { color: #e42c2c; }
QPushButton#chatBatchDeleteButton:disabled { color: #adb2bb; }
QFrame#chatSidebarFooter { background: transparent; border: none; }
QPushButton#chatFollowButton, QPushButton#chatRenameSessionButton,
QPushButton#chatDeleteSessionButton, QPushButton#chatClearSessionButton {
    min-height: 28px; padding: 0 6px; border: none; border-radius: 8px;
    background: transparent; color: #626a76; font-size: 11px; font-weight: 500;
}
QPushButton#chatFollowButton:hover, QPushButton#chatRenameSessionButton:hover,
QPushButton#chatDeleteSessionButton:hover, QPushButton#chatClearSessionButton:hover { background: #e8ecf2; }
QPushButton#chatFollowButton:checked { color: #ffffff; background: #326de6; }
QFrame#chatHeader {
    min-height: 55px; background: #ffffff; border: none;
    border-bottom: 1px solid #f0f1f4; border-top-right-radius: 13px;
}
QLabel#chatTitle { color: #252a32; font-size: 14px; font-weight: 600; background: transparent; }
QLabel#chatSubtitle { color: #7189c7; font-size: 10px; background: transparent; }
QLabel#chatStatusDot { color: #28a56b; font-size: 9px; background: transparent; }
QLabel#chatStatusDot[state="off"] { color: #dc8a24; }
QLabel#chatSessionLabel { color: #9299a5; font-size: 11px; background: transparent; padding: 0 20px; }
QPushButton#chatSidebarToggle, QPushButton#window-minimize-button,
QPushButton#window-close-button, QPushButton#chatPinButton {
    min-width: 29px; max-width: 29px; min-height: 29px; max-height: 29px;
    border: none; border-radius: 8px; background: transparent; color: #252a32; padding: 0;
}
QPushButton#chatSidebarToggle:hover, QPushButton#window-minimize-button:hover,
QPushButton#chatPinButton:hover { background: #f0f2f5; }
QPushButton#window-close-button:hover { background: #fbe8e8; }
QPushButton#chatPinButton:checked { background: #326de6; }
QComboBox#chatSessionCombo {
    background: #ffffff; border: 1px solid #dfe3e9; border-radius: 8px;
    padding: 3px 8px; color: #343a44; font-size: 12px; min-height: 26px;
}
QComboBox#chatSessionCombo:focus { border: 1px solid #326de6; }
QScrollArea#chatScroll, QScrollArea#chatScroll QWidget#qt_scrollarea_viewport,
QWidget#chatBubbleHost, QWidget#chatSessionStack { background: #ffffff; border: none; }
QLabel#chatEmpty { color: #969da8; font-size: 14px; background: transparent; }
QLabel#userBubble {
    background: #f0f3f8; border-radius: 12px; padding: 8px 12px;
    color: #252a32; font-size: 13px;
}
QLabel#assistantBubble {
    background: transparent; border: none; padding: 2px 2px;
    color: #252a32; font-size: 13px;
}
QLabel#bubbleMeta { color: #8a94a6; font-size: 10px; font-weight: 600; background: transparent; padding: 0 2px; }
QLabel#chatActivity, QLabel#chatNotice { color: #8a94a9; font-size: 11px; background: transparent; }
QLabel#chatError {
    color: #7f2e29; font-size: 12px; background: #fff3f1;
    border: 1px solid #f0c8c3; border-radius: 12px; padding: 7px 11px;
}
QFrame#chatAttachChip { background: transparent; border: none; }
QFrame#chatAttachmentChip {
    min-height: 42px; max-height: 44px; border: 1px solid #dfe3e9;
    border-radius: 10px; background: #f5f7fb;
}
QFrame#chatAttachmentChip:hover { background: #edf2fa; border-color: #cbd5e5; }
QLabel#chatAttachPreview { background: #ffffff; border: 1px solid #e1e5ec; border-radius: 7px; }
QLabel#chatAttachName { color: #343b45; font-size: 10px; font-weight: 600; background: transparent; }
QLabel#chatAttachMeta { color: #929aa6; font-size: 8px; background: transparent; }
QPushButton#chatAttachRemove { border: none; border-radius: 10px; background: #626a75; color: #ffffff; }
QPushButton#chatAttachRemove:hover { background: #d34f48; }
QFrame#chatComposer { background: #ffffff; border: 1px solid #dfe3e9; border-radius: 18px; }
QPlainTextEdit#chatInput {
    background: transparent; border: none; padding: 2px 2px; color: #252a32;
    font-size: 13px; selection-background-color: #326de6; selection-color: #ffffff;
}
QLabel#chatComposerHint { color: #a0a6b0; font-size: 10px; background: transparent; padding: 0 4px; }
QPushButton#chatAttachButton, QPushButton#chatMicButton, QPushButton#chatVoiceCancelButton {
    min-width: 29px; max-width: 29px; min-height: 29px; max-height: 29px;
    border: none; border-radius: 14px; background: transparent; color: #252a32; padding: 0;
}
QPushButton#chatAttachButton:hover, QPushButton#chatMicButton:hover, QPushButton#chatVoiceCancelButton:hover { background: #f0f2f5; }
QPushButton#chatMicButton[recording="true"] { color: #ffffff; background: #326de6; }
QPushButton#chatMicButton[recording="true"]:hover { background: #286fda; }
QPushButton#chatMicButton:disabled { color: #b6bcc6; }
QPushButton#chatVoiceCancelButton:hover { background: #fbe8e8; color: #d34f48; }
QPushButton#chatReadAloudButton, QPushButton#chatStopReadButton, QPushButton#chatRetryButton {
    min-height: 26px; padding: 0 8px; border: none; border-radius: 8px;
    background: transparent; color: #4b5563; font-size: 11px; font-weight: 500;
}
QPushButton#chatReadAloudButton:hover, QPushButton#chatStopReadButton:hover,
QPushButton#chatRetryButton:hover { background: #f0f2f5; }
QPushButton#chatReadAloudButton:disabled, QPushButton#chatStopReadButton:disabled { color: #b6bcc6; }
QPushButton#chatSend {
    min-width: 34px; max-width: 34px; min-height: 34px; max-height: 34px;
    border: none; border-radius: 17px; background: #326de6; padding: 0;
}
QPushButton#chatSend:hover { background: #286fda; }
QPushButton#chatSend:disabled { background: #c8d4f2; }
QScrollBar:vertical { width: 7px; margin: 3px 1px; background: transparent; }
QScrollBar::handle:vertical { min-height: 28px; border-radius: 3px; background: #ccd0d7; }
QScrollBar::handle:vertical:hover { background: #adb3bd; }
QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }
QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: transparent; }
QPushButton#loadEarlierButton, QPushButton#chatLoadEarlier {
    background: transparent; border: none; color: #7c8aa5; font-size: 12px; padding: 4px 12px;
}
QPushButton#loadEarlierButton:hover { color: #326de6; }
QWidget#message-tools { background: transparent; border: none; }
QWidget#message-tools QPushButton {
    min-height: 22px; padding: 0 6px; border: none; border-radius: 6px;
    background: transparent; color: #7c8698; font-size: 11px;
}
QWidget#message-tools QPushButton:hover { background: #f0f2f5; color: #326de6; }
)QSS");
    const QList<QPair<QStringList, QString>> recolorRules = {
        {{QStringLiteral("#286fda")}, pal.accentHover},
        {{QStringLiteral("#326de6")}, pal.accentStrong},
        {{QStringLiteral("#e4ebfc"), QStringLiteral("#f8faff")}, pal.accentSoft},
        {{QStringLiteral("#edf1f7"), QStringLiteral("#e8ecf2"), QStringLiteral("#f0f2f5"),
          QStringLiteral("#e7ebf2")},
         pal.surfaceHover},
        {{QStringLiteral("#edf2fa")}, pal.accentSoftStrong},
        {{QStringLiteral("#f5f7fb")}, pal.surfaceAlt},
        {{QStringLiteral("#f0f3f8")}, pal.bubbleUser},
        {{QStringLiteral("#e7eaf0"), QStringLiteral("#e5e8ed"), QStringLiteral("#f0f1f4")},
         pal.borderSoft},
        {{QStringLiteral("#e1e4e9"), QStringLiteral("#e0e4eb"), QStringLiteral("#dfe3e9"),
          QStringLiteral("#e1e5ec")},
         pal.border},
        {{QStringLiteral("#cbd5e5"), QStringLiteral("#ccd7ee")}, pal.accentBorder},
        {{QStringLiteral("#c8d4f2")}, pal.accentDisabled},
        {{QStringLiteral("#7189c7")}, pal.accentMuted},
        {{QStringLiteral("#ccd0d7")}, pal.borderStrong},
        {{QStringLiteral("#adb3bd")}, pal.inkFaint},
        {{QStringLiteral("#adb2bb"), QStringLiteral("#b6bcc6")}, pal.inkFaint},
        {{QStringLiteral("#20242b"), QStringLiteral("#252a32"), QStringLiteral("#303640"),
          QStringLiteral("#343a44"), QStringLiteral("#343b45")},
         pal.ink},
        {{QStringLiteral("#4b5563"), QStringLiteral("#626a75"), QStringLiteral("#626a76")},
         pal.inkSoft},
        {{QStringLiteral("#6c7686"), QStringLiteral("#7c8698"), QStringLiteral("#7c8aa5")},
         pal.inkMuted},
        {{QStringLiteral("#8a94a6"), QStringLiteral("#8a94a9"), QStringLiteral("#9299a5"),
          QStringLiteral("#929aa6"), QStringLiteral("#969da8"), QStringLiteral("#9ba2ae")},
         pal.inkMuted},
        {{QStringLiteral("#a0a6b0")}, pal.inkFaint},
    };
    recolorCss(css, recolorRules);

    const QString sidebarGradient =
        QStringLiteral("qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 %1, stop:1 %2)")
            .arg(pal.accentSoftStrong, pal.surfaceAlt);
    const QString headerGradient =
        QStringLiteral("qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 #ffffff, stop:1 %1)")
            .arg(pal.wash);
    const QString sendGradient =
        QStringLiteral("qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 %1, stop:1 %2)")
            .arg(pal.accent, pal.accentStrong);
    css += QStringLiteral(
               // 外壳与面板：白底 + 侧重扬声的主题色细微渐变
               "QFrame#chatShell { background: %1; border: 1px solid %2; border-radius: 16px; }"
               "QFrame#chatSidebar { background: %3; border: none; border-right: 1px solid %2;"
               " border-top-left-radius: 15px; border-bottom-left-radius: 15px; }"
               "QFrame#chatHeader { background: %4; border: none; border-bottom: 1px solid %5;"
               " border-top-right-radius: 15px; }"
               // 品牌区：角色显示名（不摆圆形姓氏徽章）
               "QLabel#chatBrand { color: %6; }"
               "QLabel#chatSubtitle { color: %9; }"
               // 新对话按钮：主题色柔底胶囊
               "QPushButton#chatSidebarNewButton { background: %7; border: 1px solid %8;"
               " color: %6; }"
               "QPushButton#chatSidebarNewButton:hover { background: %10;"
               " border-color: %6; color: %6; }"
               // 会话列表：选中态主题色柔底 + 左侧强调条
               "QListWidget#chatSessionList::item { border-left: 3px solid transparent;"
               " padding: 4px 10px 4px 7px; }"
               "QListWidget#chatSessionList::item:hover { background: %11; }"
               "QListWidget#chatSessionList::item:selected { background: %7; color: %6;"
               " border-left: 3px solid %6; }"
               "QPushButton#chatBatchManageButton:hover,"
               " QPushButton#chatBatchManageButton:checked { background: %7; color: %6; }"
               "QFrame#chatBatchBar QPushButton:hover { background: %7; color: %6; }"
               "QPushButton#chatFollowButton:hover, QPushButton#chatRenameSessionButton:hover,"
               " QPushButton#chatDeleteSessionButton:hover, QPushButton#chatClearSessionButton:hover {"
               " background: %7; color: %6; }"
               "QPushButton#chatFollowButton:checked { color: #ffffff; background: %6; }"
               // 顶栏控件与置顶/录音
               "QPushButton#chatPinButton:checked { background: %6; }"
               "QPushButton#chatMicButton[recording=\"true\"] { color: #ffffff; background: %6; }"
               "QPushButton#chatVoiceCancelButton:hover { background: %21; }"
               "QPushButton#chatSidebarToggle:hover, QPushButton#window-minimize-button:hover,"
               " QPushButton#chatPinButton:hover { background: %12; }"
               "QComboBox#chatSessionCombo:focus { border: 1px solid %6; }"
               // 消息区：用户气泡主题柔底 + 主题描边；助手透明；输入区更柔和的圆角卡片
               "QLabel#userBubble { background: %13; border: 1px solid %8;"
               " border-top-right-radius: 5px; color: %14; }"
               "QLabel#assistantBubble { color: %14; }"
               "QLabel#chatTitle { color: %14; }"
               "QLabel#chatEmpty { color: %15; }"
               "QFrame#chatComposer { background: #ffffff; border: 1px solid %16;"
               " border-radius: 18px; }"
               "QFrame#chatAttachmentChip { background: %17; border: 1px solid %2; }"
               "QFrame#chatAttachmentChip:hover { background: %7; border-color: %8; }"
               "QPushButton#chatAttachButton:hover, QPushButton#chatMicButton:hover,"
               " QPushButton#chatReadAloudButton:hover, QPushButton#chatStopReadButton:hover,"
               " QPushButton#chatRetryButton:hover, QPushButton#chatVoiceCancelButton:hover {"
               " background: %7; color: %6; }"
               "QWidget#message-tools QPushButton:hover { background: %7; color: %6; }"
               // 主按钮：主题色渐变 + 白图标
               "QPushButton#chatSend { background: %18; }"
               "QPushButton#chatSend:hover { background: %19; }"
               "QPushButton#chatSend:disabled { background: %20; }")
               .arg(pal.surface, pal.border, sidebarGradient, headerGradient, pal.borderSoft,
                    pal.accentStrong, pal.accentSoft, pal.accentBorder, pal.accentMuted,
                    pal.accentSoftStrong, pal.surfaceHover, pal.surfaceHover, pal.bubbleUser,
                    pal.ink, pal.inkMuted, pal.borderStrong, pal.surfaceAlt, sendGradient,
                    pal.accentHover, pal.accentDisabled, QStringLiteral("#fbe8e8"));
    return css;
}

QString chatBackgroundOverlayStyleSheet(const Theme &theme, bool dark, int cardOpacity) {
    const int cardAlpha = qBound(10, cardOpacity, 100) * 255 / 100;
    if (dark) {
        return QStringLiteral(
                   "QDialog { background: transparent; }"
                   "QFrame#chatHeader { background: rgba(16, 21, 38, 205);"
                   "    border-bottom: 1px solid rgba(90, 110, 160, 90); }"
                   "QFrame#chatSidebar { background: rgba(16, 21, 38, 170);"
                   "    border-right: 1px solid rgba(90, 110, 160, 80); }"
                   "QLabel#chatTitle { color: #e8ecf8; }"
                   "QLabel#chatSubtitle, QLabel#chatSessionLabel, QLabel#chatEmpty,"
                   "QLabel#chatNotice, QLabel#chatActivity, QLabel#chatSessionTitle { color: #9aa5c4; }"
                   "QListWidget#chatSessionList::item { color: #cbd3e8; }"
                   "QListWidget#chatSessionList::item:hover { background: rgba(255, 255, 255, 30); }"
                   "QListWidget#chatSessionList::item:selected { background: rgba(90, 110, 160, 120);"
                   "    color: #ffffff; }"
                   "QLabel#userBubble { background: rgba(40, 48, 74, %1); color: #e8ecf8;"
                   "    border: 1px solid rgba(90, 110, 160, 90); }"
                   "QLabel#assistantBubble { background: rgba(28, 34, 56, %1); color: #e8ecf8;"
                   "    border: 1px solid rgba(90, 110, 160, 90); }"
                   "QFrame#chatComposer { background: rgba(16, 21, 38, 205);"
                   "    border: 1px solid rgba(90, 110, 160, 110); }"
                   "QPlainTextEdit#chatInput { color: #e8ecf8; selection-background-color: %2; }"
                   "QPushButton#chatToolButton, QPushButton#chatMicButton, QPushButton#chatRetryButton,"
                   "QPushButton#chatPinButton, QPushButton#chatFollowButton { color: #9aa5c4; }"
                   "QPushButton#chatToolButton:hover, QPushButton#chatMicButton:hover,"
                   "QPushButton#chatRetryButton:hover, QPushButton#chatPinButton:hover,"
                   "QPushButton#chatFollowButton:hover { background: rgba(255, 255, 255, 30);"
                   "    color: #ffffff; }"
                   "QFrame#chatAttachChip { background: rgba(22, 27, 46, 220);"
                   "    border: 1px solid rgba(90, 110, 160, 110); color: #e8ecf8; }"
                   "QLabel#chatError { background: rgba(90, 28, 28, 220);"
                   "    border: 1px solid rgba(225, 97, 86, 185); color: #ffd9d4; }")
            .arg(cardAlpha)
            .arg(theme.accent);
    }
    const ThemePalette pal = paletteForTheme(theme);
    const QColor userBubbleColor(pal.bubbleUser);
    const QColor inkColor(pal.ink);
    return QStringLiteral(
               "QDialog { background: transparent; }"
               "QFrame#chatHeader { background: rgba(255, 255, 255, 218);"
               "    border-bottom: 1px solid rgba(255, 255, 255, 90); }"
               "QFrame#chatSidebar { background: rgba(248, 250, 253, 218);"
               "    border-right: 1px solid rgba(255, 255, 255, 90); }"
               "QLabel#chatTitle { color: %3; }"
               "QListWidget#chatSessionList::item:hover { background: rgba(231, 235, 242, 190); }"
               "QListWidget#chatSessionList::item:selected { background: %1; color: #ffffff; }"
               "QLabel#userBubble { background: rgba(%4, %5, %6, %2); color: %3;"
               "    border: 1px solid rgba(255, 255, 255, 150); }"
               "QLabel#assistantBubble { background: rgba(255, 255, 255, %2); color: %3;"
               "    border: 1px solid rgba(255, 255, 255, 150); }"
               "QFrame#chatComposer { background: rgba(255, 255, 255, 232);"
               "    border: 1px solid rgba(255, 255, 255, 150); }"
               "QPlainTextEdit#chatInput { background: transparent; }"
               "QFrame#chatAttachChip { background: rgba(255, 255, 255, 220);"
               "    border: 1px solid rgba(255, 255, 255, 150); }")
        .arg(pal.accentStrong)
        .arg(cardAlpha)
        .arg(inkColor.name())
        .arg(userBubbleColor.red())
        .arg(userBubbleColor.green())
        .arg(userBubbleColor.blue());
}

QString translatePanelStyleSheet(const Theme &theme) {
    const ThemePalette pal = paletteForTheme(theme);
    return QStringLiteral(
               // 无边框圆角卡片（WA_TranslucentBackground 下生效）
               "QFrame#translatePanel { background: rgba(255, 255, 255, 250);"
               "    border: 1px solid %4; border-radius: 14px; }"
               "QLabel#translateTitle { color: %1; font-size: 14px; font-weight: 700;"
               "    background: transparent; }"
               "QLabel#translateStatus { color: %5; font-size: 11px;"
               "    background: transparent; }"
               "QLabel#translateSlot { color: %5; font-size: 11px; font-weight: 600;"
               "    background: transparent; }"
               "QPlainTextEdit#translateView { background: transparent; border: none;"
               "    color: %6; font-size: 13px;"
               "    selection-background-color: %3; selection-color: %1; }"
               "QPlainTextEdit#translateView QScrollBar:vertical { background: transparent;"
               "    width: 8px; margin: 2px; }"
               "QPlainTextEdit#translateView QScrollBar::handle:vertical {"
               "    background: %7; border-radius: 4px; min-height: 24px; }"
               "QPlainTextEdit#translateView QScrollBar::add-line:vertical,"
               "QPlainTextEdit#translateView QScrollBar::sub-line:vertical { height: 0; }"
               "QFrame#translateDivider { background: %8; border: none;"
               "    max-height: 1px; }"
               "QPushButton#translateCopy { background: %1; border: none;"
               "    border-radius: 8px; color: #ffffff; font-size: 12px;"
               "    font-weight: 600; padding: 4px 12px; }"
               "QPushButton#translateCopy:hover { background: %2; }"
               "QPushButton#translateCopySecondary { background: #ffffff;"
               "    border: 1px solid %4; border-radius: 8px; color: %6;"
               "    font-size: 12px; padding: 4px 12px; }"
               "QPushButton#translateCopySecondary:hover { border: 1px solid %1;"
               "    color: %1; }"
               "QPushButton#translateClose { background: transparent; border: none;"
               "    color: %5; font-size: 15px; font-weight: 600; padding: 0 4px; }"
               "QPushButton#translateClose:hover { color: %6; }"
               "QComboBox#translateLang { background: #ffffff; border: 1px solid %4;"
               "    border-radius: 7px; padding: 2px 10px; color: %6;"
               "    font-size: 12px; }"
               "QComboBox#translateLang:hover { border: 1px solid %1; }"
               "QPushButton#translateAskMore { background: #ffffff; border: 1px solid %4;"
               "    border-radius: 7px; color: %1; font-size: 12px; padding: 4px 10px; }"
               "QPushButton#translateAskMore:hover { border: 1px solid %1; }"
               "QComboBox#translateLang QAbstractItemView { background: #ffffff;"
               "    color: %6; border: 1px solid %4; selection-background-color: %1;"
               "    selection-color: #ffffff; }")
        .arg(pal.accentStrong, pal.accentHover, pal.accentSoft, pal.border, pal.inkMuted,
             pal.ink, pal.borderStrong, pal.borderSoft);
}

QString quickChatStyleSheet(const Theme &theme) {
    const ThemePalette pal = paletteForTheme(theme);
    return QStringLiteral(
               "QFrame#quickChat { background: transparent; border: none; }"
               "QLabel#quickChatTitle { color: %1; font-size: 13px; font-weight: 700;"
               "    background: transparent; }"
               "QLabel#quickChatHint { color: %5; font-size: 11px;"
               "    background: transparent; }"
               "QLabel#quickChatOutput { color: %6; font-size: 13px;"
               "    background: transparent; }"
               "QPushButton#quickChatClose { background: transparent; border: none;"
               "    color: %5; font-size: 15px; font-weight: 600; padding: 0 4px; }"
               "QPushButton#quickChatClose:hover { color: %6; }"
               "QPushButton#quickChatOpen { background: #ffffff; border: 1px solid %4;"
               "    border-radius: 8px; color: %6; font-size: 12px; padding: 4px 12px; }"
               "QPushButton#quickChatOpen:hover { border: 1px solid %1; color: %1; }"
               "QPushButton#quickChatSend { background: %1; border: none; border-radius: 8px;"
               "    color: #ffffff; font-size: 12px; font-weight: 600; padding: 6px 14px; }"
               "QPushButton#quickChatSend:hover { background: %2; }"
               "QPushButton#quickChatSend:disabled { background: %7; }"
               "QLineEdit#quickChatInput { background: #ffffff; border: 1px solid %4;"
               "    border-radius: 8px; padding: 5px 8px; color: %6; font-size: 13px; }"
               "QLineEdit#quickChatInput:focus { border: 1px solid %3; }"
               "QLineEdit#quickChatInput:disabled { background: %8; color: %5; }")
        .arg(pal.accentStrong, pal.accentHover, pal.accent, pal.border, pal.inkMuted,
             pal.ink, pal.accentDisabled, pal.wash);
}

}  // namespace pet::uitheme
