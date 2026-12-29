#include "ui/ChatWindow.h"

#include <algorithm>
#include <functional>

#include <QAbstractItemView>
#include <QBuffer>
#include <QClipboard>
#include <QComboBox>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QElapsedTimer>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QGuiApplication>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QScreen>
#include <QImage>
#include <QImageReader>
#include <QInputMethodEvent>
#include <QKeyEvent>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QMimeData>
#include <QMimeDatabase>
#include <QMouseEvent>
#include <QPaintEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPolygonF>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QStringDecoder>
#include <QSet>
#include <QShowEvent>
#include <QSizeGrip>
#include <QHoverEvent>
#include <QStackedWidget>
#include <QStyle>
#include <QTextCursor>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

#include "core/ChatPlacement.h"
#include "core/FileInterpret.h"
#include "core/MarkdownView.h"

namespace pet {

namespace {

/// 正文进富文本 QLabel：转义 + 换行。
QString bubbleBodyHtml(const QString &text) {
    return text.toHtmlEscaped().replace(QLatin1Char('\n'), QStringLiteral("<br>"));
}

/// 助手气泡正文（M4-T31，旧版 chat/markdown_view.py）：Markdown → 富文本；
/// 落盘原文与转写行（transcriptRow）仍用原始文本。用户气泡不走这里。
QString assistantBodyHtml(const QString &text) {
    return mdview::markdownToHtml(text);
}

/// 动态属性变了之后让 QSS 立刻生效（状态点等）。
void repolish(QWidget *widget) {
    widget->style()->unpolish(widget);
    widget->style()->polish(widget);
}

/// 会话入口 → 左侧列表显示名（旧版 DSH 插件会话命名口径）。
QString sessionDisplayName(const QString &entry) {
    if (entry == QLatin1String("pet-files"))
        return QStringLiteral("文件识别");
    if (entry == QLatin1String("pet-screen"))
        return QStringLiteral("看看屏幕");
    if (entry == QLatin1String("pet-shot"))
        return QStringLiteral("截图提问");
    return QStringLiteral("AI 对话");
}

/// 4.4.95：入口显示顺序对齐旧版 D103（AI 对话 / 看看屏幕 / 截图提问 / 文件识别）；
/// 未知入口排在最后（按字母序稳定）。
int sessionEntryRank(const QString &entry) {
    if (entry == QLatin1String("pet-ai"))
        return 0;
    if (entry == QLatin1String("pet-screen"))
        return 1;
    if (entry == QLatin1String("pet-shot"))
        return 2;
    if (entry == QLatin1String("pet-files"))
        return 3;
    return 4;
}

/// 一个 Unicode 码点占几个 UTF-16 单元（旧版 Python `len`/切片按码点计数）。
int codePointUnits(const QString &text, int index) {
    if (index < 0 || index >= text.size())
        return 0;
    const QChar ch = text.at(index);
    if (ch.isHighSurrogate() && index + 1 < text.size()
        && text.at(index + 1).isLowSurrogate())
        return 2;
    return 1;
}

int codePointLength(const QString &text) {
    int count = 0;
    for (int i = 0; i < text.size();) {
        i += codePointUnits(text, i);
        ++count;
    }
    return count;
}

/// 从 text 头部取 count 个码点（不会把代理对劈开），并就地移除。
QString takeLeadingCodePoints(QString &text, int count) {
    int units = 0;
    int taken = 0;
    while (units < text.size() && taken < count) {
        units += codePointUnits(text, units);
        ++taken;
    }
    QString out = text.left(units);
    text.remove(0, units);
    return out;
}

/// 两串按码点对比的公共前缀长度（返回 UTF-16 单元下标，不会停在代理对中间）。
int commonCodePointPrefixUnits(const QString &left, const QString &right) {
    int i = 0;
    while (i < left.size() && i < right.size()) {
        const int stepLeft = codePointUnits(left, i);
        const int stepRight = codePointUnits(right, i);
        if (stepLeft != stepRight)
            break;
        if (left.mid(i, stepLeft) != right.mid(i, stepLeft))
            break;
        i += stepLeft;
    }
    return i;
}

/// 旧版慢 Markdown 渲染节流：单次渲染 >8ms 时合并到 50–250ms 定时器。
int streamRenderDelayMs(double costMs) {
    return int(qBound(50.0, costMs * 4.0, 250.0));
}

}  // namespace

ChatInputEdit::ChatInputEdit(QWidget *parent) : QPlainTextEdit(parent) {
    setAcceptDrops(true);
    setFocusPolicy(Qt::StrongFocus);
}

bool ChatInputEdit::looksLikeRealText(const QString &text) {
    // 旧版 widgets.py::_looks_like_real_text：多行或 >260 字算真内容；单行短文本
    // 只有长得像图片文件名/路径（"xxx.png" / "C:\tmp\shot.jpg"）才是占位。
    if (text.isEmpty())
        return false;
    if (text.contains(QLatin1Char('\n')) || text.size() > 260)
        return true;
    const QString tail = text.section(QLatin1Char('/'), -1).section(QLatin1Char('\\'), -1);
    const int dot = tail.lastIndexOf(QLatin1Char('.'));
    if (dot <= 0 || dot >= tail.size() - 1)
        return true;
    static const QStringList imageExts = {
        QStringLiteral("png"), QStringLiteral("jpg"), QStringLiteral("jpeg"),
        QStringLiteral("webp"), QStringLiteral("gif"), QStringLiteral("bmp")};
    return !imageExts.contains(tail.mid(dot + 1).toLower());
}

void ChatInputEdit::insertFromMimeData(const QMimeData *source) {
    if (source == nullptr)
        return;
    if (source->hasImage()) {
        // 有图不一定取图：Office 复制单元格/段落时剪贴板同时带真文本+位图渲染，
        // 一律取图会把「粘文字」变成「粘截图」；只在文本为空或文件名占位时取图。
        const QString text = source->hasText() ? source->text().trimmed() : QString();
        if (!looksLikeRealText(text)) {
            const QImage image = qvariant_cast<QImage>(source->imageData());
            if (!image.isNull()) {
                emit imagePasted(image);
                return;
            }
        }
    }
    if (source->hasUrls()) {
        QStringList paths;
        for (const QUrl &url : source->urls()) {
            if (url.isLocalFile())
                paths.append(url.toLocalFile());
        }
        if (!paths.isEmpty()) {
            emit filesDropped(paths);
            return;
        }
    }
    QPlainTextEdit::insertFromMimeData(source);
}

void ChatInputEdit::mousePressEvent(QMouseEvent *event) {
    // 4.4.69：部分 Windows/输入法组合（无边框半透明窗 + 中文 IME）首击只激活窗口、
    // 不移动 caret；补一手显式定位（双击选词 / Shift·Ctrl 扩选不抢）。
    QPlainTextEdit::mousePressEvent(event);
    if (event->button() == Qt::LeftButton
        && !event->modifiers().testFlag(Qt::ShiftModifier)
        && !event->modifiers().testFlag(Qt::ControlModifier)) {
        setTextCursor(cursorForPosition(event->position().toPoint()));
    }
}

void ChatInputEdit::dragEnterEvent(QDragEnterEvent *event) {
    const QMimeData *mime = event->mimeData();
    if (mime != nullptr && (mime->hasImage() || mime->hasUrls())) {
        event->acceptProposedAction();
        return;
    }
    QPlainTextEdit::dragEnterEvent(event);
}

void ChatInputEdit::dropEvent(QDropEvent *event) {
    const QMimeData *mime = event->mimeData();
    if (mime != nullptr) {
        if (mime->hasUrls()) {
            QStringList paths;
            for (const QUrl &url : mime->urls()) {
                if (url.isLocalFile())
                    paths.append(url.toLocalFile());
            }
            if (!paths.isEmpty()) {
                emit filesDropped(paths);
                event->acceptProposedAction();
                return;
            }
        }
        if (mime->hasImage()) {
            const QImage image = qvariant_cast<QImage>(mime->imageData());
            if (!image.isNull()) {
                emit imagePasted(image);
                event->acceptProposedAction();
                return;
            }
        }
    }
    QPlainTextEdit::dropEvent(event);
}

void ChatInputEdit::inputMethodEvent(QInputMethodEvent *event) {
    QPlainTextEdit::inputMethodEvent(event);
    m_imeComposing = !event->preeditString().isEmpty();
    if (!event->commitString().isEmpty())
        m_imeComposing = false;
}

namespace {

/// 附件 chip（4.4.197，旧版 `pet/chat/widgets.py::AttachmentChip`）：34×34 预览 +
/// 文件名 + 「后缀 · 大小 B」+ 悬停出现的移除按钮。
class AttachmentChip : public QFrame {
public:
    AttachmentChip(const QString &name, const QString &suffix, qint64 sizeBytes,
                   const QImage &preview, const std::function<void()> &onRemove,
                   QWidget *parent)
        : QFrame(parent) {
        setObjectName(QStringLiteral("chatAttachmentChip"));
        setToolTip(name);
        auto *layout = new QHBoxLayout(this);
        layout->setContentsMargins(6, 4, 5, 4);
        layout->setSpacing(6);

        auto *previewLabel = new QLabel(this);
        previewLabel->setObjectName(QStringLiteral("chatAttachPreview"));
        previewLabel->setAlignment(Qt::AlignCenter);
        previewLabel->setFixedSize(34, 34);
        if (!preview.isNull()) {
            previewLabel->setPixmap(QPixmap::fromImage(preview).scaled(
                previewLabel->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
        } else {
            previewLabel->setText(suffix.isEmpty() ? QStringLiteral("文件") : suffix);
        }
        layout->addWidget(previewLabel);

        auto *labels = new QVBoxLayout;
        labels->setContentsMargins(0, 0, 0, 0);
        labels->setSpacing(0);
        auto *nameLabel = new QLabel(name, this);
        nameLabel->setObjectName(QStringLiteral("chatAttachName"));
        nameLabel->setMaximumWidth(150);
        labels->addWidget(nameLabel);
        auto *metaLabel =
            new QLabel(QStringLiteral("%1 · %2 B").arg(suffix.isEmpty() ? QStringLiteral("文件") : suffix)
                           .arg(sizeBytes),
                       this);
        metaLabel->setObjectName(QStringLiteral("chatAttachMeta"));
        labels->addWidget(metaLabel);
        layout->addLayout(labels);

        auto *remove = new QPushButton(QStringLiteral("×"), this);
        remove->setObjectName(QStringLiteral("chatAttachRemove"));
        remove->setToolTip(QStringLiteral("移除附件"));
        remove->setFixedSize(20, 20);
        remove->setCursor(Qt::PointingHandCursor);
        remove->hide();
        QObject::connect(remove, &QPushButton::clicked, this, onRemove);
        layout->addWidget(remove, 0, Qt::AlignTop);
        m_remove = remove;
    }

protected:
    void enterEvent(QEnterEvent *event) override {
        if (m_remove != nullptr)
            m_remove->show();
        QFrame::enterEvent(event);
    }
    void leaveEvent(QEvent *event) override {
        if (m_remove != nullptr)
            m_remove->hide();
        QFrame::leaveEvent(event);
    }

private:
    QPushButton *m_remove = nullptr;
};

/// 独立聊天窗自绘标题栏（旧版 widgets.py::ChatTitleBar）：无边框窗口拖动 +
/// 双击最大化/还原；标题栏内的按钮（最小化/关闭）自行接收事件不冒泡到拖动。
class ChatTitleBar : public QFrame {
public:
    explicit ChatTitleBar(QWidget *parent = nullptr) : QFrame(parent) {}

protected:
    void mousePressEvent(QMouseEvent *event) override {
        if (event->button() == Qt::LeftButton) {
            m_dragOffset = event->globalPosition().toPoint()
                           - window()->frameGeometry().topLeft();
            m_dragging = true;
            event->accept();
            return;
        }
        QFrame::mousePressEvent(event);
    }
    void mouseMoveEvent(QMouseEvent *event) override {
        if (m_dragging) {
            window()->move(event->globalPosition().toPoint() - m_dragOffset);
            event->accept();
            return;
        }
        QFrame::mouseMoveEvent(event);
    }
    void mouseReleaseEvent(QMouseEvent *event) override {
        m_dragging = false;
        m_dragOffset = QPoint();
        QFrame::mouseReleaseEvent(event);
    }
    void mouseDoubleClickEvent(QMouseEvent *event) override {
        if (event->button() == Qt::LeftButton) {
            QWidget *w = window();
            if (w->isMaximized())
                w->showNormal();
            else
                w->showMaximized();
            event->accept();
            return;
        }
        QFrame::mouseDoubleClickEvent(event);
    }

private:
    QPoint m_dragOffset;
    bool m_dragging = false;
};

/// 对话窗线条图标（旧版 modern 图标语言：单色细线、圆头），用于自绘按钮图标。
QPixmap chatGlyphPixmap(const QString &name, const QColor &color, int size = 16) {
    const int px = qMax(1, size);
    QPixmap pm(px, px);
    pm.fill(Qt::transparent);
    QPainter painter(&pm);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.scale(px / 16.0, px / 16.0);
    painter.setPen(QPen(color, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.setBrush(Qt::NoBrush);
    if (name == QLatin1String("send")) {
        painter.drawLine(QPointF(8.0, 13.0), QPointF(8.0, 3.0));
        painter.drawLine(QPointF(4.0, 7.0), QPointF(8.0, 3.0));
        painter.drawLine(QPointF(12.0, 7.0), QPointF(8.0, 3.0));
    } else if (name == QLatin1String("stop")) {
        painter.setBrush(color);
        painter.setPen(Qt::NoPen);
        painter.drawRoundedRect(QRectF(4.5, 4.5, 7.0, 7.0), 1.5, 1.5);
    } else if (name == QLatin1String("mic")) {
        painter.drawRoundedRect(QRectF(6.0, 2.4, 4.0, 7.2), 2.0, 2.0);
        painter.drawArc(QRectF(4.0, 5.6, 8.0, 6.4), 0, 180 * 16);
        painter.drawLine(QPointF(8.0, 12.0), QPointF(8.0, 14.2));
        painter.drawLine(QPointF(5.6, 14.2), QPointF(10.4, 14.2));
    } else if (name == QLatin1String("attach")) {
        painter.drawLine(QPointF(8.0, 3.0), QPointF(8.0, 13.0));
        painter.drawLine(QPointF(3.0, 8.0), QPointF(13.0, 8.0));
    } else if (name == QLatin1String("sidebar")) {
        painter.drawRoundedRect(QRectF(2.0, 3.0, 12.0, 10.0), 1.6, 1.6);
        painter.drawLine(QPointF(6.2, 3.0), QPointF(6.2, 13.0));
    } else if (name == QLatin1String("pin")) {
        QPainterPath path;
        path.moveTo(4.8, 2.6);
        path.lineTo(11.2, 2.6);
        path.lineTo(11.2, 9.4);
        path.lineTo(13.2, 11.0);
        path.lineTo(2.8, 11.0);
        path.lineTo(4.8, 9.4);
        path.closeSubpath();
        painter.drawPath(path);
        painter.drawLine(QPointF(8.0, 11.0), QPointF(8.0, 14.2));
    } else if (name == QLatin1String("minimize")) {
        painter.drawLine(QPointF(4.0, 8.0), QPointF(12.0, 8.0));
    } else if (name == QLatin1String("close")) {
        painter.drawLine(QPointF(4.0, 4.0), QPointF(12.0, 12.0));
        painter.drawLine(QPointF(12.0, 4.0), QPointF(4.0, 12.0));
    } else if (name == QLatin1String("plus")) {
        painter.drawEllipse(QPointF(8.0, 8.0), 5.8, 5.8);
        painter.drawLine(QPointF(8.0, 5.0), QPointF(8.0, 11.0));
        painter.drawLine(QPointF(5.0, 8.0), QPointF(11.0, 8.0));
    } else if (name == QLatin1String("volume") || name == QLatin1String("volume_off")) {
        // 旧版 D97 气泡朗读按钮：喇叭轮廓 + 声波；朗读中加叉号。
        painter.drawPolygon(QPolygonF{QPointF(2.2, 6.2), QPointF(5.0, 6.2),
                                      QPointF(8.4, 3.4), QPointF(8.4, 12.6),
                                      QPointF(5.0, 9.8), QPointF(2.2, 9.8)});
        if (name == QLatin1String("volume_off")) {
            painter.drawLine(QPointF(10.4, 5.4), QPointF(13.6, 10.6));
            painter.drawLine(QPointF(13.6, 5.4), QPointF(10.4, 10.6));
        } else {
            painter.drawArc(QRectF(8.6, 5.4, 3.0, 5.2), -60 * 16, 120 * 16);
            painter.drawArc(QRectF(10.0, 3.6, 4.6, 8.8), -55 * 16, 110 * 16);
        }
    }
    return pm;
}

QIcon chatGlyphIcon(const QString &name, const QColor &color, int size = 16) {
    return QIcon(chatGlyphPixmap(name, color, size));
}

}  // namespace

ChatWindow::ChatWindow(const uitheme::Theme &theme, QWidget *parent)
    : QDialog(parent), m_theme(theme) {
    applyTheme(m_theme);
    setWindowTitle(QStringLiteral("桌宠 · 对话"));
    setObjectName(QStringLiteral("chatWindow"));
    // 无边框自绘标题栏（旧版 widgets.py / legacy_widgets.py：两形态都 FramelessWindowHint）。
    setWindowFlags(Qt::Window | Qt::FramelessWindowHint);
    // 旧版 WA_TranslucentBackground + autoFillBackground(false)：圆角壳外是透明桌面，
    // 不透明窗口会把那圈白边画成黑框。
    setAttribute(Qt::WA_TranslucentBackground, true);
    setAutoFillBackground(false);
    // 旧版 widgets.py::ChatWindow 默认 960×700（最小 560×480），宽屏不挤侧栏与气泡。
    resize(960, 700);
    setMinimumSize(560, 480);
    setMaximumSize(1600, 1200);
    setAcceptDrops(true);
    setMouseTracking(true);
    setAttribute(Qt::WA_Hover, true);
    // 跟随重摆去抖（R56，旧版 `_follow_reposition_timer` 40ms 单次）。
    m_followTimer = new QTimer(this);
    m_followTimer->setSingleShot(true);
    m_followTimer->setInterval(40);
    connect(m_followTimer, &QTimer::timeout, this, [this]() { updateFollowPosition(); });
    // R61：流式回复打字机（旧版 widgets.py::_typewriter_timer 18ms）+ 长文 Markdown
    // 渲染节流（旧版 MessageBubble::_render_timer 单次 50–250ms，完成时立刻冲刷）。
    m_typewriterTimer = new QTimer(this);
    m_typewriterTimer->setInterval(18);
    connect(m_typewriterTimer, &QTimer::timeout, this, &ChatWindow::onTypewriterTick);
    m_streamRenderTimer = new QTimer(this);
    m_streamRenderTimer->setSingleShot(true);
    connect(m_streamRenderTimer, &QTimer::timeout, this,
            &ChatWindow::onStreamRenderTimeout);

    auto *root = new QHBoxLayout(this);
    root->setContentsMargins(10, 10, 10, 10);
    root->setSpacing(0);
    auto *shell = new QFrame(this);
    shell->setObjectName(QStringLiteral("chatShell"));
    auto *shellLayout = new QHBoxLayout(shell);
    shellLayout->setContentsMargins(1, 1, 1, 1);
    shellLayout->setSpacing(0);
    root->addWidget(shell);

    // ---- 左侧会话列表（旧版 modern_styles：品牌行 + 开启新对话 + 会话列表）----
    auto *sidebar = new QFrame(shell);
    m_sidebar = sidebar;
    sidebar->setObjectName(QStringLiteral("chatSidebar"));
    sidebar->setFixedWidth(215);
    auto *sidebarLayout = new QVBoxLayout(sidebar);
    sidebarLayout->setContentsMargins(14, 16, 14, 12);
    sidebarLayout->setSpacing(8);

    auto *brandRow = new QHBoxLayout;
    brandRow->setContentsMargins(2, 0, 2, 4);
    brandRow->setSpacing(8);
    auto *brandLabel = new QLabel(sidebar);
    brandLabel->setObjectName(QStringLiteral("chatBrand"));
    brandRow->addWidget(brandLabel, 1);
    sidebarLayout->addLayout(brandRow);

    // 与旧版一致的「开启新对话」入口（DSH 投影下给出提示，会话实际由 DSH 按档创建）；
    // 改名 / 删除 / 清空不提供（用户口径：和旧版规则保持一致）。
    auto *sidebarNew = new QPushButton(QStringLiteral("开启新对话"), sidebar);
    sidebarNew->setObjectName(QStringLiteral("chatSidebarNewButton"));
    sidebarNew->setIcon(chatGlyphIcon(QStringLiteral("plus"), QColor(QStringLiteral("#326de6")), 16));
    sidebarNew->setCursor(Qt::PointingHandCursor);
    sidebarNew->setToolTip(QStringLiteral("在 DSH 里新建档即可开启新对话"));
    sidebarNew->setAccessibleName(QStringLiteral("开启新对话"));
    sidebarLayout->addWidget(sidebarNew);
    connect(sidebarNew, &QPushButton::clicked, this, &ChatWindow::newSession);

    auto *sessionHeader = new QHBoxLayout;
    sessionHeader->setContentsMargins(0, 6, 0, 0);
    sessionHeader->setSpacing(4);
    auto *sessionTitle = new QLabel(QStringLiteral("会话"), sidebar);
    sessionTitle->setObjectName(QStringLiteral("chatSessionTitle"));
    sessionHeader->addWidget(sessionTitle, 1);
    sidebarLayout->addLayout(sessionHeader);
    m_sessionEmpty = new QLabel(QString(), sidebar);
    m_sessionEmpty->setObjectName(QStringLiteral("chatEmpty"));
    m_sessionEmpty->setWordWrap(true);
    m_sessionEmpty->setAlignment(Qt::AlignTop | Qt::AlignHCenter);
    m_sessionEmpty->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    m_sessionEmpty->setVisible(false);
    sidebarLayout->addWidget(m_sessionEmpty);
    m_sessionList = new QListWidget(sidebar);
    m_sessionList->setObjectName(QStringLiteral("chatSessionList"));
    sidebarLayout->addWidget(m_sessionList, 1);
    // 显式弹簧：空态/隐藏会话列表时把剩余空间全留给中部，避免各块被均分导致错位。
    sidebarLayout->addStretch(1);
    // 底部只保留「跟随桌宠」：改名/删除/清空三个入口移除（会话归 DSH 管理）。
    auto *sidebarFooter = new QFrame(sidebar);
    sidebarFooter->setObjectName(QStringLiteral("chatSidebarFooter"));
    auto *footerLayout = new QHBoxLayout(sidebarFooter);
    footerLayout->setContentsMargins(0, 4, 0, 0);
    footerLayout->setSpacing(2);
    auto makeSessionButton = [](const QString &text, const QString &tip,
                                const QString &accessible, const QString &objectName,
                                QWidget *parent) {
        auto *button = new QPushButton(text, parent);
        button->setObjectName(objectName);
        button->setToolTip(tip);
        button->setAccessibleName(accessible);
        button->setCursor(Qt::PointingHandCursor);
        return button;
    };
    m_followButton = makeSessionButton(
        QStringLiteral("跟随桌宠"), QStringLiteral("桌宠移动时对话窗跟随到旁边"),
        QStringLiteral("跟随桌宠"), QStringLiteral("chatFollowButton"), sidebarFooter);
    m_followButton->setCheckable(true);
    footerLayout->addWidget(m_followButton, 1);
    sidebarLayout->addWidget(sidebarFooter);
    connect(m_followButton, &QPushButton::clicked, this, [this](bool checked) {
        setFollowPet(checked);
        emit followToggled(checked);
    });
    shellLayout->addWidget(sidebar);

    auto *mainArea = new QWidget(shell);
    mainArea->setObjectName(QStringLiteral("chatMain"));
    auto *mainLayout = new QVBoxLayout(mainArea);
    mainLayout->setContentsMargins(0, 0, 0, 0);
    mainLayout->setSpacing(0);
    shellLayout->addWidget(mainArea, 1);

    // ---- 头部：会话标题 + 状态副标题（左），窗口按钮组（右；自绘标题栏兼拖动句柄）----
    auto *header = new ChatTitleBar(mainArea);
    header->setObjectName(QStringLiteral("chatHeader"));
    auto *headerLayout = new QHBoxLayout(header);
    headerLayout->setContentsMargins(20, 12, 14, 10);
    headerLayout->setSpacing(6);
    auto *titleCol = new QVBoxLayout;
    titleCol->setContentsMargins(0, 0, 0, 0);
    titleCol->setSpacing(2);
    m_titleLabel = new QLabel(QStringLiteral("AI 对话"), header);
    m_titleLabel->setObjectName(QStringLiteral("chatTitle"));
    titleCol->addWidget(m_titleLabel);
    auto *subRow = new QHBoxLayout;
    subRow->setContentsMargins(0, 0, 0, 0);
    subRow->setSpacing(4);
    m_statusDot = new QLabel(QStringLiteral("●"), header);
    m_statusDot->setObjectName(QStringLiteral("chatStatusDot"));
    m_statusDot->setProperty("state", QStringLiteral("off"));
    m_connLabel = new QLabel(header);
    m_connLabel->setObjectName(QStringLiteral("chatSubtitle"));
    subRow->addWidget(m_statusDot);
    subRow->addWidget(m_connLabel, 1);
    titleCol->addLayout(subRow);
    headerLayout->addLayout(titleCol, 1);

    m_sidebarToggle = new QPushButton(header);
    m_sidebarToggle->setObjectName(QStringLiteral("chatSidebarToggle"));
    m_sidebarToggle->setIcon(chatGlyphIcon(QStringLiteral("sidebar"), QColor(QStringLiteral("#252a32")), 16));
    m_sidebarToggle->setToolTip(QStringLiteral("显示或隐藏会话侧栏"));
    m_sidebarToggle->setCheckable(true);
    m_sidebarToggle->setChecked(true);
    m_sidebarToggle->setCursor(Qt::PointingHandCursor);
    connect(m_sidebarToggle, &QPushButton::toggled, this, [this](bool on) {
        if (m_uiStyle != QLatin1String("classic") && m_sidebar != nullptr)
            m_sidebar->setVisible(on);
    });
    m_pinButton = new QPushButton(header);
    m_pinButton->setObjectName(QStringLiteral("chatPinButton"));
    m_pinButton->setIcon(chatGlyphIcon(QStringLiteral("pin"), QColor(QStringLiteral("#252a32")), 16));
    m_pinButton->setToolTip(QStringLiteral("窗口置顶"));
    m_pinButton->setAccessibleName(QStringLiteral("窗口置顶"));
    m_pinButton->setCheckable(true);
    m_pinButton->setCursor(Qt::PointingHandCursor);
    connect(m_pinButton, &QPushButton::clicked, this, [this](bool checked) {
        setWindowPinned(checked);
        emit pinToggled(checked);
    });
    auto *minimizeButton = new QPushButton(header);
    minimizeButton->setObjectName(QStringLiteral("window-minimize-button"));
    minimizeButton->setIcon(chatGlyphIcon(QStringLiteral("minimize"), QColor(QStringLiteral("#252a32")), 16));
    minimizeButton->setToolTip(QStringLiteral("最小化"));
    minimizeButton->setAccessibleName(QStringLiteral("最小化聊天窗口"));
    minimizeButton->setCursor(Qt::PointingHandCursor);
    auto *closeButton = new QPushButton(header);
    closeButton->setObjectName(QStringLiteral("window-close-button"));
    closeButton->setIcon(chatGlyphIcon(QStringLiteral("close"), QColor(QStringLiteral("#252a32")), 16));
    closeButton->setToolTip(QStringLiteral("关闭"));
    closeButton->setAccessibleName(QStringLiteral("关闭聊天窗口"));
    closeButton->setCursor(Qt::PointingHandCursor);
    headerLayout->addWidget(m_sidebarToggle);
    headerLayout->addWidget(m_pinButton);
    headerLayout->addWidget(minimizeButton);
    headerLayout->addWidget(closeButton);
    connect(minimizeButton, &QPushButton::clicked, this, &QWidget::showMinimized);
    connect(closeButton, &QPushButton::clicked, this, &QWidget::close);
    mainLayout->addWidget(header);

    m_sessionLabel = new QLabel(header);
    m_sessionLabel->setObjectName(QStringLiteral("chatSessionLabel"));
    m_sessionLabel->setVisible(false);
    mainLayout->addWidget(m_sessionLabel);
    // M4-T44：classic（肥鱼牌小手机）风格没有左侧侧栏，会话选择改在头部下拉
    // （对齐旧版 legacy_widgets.ChatWindow 的 session_combo），与侧栏同源投影。
    auto *classicSessionRow = new QWidget(header);
    m_classicSessionRow = classicSessionRow;
    auto *classicSessionLayout = new QHBoxLayout(classicSessionRow);
    classicSessionLayout->setContentsMargins(12, 4, 12, 4);
    classicSessionLayout->setSpacing(6);
    classicSessionLayout->addWidget(new QLabel(QStringLiteral("会话"), classicSessionRow));
    m_sessionCombo = new QComboBox(classicSessionRow);
    m_sessionCombo->setObjectName(QStringLiteral("chatSessionCombo"));
    classicSessionLayout->addWidget(m_sessionCombo, 1);
    // classic 顶栏只保留会话下拉（同样不提供新建/改名/删除/清空）。
    classicSessionRow->setVisible(false);
    mainLayout->addWidget(classicSessionRow);

    // ---- 会话栈：每会话一个独立气泡区（视图按需在 activateRow/投影重建时加入）----
    m_sessionStack = new QStackedWidget(mainArea);
    m_sessionStack->setObjectName(QStringLiteral("chatSessionStack"));
    mainLayout->addWidget(m_sessionStack, 1);

    // ---- composer：浮动圆角输入卡片（旧版 floating-composer / chat-composer）----
    auto *composerArea = new QWidget(mainArea);
    auto *composerAreaLayout = new QVBoxLayout(composerArea);
    composerAreaLayout->setContentsMargins(24, 6, 24, 10);
    composerAreaLayout->setSpacing(4);
    auto *composer = new QFrame(composerArea);
    composer->setObjectName(QStringLiteral("chatComposer"));
    auto *composerLayout = new QVBoxLayout(composer);
    composerLayout->setContentsMargins(14, 10, 10, 8);
    composerLayout->setSpacing(6);

    // 附件 chip 条（输入区内）：34×34 预览 + 文件名 + 移除按钮，悬停显隐。
    m_attachStrip = new QFrame(composer);
    m_attachStrip->setObjectName(QStringLiteral("chatAttachChip"));
    m_attachLayout = new QHBoxLayout(m_attachStrip);
    m_attachLayout->setContentsMargins(0, 0, 0, 2);
    m_attachLayout->setSpacing(5);
    m_attachStrip->setVisible(false);
    composerLayout->addWidget(m_attachStrip);

    m_input = new ChatInputEdit(composer);
    m_input->setObjectName(QStringLiteral("chatInput"));
    m_input->setPlaceholderText(
        QStringLiteral("和桌宠说点什么…  Enter 发送，Shift+Enter 换行；可拖入图片/文本文件"));
    m_input->setMinimumHeight(36);
    m_input->setMaximumHeight(68);
    m_input->installEventFilter(this);
    connect(m_input, &ChatInputEdit::filesDropped, this, &ChatWindow::handlePaths);
    connect(m_input, &ChatInputEdit::imagePasted, this, [this](const QImage &image) {
        QBuffer buffer;
        buffer.open(QIODevice::WriteOnly);
        image.save(&buffer, "PNG");
        QString error;
        if (!addImageData(QStringLiteral("粘贴图片.png"), buffer.data(), &error))
            appendNotice(QStringLiteral("⚠ ").append(error));
    });
    composerLayout->addWidget(m_input);

    auto *toolbarRow = new QHBoxLayout;
    toolbarRow->setContentsMargins(0, 0, 0, 0);
    toolbarRow->setSpacing(4);
    m_pickImage = new QPushButton(composer);
    m_pickImage->setObjectName(QStringLiteral("chatAttachButton"));
    m_pickImage->setIcon(chatGlyphIcon(QStringLiteral("plus"), QColor(QStringLiteral("#252a32")), 16));
    m_pickImage->setToolTip(QStringLiteral("添加图片或文本附件"));
    m_pickImage->setAccessibleName(QStringLiteral("添加附件"));
    m_pickImage->setCursor(Qt::PointingHandCursor);
    m_pickImage->setFixedSize(29, 29);
    // D97：语音输入沿用旧版——麦克风图标按钮放在发送键左侧，录音中变停止方框并
    // 出现 ✕ 取消；有转写能力（DSH 连接可用）才显示，否则不摆。
    m_micButton = new QPushButton(composer);
    m_micButton->setObjectName(QStringLiteral("chatMicButton"));
    m_micButton->setIcon(chatGlyphIcon(QStringLiteral("mic"), QColor(QStringLiteral("#252a32")), 16));
    m_micButton->setCursor(Qt::PointingHandCursor);
    m_micButton->setToolTip(QStringLiteral("语音输入"));
    m_micButton->setAccessibleName(QStringLiteral("语音输入"));
    m_micButton->setFixedSize(29, 29);
    m_micButton->hide();
    m_voiceCancelButton = new QPushButton(composer);
    m_voiceCancelButton->setObjectName(QStringLiteral("chatVoiceCancelButton"));
    m_voiceCancelButton->setIcon(chatGlyphIcon(QStringLiteral("close"), QColor(QStringLiteral("#252a32")), 16));
    m_voiceCancelButton->setToolTip(QStringLiteral("取消录音"));
    m_voiceCancelButton->setAccessibleName(QStringLiteral("取消录音"));
    m_voiceCancelButton->setCursor(Qt::PointingHandCursor);
    m_voiceCancelButton->setFixedSize(29, 29);
    m_voiceCancelButton->hide();
    m_retryButton = new QPushButton(QStringLiteral("重试"), composer);
    m_retryButton->setObjectName(QStringLiteral("chatRetryButton"));
    m_retryButton->setCursor(Qt::PointingHandCursor);
    m_retryButton->setToolTip(QStringLiteral("重发上一条消息"));
    m_retryButton->setVisible(false);
    m_composerHint = new QLabel(QStringLiteral("内容会保存到当前角色的本地会话"), composer);
    m_composerHint->setObjectName(QStringLiteral("chatComposerHint"));
    m_voiceHintTimer = new QTimer(this);
    m_voiceHintTimer->setSingleShot(true);
    connect(m_voiceHintTimer, &QTimer::timeout, this, [this]() {
        resetComposerHint();
    });
    m_send = new QPushButton(composer);
    m_send->setObjectName(QStringLiteral("chatSend"));
    m_send->setIcon(chatGlyphIcon(QStringLiteral("send"), QColor(QStringLiteral("#ffffff")), 16));
    m_send->setToolTip(QStringLiteral("发送"));
    m_send->setAccessibleName(QStringLiteral("发送"));
    m_send->setDefault(true);
    m_send->setCursor(Qt::PointingHandCursor);
    toolbarRow->addWidget(m_pickImage);
    toolbarRow->addWidget(m_retryButton);
    toolbarRow->addWidget(m_composerHint, 1);
    toolbarRow->addWidget(m_micButton);
    toolbarRow->addWidget(m_voiceCancelButton);
    toolbarRow->addWidget(m_send);
    composerLayout->addLayout(toolbarRow);
    composer->setMaximumWidth(620);
    auto *composerRow = new QHBoxLayout;
    composerRow->setContentsMargins(0, 0, 0, 0);
    composerRow->setSpacing(0);
    composerRow->addStretch(1);
    composerRow->addWidget(composer, 12);
    composerRow->addStretch(1);
    composerAreaLayout->addLayout(composerRow);

    // ---- 底部状态行：状态提示 + classic 缩放手柄 ----
    auto *toolRow = new QHBoxLayout;
    toolRow->setContentsMargins(20, 0, 20, 0);
    toolRow->setSpacing(6);
    m_status = new QLabel(QStringLiteral("空闲"), composerArea);
    m_status->setObjectName(QStringLiteral("chatNotice"));
    m_status->setVisible(false);
    toolRow->addWidget(m_status, 1);
    m_sizeGrip = new QSizeGrip(composerArea);
    m_sizeGrip->setObjectName(QStringLiteral("chatSizeGrip"));
    m_sizeGrip->setFixedSize(16, 16);
    m_sizeGrip->setVisible(false);
    toolRow->addWidget(m_sizeGrip, 0, Qt::AlignBottom);
    composerAreaLayout->addLayout(toolRow);
    mainLayout->addWidget(composerArea);

    connect(m_sessionList, &QListWidget::currentRowChanged, this, [this](int row) {
        activateRow(row, true);
    });
    // 会话右键只保留「置顶 / 取消置顶」（改名/删除归 DSH，不提供）。
    m_sessionList->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_sessionList, &QListWidget::customContextMenuRequested,
            this, &ChatWindow::onSessionContextMenu);
    // M4-T44：classic 顶部会话下拉选中 → 映射到 m_sessionList 对应行（下拉 UserRole
    // 存的是列表行号；档名分组头不可选，已排除）。
    connect(m_sessionCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            [this](int index) {
                if (index < 0)
                    return;
                const int row = m_sessionCombo->itemData(index).toInt();
                if (row >= 0 && row < m_sessionList->count())
                    activateRow(row, true);
            });
    connect(m_send, &QPushButton::clicked, this, &ChatWindow::submitInput);
    connect(m_micButton, &QPushButton::clicked, this, &ChatWindow::micToggleRequested);
    connect(m_voiceCancelButton, &QPushButton::clicked, this,
            &ChatWindow::recordingCancelRequested);
    connect(m_retryButton, &QPushButton::clicked, this, [this]() {
        m_retryButton->hide();
        emit retryRequested();
    });
    connect(m_pickImage, &QPushButton::clicked, this, [this]() {
        const QStringList paths = QFileDialog::getOpenFileNames(
            this, QStringLiteral("选择附件"),
            QString(),
            QStringLiteral("支持的文件 (*.txt *.md *.json *.csv *.py *.log *.yaml *.yml *.xml "
                           "*.png *.jpg *.jpeg *.webp *.gif);;所有文件 (*)"));
        if (!paths.isEmpty())
            handlePaths(paths);
    });

    setConnectionState(false, QString(), QString());
    // 首屏构完后按角色主题刷新头像首字与线条图标颜色（applyTheme 前一次调用时控件尚未建）。
    applyTheme(m_theme);
    // 初始不摆任何本地会话：等控制器连上 DSH 后由总览投影填充。
    setProjectedSessions({}, QStringLiteral("正在连接 DSH…"));
}

// ── 会话视图（M4-T11R）──────────────────────────────────────────────────

ChatWindow::SessionView &ChatWindow::sessionView(const QString &entry) {
    auto it = m_views.find(entry);
    if (it != m_views.end())
        return it.value();
    SessionView view;
    auto *scroll = new QScrollArea(m_sessionStack);
    scroll->setObjectName(QStringLiteral("chatScroll"));
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    view.host = new QWidget(scroll);
    view.host->setObjectName(QStringLiteral("chatBubbleHost"));
    view.layout = new QVBoxLayout(view.host);
    view.layout->setContentsMargins(16, 14, 16, 14);
    view.layout->setSpacing(10);
    view.empty = new QLabel(QStringLiteral("有什么可以帮你的吗？\n和桌宠开始一段新的对话"),
                            view.host);
    view.empty->setObjectName(QStringLiteral("chatEmpty"));
    view.empty->setAlignment(Qt::AlignCenter);
    view.empty->setMinimumHeight(240);
    view.empty->setAlignment(Qt::AlignCenter);
    view.layout->addWidget(view.empty, 0, Qt::AlignHCenter);
    view.layout->addStretch(1);
    scroll->setWidget(view.host);
    view.scrollHost = scroll;
    // 4.4.95：贴底跟随（旧版「由 rangeChanged 反复追平」口径）——富文本气泡的
    // 高度是延迟计算的，单次 singleShot 猜不准；范围变化时若用户本来就贴在
    // 底部（或刚创建），就一路追平到底；用户往上翻阅时不再打扰。
    QScrollBar *bar = scroll->verticalScrollBar();
    bar->setProperty("lastMax", 0);
    connect(bar, &QScrollBar::valueChanged, view.host, [this, bar](int value) {
        m_followOutput = (bar->maximum() - value) <= 24;
    });
    connect(bar, &QScrollBar::rangeChanged, view.host,
            [bar](int, int maxV) {
                const int lastMax = bar->property("lastMax").toInt();
                bar->setProperty("lastMax", maxV);
                if (lastMax <= 0 || bar->value() + 12 >= lastMax)
                    bar->setValue(maxV);
            });
    it = m_views.insert(entry, view);
    return it.value();
}

bool ChatWindow::activateRow(int row, bool notify) {
    if (m_multiSelectMode)
        return false;  // 批量管理模式下点击只切换勾选，不切会话（旧版 select_session 口径）
    if (row < 0 || row >= m_sessionList->count())
        return false;
    QListWidgetItem *item = m_sessionList->item(row);
    if (item == nullptr)
        return false;
    const QString entry = item->data(Qt::UserRole).toString();
    if (entry.isEmpty())
        return false;  // 档名分组头不可选
    const QString sessionId = item->data(Qt::UserRole + 1).toString();
    const QString key = item->data(Qt::UserRole + 2).toString().isEmpty()
                            ? (sessionId.isEmpty() ? entry : sessionId)
                            : item->data(Qt::UserRole + 2).toString();
    const bool changed =
        (m_activeKey != key || m_activeEntry != entry || m_activeSessionId != sessionId);
    if (m_sessionList->currentRow() != row) {
        m_sessionList->blockSignals(true);
        m_sessionList->setCurrentRow(row);
        m_sessionList->blockSignals(false);
    }
    m_activeEntry = entry;
    m_activeSessionId = sessionId;
    m_activeKey = key;
    (void)sessionView(key);
    if (m_sessionStack != nullptr) {
        if (m_sessionStack->indexOf(m_views.value(key).scrollHost) < 0)
            m_sessionStack->addWidget(m_views.value(key).scrollHost);
        m_sessionStack->setCurrentWidget(m_views.value(key).scrollHost);
    }
    updateComposerLock();
    syncSessionCombo();
    if (notify && changed)
        emit sessionSelected(entry, sessionId);
    return true;
}

void ChatWindow::switchSession(const QString &entry) {
    if (entry.isEmpty())
        return;
    // M4-T39：优先选投影里该入口的行（同入口多档时先取列表第一行；解析完成后
    // 由 selectProjectedSession 对齐到当前绑定档的会话）。
    for (int row = 0; row < m_sessionList->count(); ++row) {
        QListWidgetItem *item = m_sessionList->item(row);
        if (item != nullptr && item->data(Qt::UserRole).toString() == entry) {
            activateRow(row, true);
            QTimer::singleShot(0, this, [this]() { scrollToBottom(true); });
            return;
        }
    }
    // 侧栏没有这一项时不往列表里造本地占位会话（只同步 DSH 真实会话）：
    // 记下投递入口与视图键即可，等 DSH 解析/总览回来再补成真实会话行。
    m_activeEntry = entry;
    m_activeSessionId.clear();
    m_activeKey = entry;
    SessionView &view = sessionView(entry);
    if (m_sessionStack != nullptr) {
        if (m_sessionStack->indexOf(view.scrollHost) < 0)
            m_sessionStack->addWidget(view.scrollHost);
        m_sessionStack->setCurrentWidget(view.scrollHost);
    }
    updateComposerLock();
    syncSessionCombo();
    QTimer::singleShot(0, this, [this]() { scrollToBottom(true); });
}

void ChatWindow::switchToSession(const QString &entry, const QString &sessionId) {
    if (!sessionId.isEmpty()) {
        for (int row = 0; row < m_sessionList->count(); ++row) {
            QListWidgetItem *item = m_sessionList->item(row);
            if (item != nullptr && item->data(Qt::UserRole).toString() == entry
                && item->data(Qt::UserRole + 1).toString() == sessionId) {
                activateRow(row, true);
                QTimer::singleShot(0, this, [this]() { scrollToBottom(); });
                return;
            }
        }
    }
    switchSession(entry);
}

bool ChatWindow::selectProjectedSession(const QString &entry, const QString &sessionId) {
    if (sessionId.isEmpty())
        return false;
    for (int row = 0; row < m_sessionList->count(); ++row) {
        QListWidgetItem *item = m_sessionList->item(row);
        if (item != nullptr && item->data(Qt::UserRole).toString() == entry
            && item->data(Qt::UserRole + 1).toString() == sessionId) {
            activateRow(row, false);  // 静默对齐：历史由调用方拉取
            return true;
        }
    }
    return false;
}

bool ChatWindow::forceSelectSession(const QString &entry, const QString &sessionId) {
    if (entry.isEmpty() || sessionId.isEmpty())
        return false;
    if (selectProjectedSession(entry, sessionId))
        return true;
    auto *item = new QListWidgetItem(sessionDisplayName(entry), m_sessionList);
    item->setData(Qt::UserRole, entry);
    item->setData(Qt::UserRole + 1, sessionId);
    item->setData(Qt::UserRole + 2, sessionId);
    item->setToolTip(sessionId);
    m_sessionList->setVisible(true);
    m_sessionEmpty->setVisible(false);
    activateRow(m_sessionList->count() - 1, false);
    QTimer::singleShot(0, this, [this]() { scrollToBottom(true); });
    return true;
}

void ChatWindow::setSessionEntries(const QStringList &entries, const QString &emptyHint) {
    // 顺序对齐旧版 D103：AI 对话 → 看看屏幕 → 截图提问 → 文件识别 → 其余。
    QStringList ordered = entries;
    std::stable_sort(ordered.begin(), ordered.end(),
                     [](const QString &a, const QString &b) {
                         return sessionEntryRank(a) < sessionEntryRank(b);
                     });
    QList<ProjectedSession> sessions;
    for (const QString &entry : ordered)
        sessions.append(ProjectedSession{entry, QString(), QString(), QString()});
    setProjectedSessions(sessions, emptyHint);
}

void ChatWindow::setProjectedSessions(const QList<ProjectedSession> &sessions,
                                      const QString &emptyHint) {
    // M4-T39：按档分组（旧版 D103：档名分组头 + 每 (入口, 档) 一条真会话，行上显示
    // 功能名、完整 DSH 标题进 tooltip）；组内按入口顺序（AI 对话/看看屏幕/截图提问/文件识别）。
    struct Group {
        QString slotName;
        QList<ProjectedSession> rows;
    };
    QList<Group> groups;
    QSet<QString> seen;
    for (const ProjectedSession &session : sessions) {
        const QString entry = session.entry.trimmed();
        if (entry.isEmpty())
            continue;
        const QString dedupe = entry + QChar(0x1f) + session.sessionId;
        if (seen.contains(dedupe))
            continue;
        seen.insert(dedupe);
        int groupIndex = -1;
        for (int i = 0; i < groups.size(); ++i) {
            if (groups.at(i).slotName == session.slotName) {
                groupIndex = i;
                break;
            }
        }
        if (groupIndex < 0) {
            groups.append(Group{session.slotName, {}});
            groupIndex = groups.size() - 1;
        }
        groups[groupIndex].rows.append(session);
    }
    const auto hasPinned = [this](const QList<ProjectedSession> &rows) {
        for (const ProjectedSession &row : rows) {
            if (m_pinnedSessions.contains(row.sessionId))
                return true;
        }
        return false;
    };
    std::stable_sort(groups.begin(), groups.end(),
                     [&hasPinned](const Group &a, const Group &b) {
                         return hasPinned(a.rows) && !hasPinned(b.rows);
                     });
    for (Group &group : groups) {
        std::stable_sort(group.rows.begin(), group.rows.end(),
                         [this](const ProjectedSession &a, const ProjectedSession &b) {
                             const bool pa = m_pinnedSessions.contains(a.sessionId);
                             const bool pb = m_pinnedSessions.contains(b.sessionId);
                             if (pa != pb)
                                 return pa;
                             return sessionEntryRank(a.entry) < sessionEntryRank(b.entry);
                         });
    }

    const QString previousKey = m_activeKey;
    const QString previousEntry = m_activeEntry;
    if (!sessions.isEmpty()) {
        // 有真实会话了：把空态占位视图撤掉，避免残留在会话栈里。
        auto emptyView = m_views.find(QString());
        if (emptyView != m_views.end()) {
            if (m_sessionStack != nullptr && emptyView->scrollHost != nullptr) {
                m_sessionStack->removeWidget(emptyView->scrollHost);
                emptyView->scrollHost->deleteLater();
            }
            m_views.erase(emptyView);
        }
    }
    m_sessionList->blockSignals(true);
    m_sessionList->clear();
    int preferredRow = -1;
    int entryFallbackRow = -1;
    for (const Group &group : groups) {
        if (!group.slotName.isEmpty()) {
            auto *header = new QListWidgetItem(group.slotName, m_sessionList);
            header->setFlags(Qt::NoItemFlags);
            header->setData(Qt::UserRole, QVariant());
            header->setData(Qt::UserRole + 1, QVariant());
            header->setData(Qt::UserRole + 2, QVariant());
            header->setForeground(QColor(QStringLiteral("#6e7781")));
        }
        for (const ProjectedSession &session : group.rows) {
            (void)sessionView(session.sessionId.isEmpty() ? session.entry : session.sessionId);
            const bool pinned = m_pinnedSessions.contains(session.sessionId);
            auto *item = new QListWidgetItem(
                (pinned ? QStringLiteral("[置顶] ") : QString())
                    + sessionDisplayName(session.entry),
                m_sessionList);
            const QString key = session.sessionId.isEmpty() ? session.entry : session.sessionId;
            item->setData(Qt::UserRole, session.entry);
            item->setData(Qt::UserRole + 1, session.sessionId);
            item->setData(Qt::UserRole + 2, key);
            QString tooltip = !session.title.isEmpty()
                                  ? session.title
                                  : (!session.sessionId.isEmpty() ? session.sessionId : QString());
            if (pinned && !tooltip.isEmpty())
                tooltip += QStringLiteral(" · 已置顶");
            else if (pinned)
                tooltip = QStringLiteral("已置顶");
            if (!tooltip.isEmpty())
                item->setToolTip(tooltip);
            const int row = m_sessionList->count() - 1;
            if (key == previousKey && preferredRow < 0)
                preferredRow = row;
            if (session.entry == previousEntry && entryFallbackRow < 0)
                entryFallbackRow = row;
        }
    }
    m_sessionList->blockSignals(false);
    const bool empty = (m_sessionList->count() == 0);
    m_sessionList->setVisible(!empty);
    m_sessionEmpty->setVisible(empty);
    if (empty) {
        m_activeEntry.clear();
        m_activeSessionId.clear();
        m_activeKey.clear();
        const QString hint = emptyHint.isEmpty() ? QStringLiteral("DSH 里还没有会话")
                                                 : emptyHint;
        m_sessionEmpty->setText(hint);
        // 未连接 / 拉取失败 / 正在连接：不展示任何旧对话，清掉所有会话视图，
        // 主区也只留空态说明（旧版 _show_dsh_unavailable 口径）。
        if (m_sessionStack != nullptr) {
            for (SessionView &view : m_views) {
                if (view.scrollHost != nullptr) {
                    m_sessionStack->removeWidget(view.scrollHost);
                    view.scrollHost->deleteLater();
                }
            }
            m_views.clear();
        }
        SessionView &placeholder = sessionView(QString());
        placeholder.empty->setText(hint);
        placeholder.empty->setVisible(true);
        if (m_sessionStack != nullptr) {
            m_sessionStack->addWidget(placeholder.scrollHost);
            m_sessionStack->setCurrentWidget(placeholder.scrollHost);
        }
        updateComposerLock();
        syncSessionCombo();
        return;
    }
    // 选中优先级：原会话仍在 → 原入口的第一条 → 首条可选行（跳过档名分组头）。
    if (preferredRow < 0)
        preferredRow = entryFallbackRow;
    if (preferredRow < 0) {
        for (int row = 0; row < m_sessionList->count(); ++row) {
            if (!m_sessionList->item(row)->data(Qt::UserRole).toString().isEmpty()) {
                preferredRow = row;
                break;
            }
        }
    }
    if (preferredRow < 0)
        return;
    activateRow(preferredRow, false);
    QTimer::singleShot(0, this, [this]() { scrollToBottom(); });
}

void ChatWindow::scrollToBottom(bool force) {
    if (!force && !m_followOutput)
        return;
    SessionView &view = sessionView(m_activeKey);
    QScrollArea *scroll = qobject_cast<QScrollArea *>(view.scrollHost);
    if (scroll != nullptr)
        scroll->verticalScrollBar()->setValue(scroll->verticalScrollBar()->maximum());
}

void ChatWindow::addRow(SessionView &view, QWidget *row) {
    view.empty->setVisible(false);
    // stretch 固定占最后一格：新行插到它前面。
    view.layout->insertWidget(view.layout->count() - 1, row);
    QTimer::singleShot(0, this, [this]() { scrollToBottom(); });
}

QWidget *ChatWindow::makeBubbleActions(QWidget *parent, const QString &rawText,
                                       bool userSide) {
    auto *actions = new QWidget(parent);
    actions->setObjectName(QStringLiteral("message-tools"));
    auto *layout = new QHBoxLayout(actions);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(4);
    auto *copyBtn = new QPushButton(QStringLiteral("复制"), actions);
    copyBtn->setObjectName(QStringLiteral("message-copy-button"));
    copyBtn->setFlat(true);
    copyBtn->setToolTip(QStringLiteral("复制原文（Markdown）"));
    copyBtn->setProperty("bubbleText", rawText);
    connect(copyBtn, &QPushButton::clicked, this, [this]() {
        if (auto *btn = qobject_cast<QPushButton *>(sender())) {
            if (QClipboard *clipboard = QGuiApplication::clipboard())
                clipboard->setText(btn->property("bubbleText").toString());
        }
    });
    layout->addWidget(copyBtn);
    if (!userSide) {
        auto *speakBtn = new QPushButton(actions);
        speakBtn->setObjectName(QStringLiteral("message-speak-button"));
        speakBtn->setIcon(chatGlyphIcon(QStringLiteral("volume"),
                                        QColor(QStringLiteral("#4b5563")), 16));
        speakBtn->setIconSize(QSize(16, 16));
        speakBtn->setFixedSize(26, 26);
        speakBtn->setFlat(true);
        speakBtn->setCheckable(true);
        speakBtn->setVisible(m_speakAvailable);
        speakBtn->setToolTip(QStringLiteral("朗读这条回复"));
        speakBtn->setAccessibleName(QStringLiteral("朗读这条回复"));
        speakBtn->setProperty("bubbleText", rawText);
        connect(speakBtn, &QPushButton::clicked, this, [this]() {
            if (auto *btn = qobject_cast<QPushButton *>(sender()))
                emit bubbleSpeakToggled(btn->property("bubbleText").toString());
        });
        layout->addWidget(speakBtn);
        m_bubbleSpeakButtons.append(speakBtn);
    }
    layout->addStretch(1);
    return actions;
}

QWidget *ChatWindow::makeBubbleRow(SessionView &view, const QString &metaText,
                                   const QString &escapedBody, const QString &rawText,
                                   const QString &transcriptRow, bool userSide,
                                   const QList<QImage> &images) {
    auto *column = new QWidget(view.host);
    auto *layout = new QVBoxLayout(column);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(3);
    if (!metaText.isEmpty()) {
        auto *meta = new QLabel(metaText, column);
        meta->setObjectName(QStringLiteral("bubbleMeta"));
        layout->addWidget(meta);
    }
    auto *bubble = new QLabel(escapedBody, column);
    bubble->setObjectName(userSide ? QStringLiteral("userBubble")
                                   : QStringLiteral("assistantBubble"));
    bubble->setTextFormat(Qt::RichText);
    bubble->setWordWrap(true);
    bubble->setMaximumWidth(460);
    if (userSide) {
        bubble->setTextInteractionFlags(Qt::TextSelectableByMouse);
    } else {
        // 助手气泡：链接可点（旧版 widgets.py setOpenExternalLinks(True)）。
        bubble->setTextInteractionFlags(Qt::TextSelectableByMouse |
                                        Qt::LinksAccessibleByMouse);
        bubble->setOpenExternalLinks(true);
    }
    bubble->setProperty("transcriptRow", transcriptRow);
    layout->addWidget(bubble);
    // M4-T92：用户发出去的图片在气泡里回显缩略图，点击放大（旧版 4.4.69 口径）。
    if (!images.isEmpty()) {
        auto *imageRow = new QWidget(column);
        imageRow->setObjectName(QStringLiteral("bubbleImages"));
        auto *imageLayout = new QHBoxLayout(imageRow);
        imageLayout->setContentsMargins(0, 4, 0, 0);
        imageLayout->setSpacing(6);
        for (const QImage &image : images) {
            auto *thumb = new QLabel(imageRow);
            thumb->setObjectName(QStringLiteral("chatImageThumb"));
            thumb->setCursor(Qt::PointingHandCursor);
            thumb->setToolTip(QStringLiteral("点击查看大图"));
            thumb->setProperty("imageData", image);
            const QPixmap pixmap = QPixmap::fromImage(image);
            if (pixmap.isNull())
                thumb->setText(QStringLiteral("（图片无法显示）"));
            else
                thumb->setPixmap(pixmap.scaled(96, 96, Qt::KeepAspectRatio,
                                               Qt::SmoothTransformation));
            thumb->installEventFilter(this);
            imageLayout->addWidget(thumb);
        }
        imageLayout->addStretch(1);
        layout->addWidget(imageRow);
    }
    if (!rawText.isEmpty())
        layout->addWidget(makeBubbleActions(column, rawText, userSide));
    auto *row = new QWidget(view.host);
    auto *rowLayout = new QHBoxLayout(row);
    rowLayout->setContentsMargins(0, 0, 0, 0);
    rowLayout->setSpacing(0);
    if (userSide)
        rowLayout->addStretch(1);  // 用户消息右对齐：空白吃掉左侧余量
    rowLayout->addWidget(column);
    return row;
}

void ChatWindow::addBubble(SessionView &view, const QString &metaText,
                           const QString &escapedBody, const QString &rawText,
                           const QString &transcriptRow, bool userSide,
                           const QList<QImage> &images) {
    addRow(view, makeBubbleRow(view, metaText, escapedBody, rawText, transcriptRow, userSide,
                               images));
}

void ChatWindow::openImageViewer(const QImage &image) {
    auto *viewer = new QDialog(this);
    viewer->setObjectName(QStringLiteral("chatImageViewer"));
    viewer->setWindowTitle(QStringLiteral("图片预览"));
    viewer->setAttribute(Qt::WA_DeleteOnClose, true);
    viewer->setModal(false);
    viewer->setProperty("chatImageViewerClose", true);
    auto *layout = new QVBoxLayout(viewer);
    layout->setContentsMargins(0, 0, 0, 0);
    auto *scroll = new QScrollArea(viewer);
    scroll->setObjectName(QStringLiteral("chatImageViewerScroll"));
    scroll->setWidgetResizable(true);
    scroll->setAlignment(Qt::AlignCenter);
    auto *label = new QLabel(scroll);
    label->setObjectName(QStringLiteral("chatImageViewerImage"));
    label->setAlignment(Qt::AlignCenter);
    label->setProperty("chatImageViewerClose", true);
    const QPixmap pixmap = QPixmap::fromImage(image);
    if (pixmap.isNull())
        label->setText(QStringLiteral("图片无法显示（文件可能已移动或删除）"));
    else
        label->setPixmap(pixmap);
    scroll->setWidget(label);
    layout->addWidget(scroll);
    viewer->installEventFilter(this);
    label->installEventFilter(this);
    scroll->viewport()->installEventFilter(this);
    const QScreen *screen = QGuiApplication::primaryScreen();
    const QSize avail = screen != nullptr ? screen->availableGeometry().size()
                                          : QSize(1280, 800);
    viewer->resize(qMin(avail.width() * 8 / 10, qMax(360, pixmap.width() + 24)),
                   qMin(avail.height() * 8 / 10, qMax(260, pixmap.height() + 24)));
    viewer->show();
}

void ChatWindow::done(int r) {
    // 旧版 done()：模型已完成、打字机仍在排空时关窗，先按完成路径收尾再走关窗流程。
    if (m_hasPendingFinish) {
        const QString finalText = m_pendingFinishText;
        const QString reason = m_pendingFinishReason;
        completeAssistantReply(reason, finalText);
    } else {
        resetTypewriter();
    }
    emit windowClosed();
    QDialog::done(r);
}

void ChatWindow::changeEvent(QEvent *event) {
    QDialog::changeEvent(event);
    if (event != nullptr && event->type() == QEvent::ActivationChange &&
        isActiveWindow() && isVisible()) {
        emit chatActivated();
    }
}

void ChatWindow::showEvent(QShowEvent *event) {
    QDialog::showEvent(event);
    m_input->setFocus();
    // 4.4.95：打开窗口落在最新一条（此前停在第一条）——立即 + 布局后再补一次
    //（富文本气泡高度延迟计算，rangeChanged 贴底跟随会接住后续变化）。
    scrollToBottom(true);
    QTimer::singleShot(0, this, [this]() { scrollToBottom(true); });
}

void ChatWindow::setConnectionState(bool enabled, const QString &baseUrl, const QString &entry) {
    m_connLabel->setVisible(true);
    if (enabled) {
        m_connLabel->setText(QStringLiteral("已连接 DSH：%1（入口 %2）").arg(baseUrl, entry));
        m_statusDot->setProperty("state", QString());
    } else {
        m_connLabel->setText(QStringLiteral("未连接 DSH：到「桌宠设置 → DSH 连接」打开「启用 DSH 原生后端」后可用对话"));
        m_statusDot->setProperty("state", QStringLiteral("off"));
    }
    repolish(m_statusDot);
}

void ChatWindow::setSessionContext(const QString &slotName, const QString &cardName,
                                   const QString &title) {
    QStringList parts;
    if (!slotName.isEmpty())
        parts.append(QStringLiteral("档：%1").arg(slotName));
    if (!cardName.isEmpty())
        parts.append(QStringLiteral("角色：%1").arg(cardName));
    if (!title.isEmpty())
        parts.append(QStringLiteral("会话：%1").arg(title));
    if (parts.isEmpty()) {
        clearSessionContext();
        return;
    }
    m_sessionLabel->setText(parts.join(QStringLiteral("　·　")));
    m_sessionLabel->setVisible(true);
}

void ChatWindow::clearSessionContext() {
    m_sessionLabel->clear();
    m_sessionLabel->setVisible(false);
}

void ChatWindow::setCharacterName(const QString &name) {
    m_characterName = name.trimmed();
    applyCharacterName();
}

void ChatWindow::applyCharacterName() {
    // 左上角品牌名 = 角色显示名（别名 > 素材名，随改名/切换角色即时变化）；
    // 名称前不再摆圆形姓氏徽章。
    QString shown = m_characterName.trimmed();
    if (shown.isEmpty())
        shown = m_theme.displayName.trimmed();
    if (shown.isEmpty())
        shown = QStringLiteral("桌宠");
    if (auto *brand = findChild<QLabel *>(QStringLiteral("chatBrand")))
        brand->setText(shown + QStringLiteral(" AI"));
}

void ChatWindow::applyTheme(const uitheme::Theme &theme) {
    m_theme = theme;
    applyStyle();
    const uitheme::ThemePalette pal = uitheme::paletteForTheme(theme);
    applyCharacterName();
    // 线条图标随角色主题换色：主操作沿用强调色，其余控件用主题墨色。
    const QColor ink(pal.ink);
    const QColor accent(pal.accentStrong);
    if (auto *newButton = findChild<QPushButton *>(QStringLiteral("chatSidebarNewButton")))
        newButton->setIcon(chatGlyphIcon(QStringLiteral("plus"), accent, 16));
    if (m_pickImage != nullptr)
        m_pickImage->setIcon(chatGlyphIcon(QStringLiteral("plus"), ink, 16));
    for (const QPointer<QPushButton> &speakBtn : m_bubbleSpeakButtons) {
        if (speakBtn != nullptr) {
            const bool active = speakBtn->isChecked();
            speakBtn->setIcon(chatGlyphIcon(
                active ? QStringLiteral("volume_off") : QStringLiteral("volume"),
                active ? accent : ink, 16));
        }
    }
    if (m_sidebarToggle != nullptr)
        m_sidebarToggle->setIcon(chatGlyphIcon(QStringLiteral("sidebar"), ink, 16));
    if (m_pinButton != nullptr)
        m_pinButton->setIcon(chatGlyphIcon(QStringLiteral("pin"), ink, 16));
    if (auto *minButton = findChild<QPushButton *>(QStringLiteral("window-minimize-button")))
        minButton->setIcon(chatGlyphIcon(QStringLiteral("minimize"), ink, 16));
    if (auto *closeButton = findChild<QPushButton *>(QStringLiteral("window-close-button")))
        closeButton->setIcon(chatGlyphIcon(QStringLiteral("close"), ink, 16));
    if (m_send != nullptr)
        m_send->setIcon(chatGlyphIcon(QStringLiteral("send"), QColor(QStringLiteral("#ffffff")), 16));
    if (m_micButton != nullptr) {
        const bool rec = m_micButton->property("recording").toBool();
        m_micButton->setIcon(chatGlyphIcon(rec ? QStringLiteral("stop") : QStringLiteral("mic"),
                                           rec ? QColor(QStringLiteral("#ffffff")) : ink, 16));
    }
    if (m_voiceCancelButton != nullptr)
        m_voiceCancelButton->setIcon(chatGlyphIcon(QStringLiteral("close"), ink, 16));
    if (m_input != nullptr && m_input->placeholderText().isEmpty()) {
        m_input->setPlaceholderText(
            QStringLiteral("和桌宠说点什么…  Enter 发送，Shift+Enter 换行；可拖入图片/文本文件"));
    }
}

void ChatWindow::setBackground(const chatbg::Background &background, int cardOpacity) {
    m_background = background;
    m_cardOpacity = chatbg::clampCardOpacity(cardOpacity);
    m_bgSource = QPixmap();
    if (m_background.hasImage()) {
        const QPixmap pixmap(m_background.imagePath);
        if (!pixmap.isNull())
            m_bgSource = pixmap;
    }
    m_bgCache = chatbg::PaintCache();
    applyStyle();
    update();
}

void ChatWindow::applyStyle() {
    // 二次元底座 + 气泡窗专属样式；有背景图时追加旧版明/暗面板叠加层 QSS。
    QString qss = uitheme::chatStyleSheet(m_theme);
    if (m_uiStyle == QLatin1String("classic")) {
        // 经典手机式（旧版 legacy_widgets.ChatWindow）：紧凑内边距 + 头部会话下拉。
        const uitheme::ThemePalette pal = uitheme::paletteForTheme(m_theme);
        qss += QStringLiteral(
                   "QComboBox#chatSessionCombo { background: #ffffff; border: 1px solid %2;"
                   "    border-radius: 8px; padding: 3px 8px; color: %3; font-size: 12px; }"
                   "QComboBox#chatSessionCombo:focus { border: 1px solid %1; }"
                   "QFrame#chatHeader { border-bottom: 1px solid %4; }")
                   .arg(pal.accentStrong, pal.border, pal.ink, pal.borderSoft);
    }
    if (m_bgSource.isNull() == false)
        qss += uitheme::chatBackgroundOverlayStyleSheet(
            m_theme, m_background.dark, m_cardOpacity);
    setStyleSheet(qss);
}

void ChatWindow::setUiStyle(const QString &style) {
    // M4-T44：对话窗口双样式（旧版 chat_ui_style）。modern=宽屏+左侧侧栏（既有
    // 形态）；classic=紧凑手机式 430x780 + 顶部会话下拉（侧栏隐藏）。两形态共用
    // 同一套投影/气泡/背景管线，仅切窗口几何与会话选择器；脏值回落 modern。
    const QString normalized = (style == QLatin1String("classic"))
                                   ? QStringLiteral("classic")
                                   : QStringLiteral("modern");
    const bool changed = (m_uiStyle != normalized);
    m_uiStyle = normalized;
    setProperty("uiStyle", m_uiStyle);
    const bool classic = (m_uiStyle == QLatin1String("classic"));
    if (m_sidebarToggle != nullptr)
        m_sidebarToggle->setVisible(!classic);
    if (m_sidebar != nullptr)
        m_sidebar->setVisible(!classic
                              && (m_sidebarToggle == nullptr || m_sidebarToggle->isChecked()));
    if (m_classicSessionRow != nullptr)
        m_classicSessionRow->setVisible(classic);
    if (m_sizeGrip != nullptr)
        m_sizeGrip->setVisible(classic);
    if (classic) {
        setMinimumSize(380, 620);
        setMaximumSize(560, 980);
        resize(430, 780);
    } else {
        setMaximumSize(1600, 1200);
        setMinimumSize(560, 480);
        resize(960, 700);
    }
    syncSessionCombo();
    if (changed || classic)
        applyStyle();
}

void ChatWindow::syncSessionCombo() {
    if (m_sessionCombo == nullptr || m_sessionList == nullptr)
        return;
    m_sessionCombo->blockSignals(true);
    m_sessionCombo->clear();
    QString group;
    int preferredIndex = -1;
    for (int row = 0; row < m_sessionList->count(); ++row) {
        QListWidgetItem *item = m_sessionList->item(row);
        if (item == nullptr)
            continue;
        const QString entry = item->data(Qt::UserRole).toString();
        if (entry.isEmpty()) {
            // 档名分组头（不可选）：记下档名给紧随其后的会话行做前缀。
            if (item->flags() == Qt::NoItemFlags)
                group = item->text();
            continue;
        }
        const QString key = item->data(Qt::UserRole + 2).toString().isEmpty()
                                ? item->data(Qt::UserRole + 1).toString()
                                : item->data(Qt::UserRole + 2).toString();
        QString label = sessionDisplayName(entry);
        if (!group.isEmpty())
            label = group + QStringLiteral(" · ") + label;
        m_sessionCombo->addItem(label, row);
        const int comboIndex = m_sessionCombo->count() - 1;
        if (item->toolTip().isEmpty() == false)
            m_sessionCombo->setItemData(comboIndex, item->toolTip(), Qt::ToolTipRole);
        if (preferredIndex < 0 && key == m_activeKey)
            preferredIndex = comboIndex;
    }
    if (preferredIndex >= 0)
        m_sessionCombo->setCurrentIndex(preferredIndex);
    else if (m_sessionCombo->count() > 0)
        m_sessionCombo->setCurrentIndex(0);
    m_sessionCombo->blockSignals(false);
}

void ChatWindow::paintEvent(QPaintEvent *event) {
    if (m_bgSource.isNull()) {
        QDialog::paintEvent(event);
        return;
    }
    // 整窗自绘背景：只画在圆角壳内（旧版按 phone_shell.geometry() 裁圆角），
    // 壳外 10px 边距保持透明，透出桌面。
    QPainter painter(this);
    QRectF target(rect());
    qreal radius = 0.0;
    if (QWidget *shell = findChild<QWidget *>(QStringLiteral("chatShell"))) {
        target = QRectF(shell->geometry());
        radius = 14.0;
    }
    chatbg::paintBackground(painter, target, m_bgSource, m_background, m_bgCache, radius);
}

void ChatWindow::clearTranscript() {
    resetTypewriter();
    m_streamingMeta = nullptr;
    m_streamingBubble = nullptr;
    m_streamingRow = nullptr;
    m_streamingActions = nullptr;
    m_streamingActivityToggle = nullptr;
    m_streamingActivityPanel = nullptr;
    m_streamingActivityLayout = nullptr;
    m_streamingViewKey.clear();
    m_streamingText.clear();
    SessionView &view = sessionView(m_activeKey);
    // 布局结构固定为 [emptyLabel, 行…] [stretch]：只清中间的行。
    for (int i = view.layout->count() - 2; i >= 1; --i) {
        QLayoutItem *item = view.layout->takeAt(i);
        if (item->widget() != nullptr)
            item->widget()->deleteLater();
        delete item;
    }
    // M4-T16：「加载更早」行也在行区里，随清空一起销毁；分页状态归零。
    view.loadEarlier = nullptr;
    view.hasMore = false;
    view.nextBefore = 0;
    view.empty->setVisible(true);
}

void ChatWindow::setReadingState(bool reading) {
    m_reading = reading;
}

void ChatWindow::appendUserMessage(const QString &text, const QList<QImage> &images) {
    resetTypewriter();
    m_streamingMeta = nullptr;
    m_streamingBubble = nullptr;
    m_streamingActivityToggle = nullptr;
    m_streamingActivityPanel = nullptr;
    m_streamingActivityLayout = nullptr;
    m_streamingViewKey.clear();
    m_streamingText.clear();
    addBubble(sessionView(m_activeKey), QString(), bubbleBodyHtml(text), text,
              QStringLiteral("你：") + text, true, images);
}

void ChatWindow::appendAssistantMessage(const QString &text) {
    resetTypewriter();
    m_streamingMeta = nullptr;
    m_streamingBubble = nullptr;
    m_streamingActivityToggle = nullptr;
    m_streamingActivityPanel = nullptr;
    m_streamingActivityLayout = nullptr;
    m_streamingViewKey.clear();
    m_streamingText.clear();
    m_lastAssistantText = text;
    // 转写行固定「桌宠：」前缀（测试契约与旧版口径一致）；气泡署名用角色名。
    addBubble(sessionView(m_activeKey), m_theme.displayName, assistantBodyHtml(text), text,
              QStringLiteral("桌宠：") + text, false);
}

void ChatWindow::appendHistory(const QList<dsh::HistoryRow> &rows) {
    clearTranscript();
    for (const dsh::HistoryRow &row : rows) {
        if (row.role == QLatin1String("user"))
            appendUserMessage(row.text);
        else
            appendAssistantMessage(row.text);
    }
}

void ChatWindow::setHistoryPage(const QList<dsh::HistoryRow> &rows, bool hasMore,
                                qint64 nextBefore) {
    appendHistory(rows);
    SessionView &view = sessionView(m_activeKey);
    view.hasMore = hasMore;
    view.nextBefore = nextBefore;
    applyPaging(view, m_activeKey);
}

void ChatWindow::applyPaging(SessionView &view, const QString &sessionKey) {
    if (view.hasMore && view.nextBefore > 0) {
        if (view.loadEarlier == nullptr) {
            auto *button = new QPushButton(QStringLiteral("加载更早的消息"), view.host);
            button->setObjectName(QStringLiteral("loadEarlierButton"));
            button->setFlat(true);
            connect(button, &QPushButton::clicked, this, [this, sessionKey]() {
                const auto it = m_views.constFind(sessionKey);
                if (it == m_views.constEnd() || !it->hasMore || it->nextBefore <= 0 || m_busy)
                    return;
                emit loadEarlierRequested(sessionKey, it->nextBefore);
                it->loadEarlier->setEnabled(false);
                it->loadEarlier->setText(QStringLiteral("正在加载更早的消息…"));
            });
            view.layout->insertWidget(1, button);  // emptyLabel 之后、行区最前
            view.loadEarlier = button;
        } else if (view.layout->indexOf(view.loadEarlier) < 0) {
            view.layout->insertWidget(1, view.loadEarlier);
        }
        view.loadEarlier->setVisible(true);
        view.loadEarlier->setEnabled(true);
        view.loadEarlier->setText(QStringLiteral("加载更早的消息"));
    } else if (view.loadEarlier != nullptr) {
        view.loadEarlier->setVisible(false);
        view.loadEarlier->setEnabled(false);
    }
}

void ChatWindow::setHistoryPaging(bool hasMore, qint64 nextBefore) {
    SessionView &view = sessionView(m_activeKey);
    view.hasMore = hasMore;
    view.nextBefore = nextBefore;
    applyPaging(view, m_activeKey);
}

void ChatWindow::prependHistory(const QString &entry, const QList<dsh::HistoryRow> &rows,
                                bool hasMore, qint64 nextBefore) {
    SessionView &view = sessionView(entry);
    QScrollArea *scroll = qobject_cast<QScrollArea *>(view.scrollHost);
    QScrollBar *bar = scroll != nullptr ? scroll->verticalScrollBar() : nullptr;
    const int oldValue = bar != nullptr ? bar->value() : 0;
    const int oldMax = bar != nullptr ? bar->maximum() : 0;
    // 插入点：emptyLabel（和已存在的 loadEarlier 行）之后，逐行追加。
    int insertAt = 1;
    if (view.loadEarlier != nullptr && view.layout->indexOf(view.loadEarlier) >= 0)
        insertAt = view.layout->indexOf(view.loadEarlier) + 1;
    int inserted = 0;
    for (const dsh::HistoryRow &row : rows) {
        QWidget *rowWidget = row.role == QLatin1String("user")
            ? makeBubbleRow(view, QString(), bubbleBodyHtml(row.text), row.text,
                            QStringLiteral("你：") + row.text, true)
            : makeBubbleRow(view, m_theme.displayName, assistantBodyHtml(row.text), row.text,
                            QStringLiteral("桌宠：") + row.text, false);
        view.layout->insertWidget(insertAt + inserted, rowWidget);
        ++inserted;
    }
    view.empty->setVisible(false);
    view.hasMore = hasMore;
    view.nextBefore = nextBefore;
    applyPaging(view, entry);
    if (bar == nullptr)
        return;
    // 视口锚定：内容从上方长出来，把滚动值补上同样的增量，停在原顶部消息上
    //（立即 + 布局落定后各一次；富文本行高延迟计算由第二次追平）。
    bar->setValue(oldValue + (bar->maximum() - oldMax));
    QTimer::singleShot(0, this, [this, entry, oldValue, oldMax]() {
        const auto it = m_views.constFind(entry);
        if (it == m_views.constEnd())
            return;
        auto *later = qobject_cast<QScrollArea *>(it->scrollHost);
        if (later == nullptr)
            return;
        QScrollBar *scrollBar = later->verticalScrollBar();
        scrollBar->setValue(oldValue + (scrollBar->maximum() - oldMax));
    });
}

void ChatWindow::showOfflineFallback(const QString &message) {
    SessionView &view = sessionView(m_activeKey);
    // 行区计数：[emptyLabel, 行…, stretch] —— >2 说明至少有一行内容（缓存对话）。
    const bool hasContent = view.layout->count() > 2;
    if (hasContent) {
        // 设计稿 §6「DSH 掉线时展示上次对话」：缓存对话保留，显式说明来源。
        appendNoticeWithColor(
            QStringLiteral("⚠ DSH 拉不到历史（%1）——当前显示的是本机缓存的上次对话")
                .arg(message),
            QStringLiteral("#cf222e"));
        m_status->setText(QStringLiteral("离线缓存"));
        m_status->setVisible(true);
    } else {
        showError(message);
    }
}

void ChatWindow::beginAssistantReply() {
    resetTypewriter();
    m_streamingViewKey = m_activeKey;
    m_followOutput = true;
    m_streamingText.clear();
    m_lastAssistantText.clear();
    SessionView &view = sessionView(m_activeKey);
    auto *column = new QWidget(view.host);
    auto *layout = new QVBoxLayout(column);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(3);
    m_streamingMeta = new QLabel(m_theme.displayName + QStringLiteral(" · 正在输入"), column);
    m_streamingMeta->setObjectName(QStringLiteral("bubbleMeta"));
    layout->addWidget(m_streamingMeta);
    // 工具过程折叠面板（M4-T77）：不往正文里插永久灰行，而是收在气泡顶部可展开。
    m_streamingActivityToggle = new QPushButton(QStringLiteral("工具过程"), column);
    m_streamingActivityToggle->setObjectName(QStringLiteral("bubbleActivityToggle"));
    m_streamingActivityToggle->setCheckable(true);
    m_streamingActivityToggle->setFlat(true);
    m_streamingActivityToggle->hide();
    m_streamingActivityPanel = new QWidget(column);
    m_streamingActivityPanel->setObjectName(QStringLiteral("bubbleActivityPanel"));
    m_streamingActivityLayout = new QVBoxLayout(m_streamingActivityPanel);
    m_streamingActivityLayout->setContentsMargins(8, 2, 8, 2);
    m_streamingActivityLayout->setSpacing(2);
    m_streamingActivityPanel->hide();
    connect(m_streamingActivityToggle, &QPushButton::toggled, this,
            [this](bool on) {
                if (m_streamingActivityPanel != nullptr)
                    m_streamingActivityPanel->setVisible(on);
            });
    layout->addWidget(m_streamingActivityToggle);
    layout->addWidget(m_streamingActivityPanel);
    m_streamingActivityCount = 0;
    m_streamingBubble = new QLabel(column);
    m_streamingBubble->setObjectName(QStringLiteral("assistantBubble"));
    m_streamingBubble->setTextFormat(Qt::RichText);
    m_streamingBubble->setWordWrap(true);
    m_streamingBubble->setTextInteractionFlags(Qt::TextSelectableByMouse |
                                               Qt::LinksAccessibleByMouse);
    m_streamingBubble->setOpenExternalLinks(true);
    m_streamingBubble->setMaximumWidth(460);
    m_streamingBubble->setText(QStringLiteral("…"));
    m_streamingBubble->setProperty("transcriptRow", QStringLiteral("桌宠："));
    layout->addWidget(m_streamingBubble);
    // D97：流式期间动作行隐藏，回合结束后亮出复制/朗读（同旧版 MessageBubble.tools）。
    m_streamingActions = makeBubbleActions(column, QString(), false);
    m_streamingActions->hide();
    layout->addWidget(m_streamingActions);
    auto *row = new QWidget(view.host);
    auto *rowLayout = new QHBoxLayout(row);
    rowLayout->setContentsMargins(0, 0, 0, 0);
    rowLayout->addWidget(column);
    m_streamingRow = row;
    addRow(view, row);
}

bool ChatWindow::typewriterActive() const {
    return m_typewriterTimer != nullptr && m_typewriterTimer->isActive();
}

void ChatWindow::resetTypewriter() {
    if (m_typewriterTimer != nullptr)
        m_typewriterTimer->stop();
    if (m_streamRenderTimer != nullptr)
        m_streamRenderTimer->stop();
    m_pendingOutput.clear();
    m_pendingFinishText.clear();
    m_pendingFinishReason.clear();
    m_hasPendingFinish = false;
    m_streamRenderPending = false;
    m_streamRenderCostMs = 0.0;
}

void ChatWindow::renderStreamingBubble(bool force) {
    if (m_streamingBubble == nullptr)
        return;
    // 旧版 MessageBubble.set_content：流式中单次 Markdown 渲染 >8ms 就合并到
    // 50–250ms 定时器；离开流式（force）立刻渲染最终内容。
    if (!force && m_streamRenderCostMs > 8.0) {
        if (m_streamRenderTimer != nullptr && !m_streamRenderTimer->isActive())
            m_streamRenderTimer->start(streamRenderDelayMs(m_streamRenderCostMs));
        m_streamRenderPending = true;
        return;
    }
    if (m_streamRenderTimer != nullptr)
        m_streamRenderTimer->stop();
    m_streamRenderPending = false;
    QElapsedTimer cost;
    cost.start();
    m_streamingBubble->setText(assistantBodyHtml(m_streamingText));
    if (m_streamingBubble->width() > 0)
        m_streamingBubble->heightForWidth(m_streamingBubble->width());
    m_streamRenderCostMs = double(cost.nsecsElapsed()) / 1000000.0;
    m_streamingBubble->setProperty("transcriptRow",
                                   QStringLiteral("桌宠：") + m_streamingText);
}

void ChatWindow::onStreamRenderTimeout() {
    if (!m_streamRenderPending)
        return;
    renderStreamingBubble(true);
}

void ChatWindow::onTypewriterTick() {
    if (!m_pendingOutput.isEmpty()) {
        // 旧版 _typewriter_tick：大 SSE 分片按待排空总长度自适应出字（1–10 码点/拍）。
        const int length = codePointLength(m_pendingOutput);
        const int count = qBound(1, (length + 39) / 40, 10);
        m_streamingText += takeLeadingCodePoints(m_pendingOutput, count);
        renderStreamingBubble(false);
        if (m_streamingViewKey.isEmpty() || m_activeKey == m_streamingViewKey)
            scrollToBottom();
    }
    if (m_pendingOutput.isEmpty() && m_hasPendingFinish) {
        const QString finalText = m_pendingFinishText;
        const QString reason = m_pendingFinishReason;
        m_hasPendingFinish = false;
        m_pendingFinishText.clear();
        m_pendingFinishReason.clear();
        if (m_typewriterTimer != nullptr)
            m_typewriterTimer->stop();
        completeAssistantReply(reason, finalText);
    }
    if (m_pendingOutput.isEmpty() && !m_hasPendingFinish && m_typewriterTimer != nullptr)
        m_typewriterTimer->stop();
}

void ChatWindow::appendAssistantDelta(const QString &text) {
    if (text.isEmpty())
        return;
    if (m_streamingBubble == nullptr)
        beginAssistantReply();
    m_lastAssistantText += text;
    m_pendingOutput += text;
    if (m_typewriterTimer != nullptr && !m_typewriterTimer->isActive())
        m_typewriterTimer->start();
}

void ChatWindow::appendActivity(const QString &label) {
    if (m_streamingActivityLayout == nullptr || m_streamingActivityToggle == nullptr) {
        appendNoticeWithColor(label, QStringLiteral("#6e7781"));
        return;
    }
    ++m_streamingActivityCount;
    auto *line = new QLabel(label, m_streamingActivityPanel);
    line->setObjectName(QStringLiteral("bubbleActivityLine"));
    line->setProperty("transcriptRow", label);
    line->setWordWrap(true);
    line->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_streamingActivityLayout->addWidget(line);
    m_streamingActivityToggle->setText(
        QStringLiteral("工具过程（%1）").arg(m_streamingActivityCount));
    m_streamingActivityToggle->show();
    if (m_streamingActivityPanel->isVisible())
        scrollToBottom();
}

void ChatWindow::appendNoticeWithColor(const QString &text, const QString &color) {
    resetTypewriter();
    m_streamingMeta = nullptr;
    m_streamingBubble = nullptr;
    m_streamingViewKey.clear();
    m_streamingText.clear();
    SessionView &view = sessionView(m_activeKey);
    auto *label = new QLabel(text.toHtmlEscaped(), view.host);
    const bool isError = color == QLatin1String("#cf222e");
    label->setObjectName(isError ? QStringLiteral("chatError")
                                 : QStringLiteral("chatNotice"));
    label->setTextFormat(Qt::RichText);
    label->setWordWrap(true);
    label->setTextInteractionFlags(Qt::TextSelectableByMouse);
    label->setProperty("transcriptRow", text);
    if (!isError && color != QLatin1String("#6e7781"))
        label->setStyleSheet(QStringLiteral("color: %1;").arg(color));
    addRow(view, label);
}

void ChatWindow::appendNotice(const QString &text) {
    appendNoticeWithColor(text, QStringLiteral("#6e7781"));
}

void ChatWindow::setSpeakAvailable(bool available) {
    m_speakAvailable = available;
    for (const QPointer<QPushButton> &btn : m_bubbleSpeakButtons) {
        if (btn != nullptr)
            btn->setVisible(available);
    }
}

void ChatWindow::setSpeakingBubbleText(const QString &text) {
    m_speakingBubbleText = text;
    for (const QPointer<QPushButton> &btn : m_bubbleSpeakButtons) {
        if (btn == nullptr)
            continue;
        const bool active = !text.isEmpty() &&
                            btn->property("bubbleText").toString() == text;
        btn->setChecked(active);
        const QString tip = active ? QStringLiteral("停止朗读") : QStringLiteral("朗读这条回复");
        btn->setIcon(chatGlyphIcon(active ? QStringLiteral("volume_off") : QStringLiteral("volume"),
                                   active ? QColor(QStringLiteral("#326de6"))
                                          : QColor(QStringLiteral("#4b5563")), 16));
        btn->setToolTip(tip);
        btn->setAccessibleName(tip);
    }
}

void ChatWindow::completeAssistantReply(const QString &reason, const QString &finalText) {
    const bool hadBubble = m_streamingBubble != nullptr;
    if (!finalText.isEmpty())
        m_streamingText = finalText;
    if (m_streamingBubble != nullptr) {
        renderStreamingBubble(true);
        if (m_streamingText.trimmed().isEmpty()) {
            m_streamingBubble->setText(QStringLiteral("（这轮没有返回内容）"));
            m_streamingBubble->setProperty("transcriptRow",
                                           QStringLiteral("桌宠：（这轮没有返回内容）"));
        }
    }
    m_streamingActivityToggle = nullptr;
    m_streamingActivityPanel = nullptr;
    m_streamingActivityLayout = nullptr;
    if (m_streamingActions != nullptr) {
        const QString full = m_streamingText.trimmed();
        m_streamingActions->setProperty("bubbleText", full);
        if (QPushButton *speakBtn =
                m_streamingActions->findChild<QPushButton *>(
                    QStringLiteral("message-speak-button"))) {
            speakBtn->setProperty("bubbleText", full);
            speakBtn->setVisible(m_speakAvailable);
            m_bubbleSpeakButtons.append(speakBtn);
        }
        if (QPushButton *copyBtn =
                m_streamingActions->findChild<QPushButton *>(
                    QStringLiteral("message-copy-button"))) {
            copyBtn->setProperty("bubbleText", full);
        }
        m_streamingActions->setVisible(!full.isEmpty());
        m_streamingActions = nullptr;
    }
    if (hadBubble || !finalText.isEmpty())
        m_lastAssistantText = m_streamingText;
    if (m_streamingMeta != nullptr)
        m_streamingMeta->setText(m_theme.displayName);
    m_streamingMeta = nullptr;
    m_streamingBubble = nullptr;
    m_streamingRow = nullptr;
    m_streamingViewKey.clear();
    m_streamingText.clear();
    resetTypewriter();
    if (reason == QLatin1String("duplicate"))
        appendNotice(QStringLiteral("（这条消息之前已发送过，DSH 未重复处理）"));
    else if (reason == QLatin1String("cancelled"))
        appendNotice(QStringLiteral("（已停止回复）"));
    else if (!reason.isEmpty() && reason != QLatin1String("completed") &&
             reason != QLatin1String("aborted"))
        appendNotice(QStringLiteral("（DSH 回合结束：%1）").arg(reason));
}

void ChatWindow::finishAssistantReply(const QString &reason, const QString &finalText) {
    if (m_streamingBubble == nullptr) {
        completeAssistantReply(reason, finalText);
        return;
    }
    if (reason == QLatin1String("cancelled")) {
        // 旧版 _stopped：丢弃未排空输出，保留已经显示出来的正文。
        resetTypewriter();
        completeAssistantReply(reason, m_streamingText);
        return;
    }
    // finalText 是提供方权威全文（旧版 _finished 的 text）；没传时以已收增量合计兜底。
    const QString authoritative =
        finalText.isEmpty() ? (m_streamingText + m_pendingOutput) : finalText;
    m_pendingFinishReason = reason;
    m_pendingFinishText = authoritative;
    m_hasPendingFinish = true;
    m_lastAssistantText = authoritative;
    // 与已打出的正文对齐：final 以当前正文开头 → 只补尾巴；不一致 → 退回公共前缀
    // 重打，避免整段重复（旧版 _finished 口径）。
    const int common = commonCodePointPrefixUnits(m_streamingText, authoritative);
    if (common < m_streamingText.size())
        m_streamingText.truncate(common);
    m_pendingOutput = authoritative.mid(common);
    if (!m_pendingOutput.isEmpty()) {
        if (m_typewriterTimer != nullptr && !m_typewriterTimer->isActive())
            m_typewriterTimer->start();
        return;
    }
    m_hasPendingFinish = false;
    m_pendingFinishText.clear();
    m_pendingFinishReason.clear();
    if (m_typewriterTimer != nullptr)
        m_typewriterTimer->stop();
    completeAssistantReply(reason, authoritative);
}

void ChatWindow::showError(const QString &message) {
    resetTypewriter();
    // 旧版 _error：当前流式气泡原地转为失败态（「请求失败：…」），不再留一条空的
    // 「正在输入」气泡。没有流式气泡（发送前被拒等）才另起错误提示行。
    if (m_streamingBubble != nullptr) {
        if (m_streamingMeta != nullptr)
            m_streamingMeta->setText(m_theme.displayName);
        m_streamingBubble->setText(QStringLiteral("请求失败：") + message.toHtmlEscaped());
        m_streamingBubble->setProperty("transcriptRow",
                                       QStringLiteral("桌宠：请求失败：") + message);
        if (m_streamingActions != nullptr) {
            m_streamingActions->deleteLater();
            m_streamingActions = nullptr;
        }
        m_lastErrorRow = m_streamingRow;
    } else {
        appendNoticeWithColor(QStringLiteral("⚠ ").append(message), QStringLiteral("#cf222e"));
    }
    m_streamingMeta = nullptr;
    m_streamingBubble = nullptr;
    m_streamingRow = nullptr;
    m_streamingActivityToggle = nullptr;
    m_streamingActivityPanel = nullptr;
    m_streamingActivityLayout = nullptr;
    m_streamingViewKey.clear();
    m_streamingText.clear();
    setSpeakingBubbleText(QString());
    m_status->setText(QStringLiteral("出错"));
    m_status->setVisible(true);
    if (m_retryButton != nullptr)
        m_retryButton->setVisible(true);
}

void ChatWindow::clearLastError() {
    if (m_lastErrorRow != nullptr) {
        m_lastErrorRow->deleteLater();
        m_lastErrorRow.clear();
    }
}

void ChatWindow::setWindowPinned(bool on) {
    if (m_pinned == on)
        return;
    m_pinned = on;
    const bool wasVisible = isVisible();
    const QPoint oldPos = pos();
    const QSize oldSize = size();
    Qt::WindowFlags flags = windowFlags();
    if (on)
        flags |= Qt::WindowStaysOnTopHint;
    else
        flags &= ~Qt::WindowStaysOnTopHint;
    setWindowFlags(flags);
    if (m_pinButton != nullptr) {
        m_pinButton->setChecked(on);
        m_pinButton->setText(on ? QStringLiteral("已置顶") : QStringLiteral("置顶"));
    }
    if (wasVisible) {
        move(oldPos);
        resize(oldSize);
        show();
    }
}

void ChatWindow::setFollowPet(bool on) {
    m_followPet = on;
    if (m_followButton != nullptr)
        m_followButton->setChecked(on);
    if (!on) {
        if (m_followTimer != nullptr)
            m_followTimer->stop();
        return;
    }
    if (isVisible() && !m_petVisibleRect.isNull())
        positionNearPet(m_petVisibleRect, m_petAvailable);
}

void ChatWindow::positionNearPet(const QRect &petVisibleRect, const QRect &available, int gap) {
    if (petVisibleRect.isNull() || !petVisibleRect.isValid())
        return;
    m_petVisibleRect = petVisibleRect;
    QRect work = available;
    if (work.isNull() || !work.isValid()) {
        const QScreen *screen = QGuiApplication::screenAt(petVisibleRect.center());
        if (screen == nullptr)
            screen = this->screen() != nullptr ? this->screen() : QGuiApplication::primaryScreen();
        if (screen == nullptr)
            return;
        work = screen->availableGeometry();
    }
    m_petAvailable = work;
    // 现代形态紧凑屏收窄（旧版 widgets.py：available < 1000 且过宽时预留靠宠空间）。
    if (m_uiStyle != QLatin1String("classic")) {
        const int targetWidth =
            chatplace::compactChatWidth(width(), work.width(), minimumWidth());
        if (targetWidth != width())
            resize(targetWidth, height());
    }
    const QSize frameSize = frameGeometry().size();
    move(chatplace::bestPositionNearPet(petVisibleRect, frameSize, work, gap));
}

void ChatWindow::setPetVisibleRect(const QRect &petVisibleRect, const QRect &available) {
    m_petVisibleRect = petVisibleRect;
    if (!available.isNull() && available.isValid())
        m_petAvailable = available;
    if (!m_followPet || !isVisible())
        return;
    if (m_followTimer != nullptr && !m_followTimer->isActive())
        m_followTimer->start();
}

void ChatWindow::updateFollowPosition() {
    if (!m_followPet || m_petVisibleRect.isNull())
        return;
    positionNearPet(m_petVisibleRect, m_petAvailable);
}

void ChatWindow::setVoiceAvailable(bool available) {
    if (m_micButton == nullptr)
        return;
    m_micButton->setVisible(available);
    if (!available && m_voiceCancelButton != nullptr)
        m_voiceCancelButton->hide();
}

void ChatWindow::setRecording(bool recording, bool transcribing) {
    if (m_micButton == nullptr)
        return;
    const uitheme::ThemePalette pal = uitheme::paletteForTheme(m_theme);
    const QColor ink(pal.inkSoft);
    m_micButton->setIcon(chatGlyphIcon(recording ? QStringLiteral("stop") : QStringLiteral("mic"),
                                       recording ? QColor(QStringLiteral("#ffffff")) : ink, 16));
    m_micButton->setToolTip(recording ? QStringLiteral("结束并转写")
                                      : QStringLiteral("语音输入"));
    m_micButton->setAccessibleName(m_micButton->toolTip());
    m_micButton->setProperty("recording", recording);
    m_micButton->style()->unpolish(m_micButton);
    m_micButton->style()->polish(m_micButton);
    m_micButton->setEnabled(!transcribing && (recording || !m_busy));
    if (m_voiceCancelButton != nullptr) {
        m_voiceCancelButton->setVisible(recording);
        m_voiceCancelButton->setEnabled(recording);
    }
    if (m_voiceHintTimer != nullptr)
        m_voiceHintTimer->stop();
    if (m_composerHint != nullptr) {
        if (recording)
            m_composerHint->setText(QStringLiteral("正在录音… 点麦克风结束并转写，✕ 取消"));
        else if (transcribing)
            m_composerHint->setText(QStringLiteral("识别中…"));
        else
            resetComposerHint();
    }
}

void ChatWindow::resetComposerHint() {
    if (m_composerHint != nullptr)
        m_composerHint->setText(QStringLiteral("内容会保存到当前角色的本地会话"));
}

void ChatWindow::showVoiceStatus(const QString &message, int restoreMs) {
    if (m_composerHint == nullptr || message.trimmed().isEmpty())
        return;
    if (m_voiceHintTimer != nullptr)
        m_voiceHintTimer->stop();
    m_composerHint->setText(message);
    if (m_voiceHintTimer != nullptr && restoreMs > 0)
        m_voiceHintTimer->start(restoreMs);
}

void ChatWindow::showStatus(const QString &message) {
    m_status->setText(message);
    m_status->setVisible(!message.trimmed().isEmpty());
}

void ChatWindow::setBusy(bool busy) {
    m_busy = busy;
    if (busy && m_retryButton != nullptr)
        m_retryButton->hide();
    m_status->setText(busy ? QStringLiteral("正在回复…") : QStringLiteral("空闲"));
    m_status->setVisible(busy);
    updateComposerLock();
    if (!busy)
        m_input->setFocus();
}

void ChatWindow::updateComposerLock() {
    // M4-T39 对齐旧版 D103 修正：可聊性不按入口区分——点开哪条会话都能接着聊，
    // 消息发进那条会话本身；没有 DSH 会话时发送按钮置灰，但输入框仍可先打字。
    const bool enabled = !m_busy && !m_activeKey.isEmpty();
    m_send->setEnabled(enabled);
    m_input->setEnabled(!m_busy);
    m_pickImage->setEnabled(!m_busy);
    if (m_micButton != nullptr && m_micButton->property("recording").toBool() == false)
        m_micButton->setEnabled(!m_busy);
}

QString ChatWindow::transcriptPlainText() const {
    // 当前会话的每条气泡/活动行把「署名：正文」行存在 transcriptRow 属性上。
    const auto it = m_views.find(m_activeKey);
    if (it == m_views.end())
        return QString();
    QStringList lines;
    const QVBoxLayout *layout = it.value().layout;
    for (int i = 0; i < layout->count(); ++i) {
        const QLayoutItem *item = layout->itemAt(i);
        const QWidget *widget = item->widget();
        if (widget == nullptr)
            continue;
        const QVariant row = widget->property("transcriptRow");
        if (row.isValid())
            lines.append(row.toString());
        // 气泡行外层是 HBox(column + stretch)，transcriptRow 在内层 QLabel 上。
        const QList<QLabel *> labels = widget->findChildren<QLabel *>();
        for (const QLabel *label : labels) {
            const QVariant inner = label->property("transcriptRow");
            if (inner.isValid())
                lines.append(inner.toString());
        }
    }
    return lines.join(QLatin1Char('\n'));
}

// ── 待发送附件（图片 + 文本，对齐旧版 widgets.py）────────────────────────

namespace {

/// 附件路径去重键：优先 canonicalFilePath（解析符号链接/相对段/大小写），不存在
/// 时退回 cleanPath(absoluteFilePath)（旧版 `Path.resolve()` 口径）。
QString attachmentDedupKey(const QString &path) {
    if (path.trimmed().isEmpty())
        return QString();
    const QFileInfo info(path);
    const QString canonical = info.canonicalFilePath();
    if (!canonical.isEmpty())
        return QDir::cleanPath(canonical);
    return QDir::cleanPath(info.absoluteFilePath());
}

}  // namespace

bool ChatWindow::addImageData(const QString &name, const QByteArray &bytes, QString *error) {
    return addImageDataInternal(name, bytes, QString(), error);
}

bool ChatWindow::addImageDataInternal(const QString &name, const QByteArray &bytes,
                                      const QString &sourcePath, QString *error) {
    if (bytes.isEmpty()) {
        if (error != nullptr)
            *error = QStringLiteral("图片内容为空：%1").arg(name);
        return false;
    }
    if (bytes.size() > kMaxChatImageBytes) {
        if (error != nullptr)
            *error = QStringLiteral("图片超过 10MB，未添加：%1").arg(name);
        return false;
    }
    int imageBytes = 0;
    for (const dsh::ImageAttachment &existing : m_pendingImages)
        imageBytes += existing.data.size();
    if (imageBytes + bytes.size() > kMaxChatImageTotalBytes) {
        if (error != nullptr)
            *error = QStringLiteral("图片总大小超过 20MB，未添加：%1").arg(name);
        return false;
    }
    if (m_pendingImages.size() + m_pendingTextFiles.size() >= kMaxChatAttachments) {
        if (error != nullptr)
            *error = QStringLiteral("附件最多 %1 个，%2 未添加").arg(kMaxChatAttachments).arg(name);
        return false;
    }
    dsh::ImageAttachment image;
    image.name = name.trimmed().isEmpty() ? QStringLiteral("image.png") : name.trimmed().left(200);
    image.data = bytes;
    m_pendingImages.append(image);
    m_pendingImagePaths.append(attachmentDedupKey(sourcePath));
    updateAttachLabel();
    return true;
}

bool ChatWindow::addImageFile(const QString &path, QString *error) {
    if (!fileinterpret::isSupportedImageFile(path)) {
        if (error != nullptr)
            *error = QStringLiteral("不支持的图片类型：%1").arg(QFileInfo(path).fileName());
        return false;
    }
    // 重复路径直接忽略（同旧版 validate_attachment_additions：不占额度、不提示超限）。
    const QString dedupKey = attachmentDedupKey(path);
    if (m_pendingImagePaths.contains(dedupKey))
        return true;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error != nullptr)
            *error = QStringLiteral("读取图片失败：%1").arg(file.errorString());
        return false;
    }
    const QByteArray bytes = file.read(kMaxChatImageBytes + 1);
    return addImageDataInternal(QFileInfo(path).fileName(), bytes, path, error);
}

bool ChatWindow::addTextFile(const QString &path, QString *error) {
    const QString name = QFileInfo(path).fileName();
    if (!chatTextExtensions().contains(QFileInfo(path).suffix().toLower())) {
        if (error != nullptr)
            *error = QStringLiteral("暂不支持 %1 的文件格式（支持：文本和图片）").arg(name);
        return false;
    }
    {
        const QString dedupKey = attachmentDedupKey(path);
        for (const QString &existing : m_pendingTextFiles) {
            if (attachmentDedupKey(existing) == dedupKey)
                return true;  // 重复路径忽略（同旧版 seen，按规范路径）
        }
    }
    if (m_pendingImages.size() + m_pendingTextFiles.size() >= kMaxChatAttachments) {
        if (error != nullptr)
            *error = QStringLiteral("附件最多 %1 个，%2 未添加").arg(kMaxChatAttachments).arg(name);
        return false;
    }
    const int remaining = kMaxChatTextChars - m_pendingTextChars;
    if (remaining <= 0) {
        if (error != nullptr)
            *error = QStringLiteral("文本总长超过 20 万字符，%1 未添加").arg(name);
        return false;
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error != nullptr)
            *error = QStringLiteral("读取文本失败：%1").arg(file.errorString());
        return false;
    }
    const QByteArray raw = file.read(static_cast<qint64>(remaining) * 4 + 4);
    const bool moreBytes = !file.atEnd();
    QStringDecoder decoder(QStringDecoder::Utf8);
    const QString text = decoder(raw);
    if (text.size() > remaining || moreBytes) {
        if (error != nullptr)
            *error = QStringLiteral("文本总长超过 20 万字符，%1 未添加").arg(name);
        return false;
    }
    m_pendingTextFiles.append(path);
    m_pendingTextSizes.append(text.size());
    m_pendingTextChars += text.size();
    updateAttachLabel();
    return true;
}

void ChatWindow::clearPendingAttachments() {
    m_pendingImages.clear();
    m_pendingImagePaths.clear();
    m_pendingTextFiles.clear();
    m_pendingTextSizes.clear();
    m_pendingTextChars = 0;
    updateAttachLabel();
}

void ChatWindow::removePendingImage(int index) {
    if (index < 0 || index >= m_pendingImages.size())
        return;
    m_pendingImages.removeAt(index);
    if (index < m_pendingImagePaths.size())
        m_pendingImagePaths.removeAt(index);
    updateAttachLabel();
}

void ChatWindow::removePendingTextFile(int index) {
    if (index < 0 || index >= m_pendingTextFiles.size())
        return;
    m_pendingTextFiles.removeAt(index);
    const int removedChars = index < m_pendingTextSizes.size() ? m_pendingTextSizes.takeAt(index) : 0;
    m_pendingTextChars = qMax(0, m_pendingTextChars - removedChars);
    updateAttachLabel();
}

QString ChatWindow::pendingAttachmentSummary() const {
    QStringList names;
    for (const dsh::ImageAttachment &image : m_pendingImages)
        names.append(image.name);
    for (const QString &path : m_pendingTextFiles)
        names.append(QFileInfo(path).fileName());
    return names.join(QStringLiteral("、"));
}

QString ChatWindow::pendingAttachmentPrompt() const {
    QStringList blocks;
    int budget = kMaxChatTextChars;
    const QMimeDatabase mimeDb;
    for (const QString &path : m_pendingTextFiles) {
        const QString header = QStringLiteral("附件：%1（%2）")
                                   .arg(QFileInfo(path).fileName(),
                                        mimeDb.mimeTypeForFile(path).name());
        QFile file(path);
        QString content;
        if (file.open(QIODevice::ReadOnly)) {
            const QByteArray raw = file.read(static_cast<qint64>(budget) * 4 + 4);
            QStringDecoder decoder(QStringDecoder::Utf8);
            content = decoder(raw);
            if (content.size() > budget)
                content = content.left(budget);
        } else {
            content = QStringLiteral("[读取失败]");
        }
        budget = qMax(0, budget - content.size());
        blocks.append(header + QStringLiteral("\n```\n") + content + QStringLiteral("\n```"));
    }
    return blocks.join(QStringLiteral("\n\n"));
}

void ChatWindow::updateAttachLabel() {
    // 4.4.197（旧版 AttachmentChip / _refresh_attachments）：逐项 chip 预览 + 文件名 +
    // 「后缀 · 大小 B」+ 移除按钮，悬停显隐；空附件整条隐藏。
    while (m_attachLayout->count() > 0) {
        QLayoutItem *item = m_attachLayout->takeAt(0);
        if (item->widget() != nullptr)
            item->widget()->deleteLater();  // 可能在移除按钮的 clicked 回调里重建，延迟销毁
        delete item;
    }
    auto addChip = [this](const QString &name, const QString &suffix, qint64 sizeBytes,
                          const QImage &preview, const std::function<void()> &onRemove) {
        auto *chip = new AttachmentChip(name, suffix, sizeBytes, preview, onRemove,
                                        m_attachStrip);
        m_attachLayout->addWidget(chip);
    };
    for (int i = 0; i < m_pendingImages.size(); ++i) {
        const dsh::ImageAttachment &image = m_pendingImages.at(i);
        const QFileInfo info(image.name);
        QImage preview;
        QImageReader reader;
        reader.setFormat(QByteArrayLiteral("PNG"));
        QBuffer buffer;
        buffer.setData(image.data);
        if (buffer.open(QIODevice::ReadOnly)) {
            reader.setDevice(&buffer);
            reader.setAutoTransform(true);
            reader.setScaledSize(QSize(34, 34));
            preview = reader.read();
        }
        addChip(image.name, info.suffix().toUpper(), image.data.size(), preview,
                [this, i]() { removePendingImage(i); });
    }
    for (int i = 0; i < m_pendingTextFiles.size(); ++i) {
        const QString path = m_pendingTextFiles.at(i);
        const QFileInfo info(path);
        addChip(info.fileName(), info.suffix().toUpper(), info.size(), QImage(),
                [this, i]() { removePendingTextFile(i); });
    }
    if (m_pendingImages.isEmpty() && m_pendingTextFiles.isEmpty()) {
        m_attachStrip->setVisible(false);
        return;
    }
    m_attachLayout->addStretch(1);
    m_attachStrip->setVisible(true);
}

void ChatWindow::handlePaths(const QStringList &paths) {
    for (const QString &path : paths) {
        const QFileInfo info(path);
        if (!info.isFile()) {
            appendNotice(QStringLiteral("⚠ 跳过不存在的文件：%1").arg(path));
            continue;
        }
        if (fileinterpret::isSupportedImageFile(path)) {
            QString error;
            if (!addImageFile(path, &error))
                appendNotice(QStringLiteral("⚠ ").append(error));
            continue;
        }
        if (chatTextExtensions().contains(info.suffix().toLower())) {
            QString error;
            if (!addTextFile(path, &error))
                appendNotice(QStringLiteral("⚠ ").append(error));
            continue;
        }
        appendNotice(QStringLiteral("⚠ 不支持的文件类型：%1（可拖入图片或文本类文件）").arg(info.fileName()));
    }
}

void ChatWindow::dragEnterEvent(QDragEnterEvent *event) {
    const QMimeData *mime = event->mimeData();
    if (mime != nullptr && (mime->hasUrls() || mime->hasImage()))
        event->acceptProposedAction();
}

void ChatWindow::dropEvent(QDropEvent *event) {
    const QMimeData *mime = event->mimeData();
    if (mime == nullptr)
        return;
    if (mime->hasUrls()) {
        QStringList paths;
        for (const QUrl &url : mime->urls()) {
            if (url.isLocalFile())
                paths.append(url.toLocalFile());
        }
        handlePaths(paths);
        event->acceptProposedAction();
        return;
    }
    if (mime->hasImage()) {
        const QImage image = qvariant_cast<QImage>(mime->imageData());
        if (!image.isNull()) {
            QBuffer buffer;
            buffer.open(QIODevice::WriteOnly);
            image.save(&buffer, "PNG");
            QString error;
            if (!addImageData(QStringLiteral("拖入图片.png"), buffer.data(), &error))
                appendNotice(QStringLiteral("⚠ ").append(error));
        }
        event->acceptProposedAction();
    }
}

bool ChatWindow::eventFilter(QObject *watched, QEvent *event) {
    if (watched == m_input && event->type() == QEvent::KeyPress) {
        auto *keyEvent = static_cast<QKeyEvent *>(event);
        // 4.4.197（旧版 ChatComposer.eventFilter）：Enter 发送、Shift+Enter 换行；
        // 输入法组合中回车交给输入法上屏候选，不误发送。
        if (keyEvent->key() == Qt::Key_Return || keyEvent->key() == Qt::Key_Enter) {
            if (!keyEvent->modifiers().testFlag(Qt::ShiftModifier)) {
                if (m_input->imeComposing())
                    return false;
                submitInput();
                return true;
            }
        }
    }
    if (event->type() == QEvent::MouseButtonRelease) {
        auto *widget = qobject_cast<QWidget *>(watched);
        if (widget != nullptr && widget->objectName() == QLatin1String("chatImageThumb")) {
            const QImage image = widget->property("imageData").value<QImage>();
            if (!image.isNull())
                openImageViewer(image);
            return true;
        }
        // 放大查看：点击任意处关闭（旧版 ChatImageViewer 口径）。
        if (widget != nullptr && widget->property("chatImageViewerClose").toBool()) {
            if (QWidget *top = widget->window())
                top->close();
            return true;
        }
    }
    return QDialog::eventFilter(watched, event);
}

void ChatWindow::clearInput() {
    m_input->clear();
    clearPendingImages();
}

void ChatWindow::restoreInput(const QString &text) {
    const QString clean = text.trimmed();
    if (clean.isEmpty()) {
        m_input->setFocus();
        return;
    }
    m_input->setPlainText(clean);
    m_input->setFocus();
}

void ChatWindow::insertTranscript(const QString &text) {
    const QString body = text.trimmed();
    if (body.isEmpty())
        return;
    QTextCursor cursor(m_input->document());
    cursor.movePosition(QTextCursor::End);
    const QString current = m_input->toPlainText();
    const QString sep =
        (!current.isEmpty() && !current.endsWith(QLatin1Char(' '))
         && !current.endsWith(QLatin1Char('\n')) && !current.endsWith(QLatin1Char('\t')))
            ? QStringLiteral(" ")
            : QString();
    cursor.insertText(sep + body);
    m_input->setFocus();
}

QString ChatWindow::inputText() const {
    return m_input->toPlainText();
}

QString ChatWindow::connectionText() const {
    return m_connLabel->text();
}

QString ChatWindow::sessionContextText() const {
    return m_sessionLabel->text();
}

bool ChatWindow::sendEnabled() const {
    return m_send->isEnabled() && m_input->isEnabled();
}

void ChatWindow::submitInput() {
    if (m_busy)
        return;
    const QString raw = m_input->toPlainText().trimmed();
    if (raw.isEmpty() && m_pendingImages.isEmpty() && m_pendingTextFiles.isEmpty())
        return;
    const QString summary = pendingAttachmentSummary();
    QString display = raw.isEmpty() ? QStringLiteral("请查看附件") : raw;
    if (!summary.isEmpty())
        display += QStringLiteral("\n\n附件：") + summary;
    QString request = raw.isEmpty() ? QStringLiteral("请分析这些附件。") : raw;
    const QString context = pendingAttachmentPrompt();
    if (!context.isEmpty())
        request += QStringLiteral("\n\n") + context;
    emit sendRequested(display, m_pendingImages, request);
}

void ChatWindow::setPinnedSessions(const QSet<QString> &pins) {
    m_pinnedSessions = pins;
    refreshPinnedLabels();
}

void ChatWindow::refreshPinnedLabels() {
    for (int row = 0; row < m_sessionList->count(); ++row) {
        QListWidgetItem *item = m_sessionList->item(row);
        if (item == nullptr)
            continue;
        const QString entry = item->data(Qt::UserRole).toString();
        if (entry.isEmpty())
            continue;  // 档名分组头
        const bool pinned = m_pinnedSessions.contains(item->data(Qt::UserRole + 1).toString());
        const QString base = sessionDisplayName(entry);
        QString tooltip = item->toolTip();
        tooltip.remove(QStringLiteral(" · 已置顶"));
        if (tooltip == QStringLiteral("已置顶"))
            tooltip.clear();
        item->setText((pinned ? QStringLiteral("[置顶] ") : QString()) + base);
        item->setToolTip(pinned ? (tooltip.isEmpty() ? QStringLiteral("已置顶")
                                                     : tooltip + QStringLiteral(" · 已置顶"))
                                : tooltip);
    }
}

void ChatWindow::togglePinForRow(int row) {
    if (row < 0 || row >= m_sessionList->count())
        return;
    QListWidgetItem *item = m_sessionList->item(row);
    if (item == nullptr)
        return;
    const QString entry = item->data(Qt::UserRole).toString();
    const QString sessionId = item->data(Qt::UserRole + 1).toString();
    if (entry.isEmpty() || sessionId.isEmpty())
        return;
    emit sessionPinToggled(entry, sessionId, !m_pinnedSessions.contains(sessionId));
}

void ChatWindow::onSessionContextMenu(const QPoint &pos) {
    if (m_multiSelectMode)
        return;
    QListWidgetItem *item = m_sessionList->itemAt(pos);
    if (item == nullptr)
        return;
    const QString entry = item->data(Qt::UserRole).toString();
    const QString sessionId = item->data(Qt::UserRole + 1).toString();
    if (entry.isEmpty())
        return;  // 分组头没有右键菜单
    // 会话归 DSH 管理：右键只保留本地置顶开关，不提供重命名 / 删除。
    if (sessionId.isEmpty())
        return;
    QMenu menu(this);
    const bool pinned = m_pinnedSessions.contains(sessionId);
    QAction *pinAct = menu.addAction(pinned ? QStringLiteral("取消置顶")
                                            : QStringLiteral("置顶 / 取消置顶"));
    QAction *chosen = menu.exec(m_sessionList->viewport()->mapToGlobal(pos));
    if (chosen == pinAct)
        togglePinForRow(m_sessionList->row(item));
}

void ChatWindow::setMultiSelectMode(bool on) {
    if (m_batchManageButton == nullptr || m_batchBar == nullptr) {
        m_multiSelectMode = false;
        return;
    }
    m_multiSelectMode = on;
    m_batchManageButton->blockSignals(true);
    m_batchManageButton->setChecked(on);
    m_batchManageButton->setText(on ? QStringLiteral("退出批量管理")
                                    : QStringLiteral("批量管理"));
    m_batchManageButton->blockSignals(false);
    m_sessionList->clearSelection();  // 进入/退出都从空勾选开始（旧版 _selected_session_ids 口径）
    m_sessionList->setSelectionMode(on ? QAbstractItemView::ExtendedSelection
                                       : QAbstractItemView::SingleSelection);
    m_batchBar->setVisible(on);
    m_batchPinButton->setEnabled(false);
    if (m_batchDeleteButton != nullptr)
        m_batchDeleteButton->setEnabled(false);
}

void ChatWindow::newSession() {
    // DSH 投影下会话归 DSH 按档创建（旧版 modern widgets.py::new_session）。
    showStatus(QStringLiteral("会话由 DSH 按档创建：在 DSH 里新建档即可开新对话"));
}

void ChatWindow::renameCurrentSession() {
    if (m_activeSessionId.isEmpty()) {
        showStatus(QStringLiteral("DSH 会话加载后才能操作"));
        return;
    }
    showStatus(QStringLiteral("会话由 DSH 按档管理：改名/删除请在 DSH 里做"));
}

void ChatWindow::deleteCurrentSession() {
    if (m_activeSessionId.isEmpty()) {
        showStatus(QStringLiteral("DSH 会话加载后才能操作"));
        return;
    }
    showStatus(QStringLiteral("会话由 DSH 按档管理：删除请在 DSH 里做"));
}

void ChatWindow::clearCurrentSession() {
    if (m_activeSessionId.isEmpty()) {
        showStatus(QStringLiteral("DSH 会话加载后才能操作"));
        return;
    }
    showStatus(QStringLiteral("会话由 DSH 按档管理：清空请在 DSH 里做"));
}

void ChatWindow::deleteSelectedSessions() {
    // 旧版 _delete_sessions：投影模式下不删本地缓存，直接给可见提示并保留批量状态。
    showStatus(QStringLiteral("会话由 DSH 按档管理：删除请在 DSH 里做"));
}

int ChatWindow::resizeEdgeAt(const QPoint &pos) const {
    constexpr int kEdgeGrip = 8;
    int edges = 0;
    if (pos.x() < kEdgeGrip)
        edges |= 1;
    else if (pos.x() > width() - kEdgeGrip)
        edges |= 2;
    if (pos.y() < kEdgeGrip)
        edges |= 4;
    else if (pos.y() > height() - kEdgeGrip)
        edges |= 8;
    return edges;
}

Qt::CursorShape ChatWindow::edgeCursor(int edges) {
    const bool left = edges & 1;
    const bool right = edges & 2;
    const bool top = edges & 4;
    const bool bottom = edges & 8;
    if ((left && top) || (right && bottom))
        return Qt::SizeFDiagCursor;
    if ((right && top) || (left && bottom))
        return Qt::SizeBDiagCursor;
    if (left || right)
        return Qt::SizeHorCursor;
    if (top || bottom)
        return Qt::SizeVerCursor;
    return Qt::ArrowCursor;
}

bool ChatWindow::event(QEvent *event) {
    if (event->type() == QEvent::HoverMove) {
        const auto *hover = static_cast<QHoverEvent *>(event);
        setCursor(edgeCursor(resizeEdgeAt(hover->position().toPoint())));
    } else if (event->type() == QEvent::HoverLeave) {
        setCursor(Qt::ArrowCursor);
    }
    return QDialog::event(event);
}

void ChatWindow::mousePressEvent(QMouseEvent *event) {
    if (event->button() == Qt::LeftButton) {
        const int edges = resizeEdgeAt(event->position().toPoint());
        if (edges != 0) {
            m_resizeEdges = edges;
            m_resizeGlobalStart = event->globalPosition().toPoint();
            m_resizeStartGeometry = geometry();
            setCursor(edgeCursor(m_resizeEdges));
            event->accept();
            return;
        }
    }
    QDialog::mousePressEvent(event);
}

void ChatWindow::mouseMoveEvent(QMouseEvent *event) {
    if (m_resizeEdges != 0) {
        const QRect start = m_resizeStartGeometry;
        const QPoint delta = event->globalPosition().toPoint() - m_resizeGlobalStart;
        int x = start.x(), y = start.y(), w = start.width(), h = start.height();
        if (m_resizeEdges & 1) {
            x = start.x() + delta.x();
            w = start.width() - delta.x();
        }
        if (m_resizeEdges & 2)
            w = start.width() + delta.x();
        if (m_resizeEdges & 4) {
            y = start.y() + delta.y();
            h = start.height() - delta.y();
        }
        if (m_resizeEdges & 8)
            h = start.height() + delta.y();
        w = qMin(qMax(w, minimumWidth()), maximumWidth());
        h = qMin(qMax(h, minimumHeight()), maximumHeight());
        if (m_resizeEdges & 1)
            x = start.right() + 1 - w;
        if (m_resizeEdges & 4)
            y = start.bottom() + 1 - h;
        setGeometry(QRect(x, y, w, h));
        event->accept();
        return;
    }
    QDialog::mouseMoveEvent(event);
}

void ChatWindow::mouseReleaseEvent(QMouseEvent *event) {
    m_resizeEdges = 0;
    m_resizeStartGeometry = QRect();
    QDialog::mouseReleaseEvent(event);
}

void ChatWindow::leaveEvent(QEvent *event) {
    setCursor(Qt::ArrowCursor);
    QDialog::leaveEvent(event);
}

void ChatWindow::pinSelectedSessions() {
    const QList<QListWidgetItem *> selected = m_sessionList->selectedItems();
    QStringList pinnedNow;
    for (QListWidgetItem *item : selected) {
        if (item == nullptr)
            continue;
        const QString entry = item->data(Qt::UserRole).toString();
        const QString sessionId = item->data(Qt::UserRole + 1).toString();
        if (entry.isEmpty() || sessionId.isEmpty() || pinnedNow.contains(sessionId))
            continue;
        pinnedNow.append(sessionId);
        emit sessionPinToggled(entry, sessionId, true);
    }
    setMultiSelectMode(false);
}

}  // namespace pet
