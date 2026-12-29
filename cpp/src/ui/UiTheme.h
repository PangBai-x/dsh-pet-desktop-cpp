#pragma once

#include <QString>

#include "core/MenuAppearance.h"

class QColor;
class QFont;

namespace pet::uitheme {

/// 角色主题（M4-T11，用户裁定：三个界面二次元风格 + 配色自适应角色——
/// 大肥鱼蓝白、小克橙白）。颜色均为 #rrggbb，直接进 QSS/HTML。
struct Theme {
    QString accent = QStringLiteral("#4a90d9");      ///< 主色（按钮/标题/徽标）
    QString accentDark = QStringLiteral("#2f6fb5");  ///< 深一档（描边/选中文字/悬停）
    QString accentSoft = QStringLiteral("#e7f0fb");  ///< 浅一档（悬停底/AI 气泡底）
    QString displayName;                             ///< 角色显示名（气泡署名用）
};

/// 角色主题的完整语义色板（由主色按统一规则派生，浅色/深色与控件状态共用）：
/// 所有界面（托盘菜单 / 右键菜单 / 设置窗 / 对话窗 / 快捷气泡等）取同一组
/// 蓝白（大肥鱼）或橙白（小克）色，避免各处再硬编码中性灰。
struct ThemePalette {
    QString accent;          ///< 原始主色
    QString accentStrong;    ///< 浅底上可读的主色（按钮底 / 强调文字 / 选中状态）
    QString accentHover;     ///< 主按钮悬停色
    QString accentBright;    ///< 深底上可读的主色
    QString accentSoft;      ///< 浅主题色底（选中项 / 用户气泡 / 浅强调）
    QString accentSoftStrong;///< 浅强调悬停
    QString accentBorder;    ///< 主题色描边（输入框/卡片/分隔线）
    QString accentDisabled;  ///< 禁用态主题底
    QString accentMuted;     ///< 弱化主题文字（副标题）
    QString bg;              ///< 浅色窗底（极淡主题色水洗）
    QString surface;         ///< 浅色卡片/主面板（白）
    QString surfaceAlt;      ///< 浅色侧栏/次级面板
    QString surfaceAlt2;     ///< 浅色搜索框/页签条
    QString surfaceHover;    ///< 浅色悬停
    QString surfaceSelected; ///< 浅色选中底
    QString wash;            ///< 极淡面板底
    QString bubbleUser;      ///< 对话用户气泡底
    QString border;          ///< 浅色描边
    QString borderStrong;    ///< 浅色强描边/悬停描边
    QString borderSoft;      ///< 浅色分隔线
    QString ink;             ///< 浅色主文字（带主题色倾向的墨色）
    QString inkSoft;         ///< 浅色次级文字
    QString inkMuted;        ///< 浅色说明文字
    QString inkFaint;        ///< 浅色弱文字/占位
    QString inkDisabled;     ///< 浅色禁用文字
    QString darkBg;          ///< 深色窗底
    QString darkSurface;     ///< 深色卡片
    QString darkSurfaceAlt;  ///< 深色侧栏
    QString darkHover;       ///< 深色悬停
    QString darkSelected;    ///< 深色选中底
    QString darkBorder;      ///< 深色描边
    QString darkBorderSoft;  ///< 深色分隔线
    QString darkBorderStrong;///< 深色强描边
    QString darkInput;       ///< 深色输入框底
    QString darkText;        ///< 深色主文字
    QString darkTextSoft;    ///< 深色次级文字
    QString darkMuted;       ///< 深色说明文字
    QString darkFaint;       ///< 深色弱文字
    QString darkAccent;      ///< 深底可读的主色
    QString darkAccentSoft;  ///< 深底主题色选中底
    QString darkScroll;      ///< 深色滚动条滑块
    QString darkScrollHover; ///< 深色滚动条悬停
};

/// 由角色主题派生完整语义色板（未知/空主色回落大肥鱼蓝白）。
ThemePalette paletteForTheme(const Theme &theme);

/// 按角色取主题：manifest `theme_color` 有效（#rgb/#rrggbb）优先，否则按 id
/// 映射（dafeiyu→蓝白、xiaoke→橙白），未知角色回落内置蓝白。
Theme themeForCharacter(const QString &characterId, const QString &manifestThemeColor,
                        const QString &displayName);

/// 右键菜单 / 托盘菜单 QSS（默认外观：白底大圆角、悬停浅主题底）。
QString menuStyleSheet(const Theme &theme);

/// 右键菜单 / 托盘菜单 QSS（M4-T21 外观可配）：`appearance.theme == "theme"`
/// 走上面的角色主题二次元样式（圆角/密度/字号/不透明按外观微调）；否则按
/// 浅色 / 深色 / 跟随系统（`systemDark`）出旧版 modern 菜单配色。
QString menuStyleSheet(const Theme &theme, const pet::MenuAppearance &appearance,
                       bool systemDark = false);

/// 菜单字体（M4-T21）：`ui_font == "system"` 用系统 UI 字体，否则指定族；字号按外观。
QFont menuFont(const pet::MenuAppearance &appearance);

/// 设置页底座 QSS（浅灰白整窗 + 圆角输入控件 + 主题色点缀），与分类导航/白卡片
/// 样式（settingsStyleSheet）配套使用。
QString dialogStyleSheet(const Theme &theme);

/// 设置窗分类导航 + 白卡片 QSS（M4-T11 修订：像重构前那样左侧分类 + 右侧分页）。
/// objectName 约定：settingsSidebar / settingsPages / settingsPageTitle /
/// settingsCard / settingsSectionTitle / settingHint。
QString settingsStyleSheet(const Theme &theme);

/// 对话窗专属 QSS（M4-T11 修订：真圆角 widget 气泡 + 头部状态栏 + 圆角 composer）。
/// objectName 约定：chatHeader / chatTitle / chatStatusDot / chatSessionLabel /
/// chatScroll / userBubble / assistantBubble / bubbleMeta / chatActivity /
/// chatError / chatComposer / chatInput / chatSend / chatToolButton / chatAttachChip。
QString chatStyleSheet(const Theme &theme);

/// 对话窗背景叠加层 QSS（M4-T32，移植旧版 chat_themes 的明/暗面板叠加层）：
/// 叠在 dialogStyleSheet + chatStyleSheet 之后生效——有背景图时头/侧栏/气泡/输入区
/// 半透明让背景透出；dark=true（赛博夜城等深色主题）时改用深墨半透明面板 + 亮字。
/// cardOpacity 10–100 = 消息卡片不透明度（旧版 modern_chat_card_opacity）。
QString chatBackgroundOverlayStyleSheet(const Theme &theme, bool dark, int cardOpacity);

/// 截图翻译结果面板 QSS（M4-T20）：无边框圆角卡片 + 主题色标题/主按钮。
/// objectName 约定：translatePanel / translateTitle / translateStatus /
/// translateSlot / translateView / translateDivider / translateCopy /
/// translateCopySecondary / translateClose / translateLang。
QString translatePanelStyleSheet(const Theme &theme);

/// 快速对话气泡 QSS（M4-T25，旧版 QuickChatBubble 主题化）：卡片自绘，子控件
/// 走主题色——标题/提示/回复文字、关闭、去聊天窗、发送（主色）、输入框聚焦边。
/// objectName 约定：quickChat / quickChatTitle / quickChatHint / quickChatOutput /
/// quickChatClose / quickChatOpen / quickChatSend / quickChatInput。
QString quickChatStyleSheet(const Theme &theme);

}  // namespace pet::uitheme
