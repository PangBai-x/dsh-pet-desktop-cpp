#include "ui/SpeechBubble.h"

#include <QCursor>
#include <QEasingCurve>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QFont>
#include <QList>
#include <QHideEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QScreen>

#include <algorithm>
#include <cmath>

namespace pet {

namespace {
constexpr int kMinBubbleWidth = 56;
constexpr int kPadX = 12;
constexpr int kPadY = 8;
constexpr int kTailHeight = 10;
constexpr int kRadius = 14;
constexpr int kButtonRowHeight = 24;
constexpr int kButtonGap = 6;
constexpr int kDotsRowHeight = 16;  ///< 多页气泡的页码行（单页不占位）
constexpr int kDotsFontPx = 10;
constexpr int kPageFadeOutMs = 110;  ///< 旧版 PAGE_FADE_OUT_MS
constexpr int kPageFadeInMs = 150;   ///< 旧版 PAGE_FADE_IN_MS
constexpr int kPosSlideMs = 260;     ///< 旧版 _move_smooth 260ms OutCubic
constexpr qreal kBreathVisualGap = 7.0;  ///< 旧版呼吸泡可见轮廓与桌宠间距

/// 插件 presentation.accents 的合法色值：#RRGGBB（非法 / 空串回退预设色）。
QString normalizeAccent(const QString &raw) {
    const QString s = raw.trimmed();
    if (s.size() != 7 || s.at(0) != QLatin1Char('#'))
        return QString();
    for (int i = 1; i < 7; ++i) {
        const ushort c = s.at(i).unicode();
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F')))
            return QString();
    }
    return s;
}

/// 独立窗口形态的旗标（直播捕获兼容切回时复位用）。
constexpr Qt::WindowFlags kTopLevelFlags = Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint |
                                           Qt::Tool | Qt::WindowDoesNotAcceptFocus;
}  // namespace

SpeechBubble::SpeechBubble(QWidget *parent) : QWidget(parent) {
    setWindowFlags(kTopLevelFlags);
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_ShowWithoutActivating);
    setAutoFillBackground(false);
    QFont f = font();
    f.setPixelSize(16);
    setFont(f);
    // 普通气泡可点开快捷对话（M4-T25）：手型光标提示可点。
    setCursor(Qt::PointingHandCursor);

    m_hideTimer.setSingleShot(true);
    connect(&m_hideTimer, &QTimer::timeout, this, [this]() {
        if (!m_held)
            dismiss();
    });
    m_pageTimer.setSingleShot(true);
    connect(&m_pageTimer, &QTimer::timeout, this, &SpeechBubble::onPageTimeout);
}

void SpeechBubble::layoutForText(bool preservePaging) {
    const QFontMetrics fm(font());
    const double scale = m_textScalePercent / 100.0;
    // 列宽随文案长度自适应放宽，整体乘「气泡文字大小」系数（字号同一系数）。
    m_column = bubbletext::columnForText(m_rawText, scale);
    const int slack = qMax(1, qRound(bubbletext::kSlack * scale));
    const int budget = bubbletext::wrapWidth(m_column, slack);

    // 常驻 / 带按钮的气泡（审批、提问、「知道了」提醒）强制单页：全文换行、不分页。
    const bool single = m_stickyRequested || !m_buttonLabels.isEmpty();
    if (single) {
        m_pages = bubbletext::singlePage(fm, m_rawText, budget);
        m_pageIndex = 0;
        m_pageDwellMs.clear();
        m_pageDots.clear();
        m_totalMs = m_baseMs;
    } else {
        m_pages = bubbletext::paginate(fm, m_rawText, budget, bubbletext::maxLines(m_rawText));
        if (m_pages.isEmpty())
            m_pages = QStringList{QString()};
        if (!preservePaging || m_pageIndex >= m_pages.size())
            m_pageIndex = 0;
        if (m_pages.size() > 1) {
            if (!preservePaging || m_pageDwellMs.size() != m_pages.size()) {
                m_pageDwellMs = bubbletext::pageDwellsMs(m_pages);
                if (m_fixedPageDwellMs > 0) {
                    for (int &dwell : m_pageDwellMs)
                        dwell = m_fixedPageDwellMs;
                }
            }
            m_pageDots = bubbletext::pageDots(m_pageIndex, m_pages.size());
            // 总时长 = max(传入时长, 逐页停留之和)：翻完之前不许收。
            int sum = 0;
            for (int dwell : m_pageDwellMs)
                sum += dwell;
            m_totalMs = qMax(m_baseMs, sum);
        } else {
            m_pageDwellMs.clear();
            m_pageDots.clear();
            m_totalMs = m_baseMs;
        }
    }
    m_displayText = m_pages.value(m_pageIndex);

    // 尺寸按**所有页**量：宽取各页最长的一行 + 余量（夹在列宽内），高取行数最多的
    // 那一页——页间切换不改尺寸，气泡不跳。
    int widest = 0;
    int lineCount = 1;
    for (const QString &page : m_pages) {
        const QStringList lines = page.split(QLatin1Char('\n'));
        lineCount = qMax(lineCount, static_cast<int>(lines.size()));
        for (const QString &line : lines)
            widest = qMax(widest, fm.horizontalAdvance(line));
    }
    const int minTextWidth = qMax(1, kMinBubbleWidth - 2 * kPadX);
    const int textW = qMax(minTextWidth, qMin(widest + slack, m_column));
    const int textH = qMax(1, lineCount) * fm.lineSpacing();
    m_textRect = QRect(kPadX, kPadY, textW, textH);
    m_dotsRect = QRect();
    m_subtitleRect = QRect();
    m_buttonRects.clear();
    int contentW = textW;
    int bottom = m_textRect.bottom() + 1;  // 正文下沿（下一行的 y）
    // 副标题（M4-T94，旧版 `show_alert(subtitle=...)`）：正文下方小字行，同列宽折行。
    // 10px 基准与旧版 `BUBBLE_SUBTITLE_FONT_PX = 10` 同比例（C++ 正文基准 16 → 12）。
    if (!m_subtitle.isEmpty()) {
        QFont subFont = font();
        subFont.setPixelSize(qMax(1, qRound(12.0 * m_textScalePercent / 100.0)));
        const QFontMetrics sfm(subFont);
        const int subW = qMin(m_column, sfm.horizontalAdvance(m_subtitle) + slack);
        contentW = qMax(contentW, qMax(minTextWidth, subW));
        const QRect measured = sfm.boundingRect(QRect(0, 0, contentW, 100000),
                                                Qt::TextWordWrap, m_subtitle);
        m_subtitleRect = QRect(kPadX, bottom + 2, contentW, qMax(1, measured.height()));
        bottom = m_subtitleRect.bottom() + 1;
    }
    if (!m_buttonLabels.isEmpty()) {
        QFont btnFont = font();
        btnFont.setPixelSize(12);
        const QFontMetrics bfm(btnFont);
        int totalW = kButtonGap * (m_buttonLabels.size() - 1);
        QList<int> widths;
        for (const QString &label : m_buttonLabels) {
            const int w = qMax(48, bfm.horizontalAdvance(label) + 16);
            widths.append(w);
            totalW += w;
        }
        contentW = qMax(textW, totalW);
        int x = kPadX + (contentW - totalW) / 2;
        const int y = bottom + 6;
        for (int i = 0; i < widths.size(); ++i) {
            m_buttonRects.append(QRect(x, y, widths.at(i), kButtonRowHeight));
            x += widths.at(i) + kButtonGap;
        }
        bottom = y + kButtonRowHeight;
    }
    if (!m_pageDots.isEmpty()) {
        m_dotsRect = QRect(kPadX, bottom + 2, contentW, kDotsRowHeight);
        bottom = m_dotsRect.bottom() + 1;
    }
    setFixedSize(contentW + 2 * kPadX, bottom + kPadY + kTailHeight);
}

void SpeechBubble::layoutForImage() {
    // 对齐旧版 pet/speech_bubble.py::_layout_image_content：220×140 盒内等比缩放，
    // 最小 96×64；此处整体放大 4%（用户口径：比旧版稍微大一点，但不要像原先固定
    // 240 宽那样明显偏大）。scalePercent 沿用旧版 0.5–3.0 钳位。
    constexpr double kOldBoxW = 220.0;
    constexpr double kOldBoxH = 140.0;
    constexpr double kSlightBoost = 1.04;
    const double scale = qBound(0.5, m_imageScale / 100.0, 3.0);
    QSize target(qRound(kOldBoxW * kSlightBoost * scale),
                 qRound(kOldBoxH * kSlightBoost * scale));
    QSize img = m_image.size();
    img.scale(target, Qt::KeepAspectRatio);
    img.setWidth(qMax(qRound(96 * kSlightBoost * scale), img.width()));
    img.setHeight(qMax(qRound(64 * kSlightBoost * scale), img.height()));
    m_imageRect = QRect(kPadX, kPadY, img.width(), img.height());
    setFixedSize(img.width() + 2 * kPadX, img.height() + 2 * kPadY + kTailHeight);
}

void SpeechBubble::setButtons(const QStringList &labels) {
    if (labels == m_buttonLabels)
        return;
    m_buttonLabels = labels;
    if (!m_rawText.isEmpty()) {
        // 带不带按钮决定单页 / 分页，整份重排（页码回首页）。
        m_pageTimer.stop();
        stopPageFade();
        layoutForText(false);
        if (isVisible() && !m_anchor.isNull())
            moveAnchor(m_anchor);
        update();
    }
}

void SpeechBubble::setAccent(const QString &color) {
    const QString normalized = normalizeAccent(color);
    if (normalized == m_accent)
        return;
    m_accent = normalized;
    update();
}

void SpeechBubble::setSubtitle(const QString &subtitle) {
    const QString trimmed = subtitle.trimmed();
    if (trimmed == m_subtitle)
        return;
    m_subtitle = trimmed;
    if (!m_rawText.isEmpty()) {
        stopPageFade();
        layoutForText(true);
        if (isVisible() && !m_anchor.isNull())
            moveAnchor(m_anchor);
        update();
    }
}

void SpeechBubble::setTextScalePercent(int percent) {
    // 旧版 clamp_bubble_text_scale：系数钳 0.5–3.0（50–300%），非法值回落 100。
    percent = qBound(50, percent, 300);
    if (percent == m_textScalePercent)
        return;
    m_textScalePercent = percent;
    QFont f = font();
    f.setPixelSize(qMax(1, qRound(16.0 * m_textScalePercent / 100.0)));
    setFont(f);
    if (!m_rawText.isEmpty()) {
        stopPageFade();
        layoutForText(true);
        if (isVisible() && !m_anchor.isNull())
            moveAnchor(m_anchor);
        update();
    }
}

void SpeechBubble::setStyleId(const QString &id) {
    const bubblestyle::Preset next = bubblestyle::preset(id);
    if (next.id == m_preset.id)
        return;
    m_preset = next;
    if (isVisible() && !m_anchor.isNull())
        moveAnchor(m_anchor);
    update();
}

void SpeechBubble::setCaptureCompat(bool on, QWidget *host) {
    on = on && host != nullptr;
    if (on == m_captureCompat && (!on || m_captureHost == host))
        return;
    const bool wasVisible = isVisible();
    m_captureCompat = on;
    m_captureHost = on ? host : nullptr;
    if (on) {
        setWindowFlags(Qt::Widget);
        setParent(host);
    } else {
        setParent(nullptr);
        setWindowFlags(kTopLevelFlags);
    }
    moveAnchor(m_anchor);
    if (wasVisible) {
        show();
        if (!on)
            raise();
    } else {
        // 子模式重挂到主窗后，Qt 会随父窗显示把未显式隐藏的子控件一起显示；
        // 没内容时不能因此冒出空白小气泡。
        hide();
    }
}

void SpeechBubble::moveSmooth(const QPoint &target) {
    // 旧版 _move_smooth：未显示直接落位（避免首次显示从旧位置飞过来；隐藏中
    // 可能残留动画先停掉），已显示走 260ms OutCubic 滑动，连续跟随不走这里。
    if (!isVisible()) {
        if (m_posAnim != nullptr)
            m_posAnim->stop();
        if (pos() != target)
            move(target);
        return;
    }
    if (pos() == target)
        return;
    QPropertyAnimation *anim = m_posAnim.data();
    if (anim == nullptr) {
        anim = new QPropertyAnimation(this, "pos", this);
        anim->setDuration(kPosSlideMs);
        anim->setEasingCurve(QEasingCurve::OutCubic);
        m_posAnim = anim;
    }
    anim->stop();
    anim->setStartValue(pos());
    anim->setEndValue(target);
    anim->start();
}

void SpeechBubble::moveDirect(const QPoint &target) {
    if (m_posAnim != nullptr)
        m_posAnim->stop();
    if (pos() != target)
        move(target);
}

void SpeechBubble::moveAnchor(const QPoint &anchorBottomCenter, bool animate) {
    m_anchor = anchorBottomCenter;
    // 捕获兼容（主窗子控件）：可用区收窄为主窗矩形，坐标落到主窗的局部系。
    QWidget *host = m_captureCompat ? m_captureHost.data() : nullptr;
    if (host != nullptr && host->geometry().isEmpty())
        host = nullptr;
    const auto moveTo = [this, host, animate](const QPoint &globalTopLeft) {
        const QPoint target =
            host != nullptr ? host->mapFromGlobal(globalTopLeft) : globalTopLeft;
        if (animate)
            moveSmooth(target);
        else
            moveDirect(target);
    };
    // 未给桌宠矩形（纯点锚点的兼容调用）维持旧式「正上方居中 + 夹回屏内」。
    if (!m_anchorRect.isValid()) {
        QPoint topLeft(anchorBottomCenter.x() - width() / 2,
                       anchorBottomCenter.y() - height());
        if (host != nullptr) {
            const QRect avail = host->geometry();
            topLeft.setX(qBound(avail.left(), topLeft.x(), avail.right() - width() + 1));
            topLeft.setY(qBound(avail.top(), topLeft.y(), avail.bottom() - height() + 1));
        } else if (const QScreen *screen = QGuiApplication::screenAt(anchorBottomCenter)) {
            const QRect avail = screen->availableGeometry();
            topLeft.setX(qBound(avail.left(), topLeft.x(), avail.right() - width() + 1));
            topLeft.setY(qBound(avail.top(), topLeft.y(), avail.bottom() - height() + 1));
        }
        m_tailX = width() / 2;
        moveTo(topLeft);
        return;
    }
    const QRect anchor = m_anchorRect;
    const QScreen *screen = QGuiApplication::screenAt(anchorBottomCenter);
    QRect avail = screen != nullptr ? screen->availableGeometry() : QRect(0, 0, 1920, 1080);
    if (host != nullptr)
        avail = host->geometry();
    QRect target = bubblestyle::bubbleRectForAnchor(anchor, size(), avail, m_preset.placement);
    // 旧版 _place：气泡高过整块可用区时顶边贴住可用区上沿，别让夹取退化到屏外。
    if (target.height() > avail.height())
        target.moveTop(avail.top());
    m_tailX = qBound(16, anchor.center().x() - target.left(), qMax(16, width() - 16));
    // 吐气水泡按实际绘制轮廓底边做 visual_gap=7 修正，别把底部透明留白算进间距。
    if (m_preset.breath && target.bottom() < anchor.top()) {
        const qreal visualBottom =
            bubblestyle::breathSurfacePath(size(), m_tailX).boundingRect().bottom();
        int top = static_cast<int>(std::nearbyint(anchor.top() - kBreathVisualGap - visualBottom));
        top = std::min(std::max(top, avail.top()), avail.bottom() - target.height() + 1);
        target.moveTop(top);
    }
    moveTo(target.topLeft());
}

void SpeechBubble::setTextOpacity(qreal opacity) {
    m_textOpacity = qBound(0.0, opacity, 1.0);
    update();
}

void SpeechBubble::stopPageFade() {
    QPropertyAnimation *anim = m_pageFade.data();
    m_pageFade.clear();
    if (anim != nullptr) {
        anim->stop();  // stop 不触发 finished，换字回调不会执行
        anim->deleteLater();
    }
    setTextOpacity(1.0);
}

void SpeechBubble::flipToPage(int index) {
    stopPageFade();
    if (index < 0 || index >= m_pages.size())
        return;
    auto *fadeOut = new QPropertyAnimation(this, "textOpacity", this);
    fadeOut->setDuration(kPageFadeOutMs);
    fadeOut->setStartValue(1.0);
    fadeOut->setEndValue(0.0);
    m_pageFade = fadeOut;
    connect(fadeOut, &QPropertyAnimation::finished, this, [this, fadeOut, index]() {
        if (m_pageFade.data() != fadeOut)
            return;  // 已被 stopPageFade / 新翻页打断
        m_pageFade.clear();
        fadeOut->deleteLater();
        // 换页：layoutForText(true) 按已递增的 m_pageIndex 刷新正文与圆点，
        // 尺寸按所有页量过所以不跳；重排后仍按离散修正平滑落位。
        layoutForText(true);
        if (isVisible() && !m_anchor.isNull())
            moveAnchor(m_anchor);
        update();
        auto *fadeIn = new QPropertyAnimation(this, "textOpacity", this);
        fadeIn->setDuration(kPageFadeInMs);
        fadeIn->setStartValue(0.0);
        fadeIn->setEndValue(1.0);
        m_pageFade = fadeIn;
        connect(fadeIn, &QPropertyAnimation::finished, this, [this, fadeIn]() {
            if (m_pageFade.data() != fadeIn)
                return;
            m_pageFade.clear();
            fadeIn->deleteLater();
            setTextOpacity(1.0);
        });
        fadeIn->start();
    });
    fadeOut->start();
}

void SpeechBubble::showText(const QString &text, const QPoint &anchorBottomCenter,
                            int durationMs, bool sticky, const QString &subtitle,
                            const QString &accent) {
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty()) {
        dismiss();
        return;
    }
    m_rawText = trimmed;
    m_subtitle = subtitle.trimmed();
    m_accent = normalizeAccent(accent);
    m_image = QPixmap();
    m_stickyRequested = sticky;
    m_pageIndex = 0;
    m_baseMs = qMax(200, durationMs);
    m_held = false;
    m_pageTimer.stop();
    stopPageFade();
    layoutForText(false);
    m_remainingMs = m_totalMs;

    moveAnchor(anchorBottomCenter);
    show();
    raise();
    m_anchor = anchorBottomCenter;
    m_elapsed.restart();
    m_hideTimer.start(m_totalMs);
    startPageTimer();
}

void SpeechBubble::showImage(const QPixmap &image, const QPoint &anchorBottomCenter,
                             int durationMs, int scalePercent) {
    if (image.isNull()) {
        dismiss();
        return;
    }
    m_pageTimer.stop();
    stopPageFade();
    m_rawText.clear();
    m_displayText.clear();
    m_pages.clear();
    m_pageDwellMs.clear();
    m_pageDots.clear();
    m_subtitle.clear();
    m_subtitleRect = QRect();
    m_accent.clear();
    m_image = image;
    m_imageScale = scalePercent;
    m_anchor = anchorBottomCenter;
    m_baseMs = qMax(200, durationMs);
    m_totalMs = m_baseMs;
    m_remainingMs = m_totalMs;
    m_held = false;
    layoutForImage();

    moveAnchor(anchorBottomCenter);
    show();
    raise();
    m_elapsed.restart();
    m_hideTimer.start(m_totalMs);
}

void SpeechBubble::startPageTimer() {
    m_pageTimer.stop();
    if (m_pageIndex < m_pageDwellMs.size())
        m_pageTimer.start(qMax(1, m_pageDwellMs.at(m_pageIndex)));
}

void SpeechBubble::onPageTimeout() {
    // 末页停住：剩下的时间交给总倒计时收尾（暂停态下就一直停在这里）。
    if (m_pageIndex + 1 >= m_pages.size() || m_pageDwellMs.isEmpty())
        return;
    ++m_pageIndex;
    flipToPage(m_pageIndex);
    startPageTimer();
}

void SpeechBubble::dismiss() {
    m_hideTimer.stop();
    m_pageTimer.stop();
    stopPageFade();
    m_held = false;
    m_remainingMs = 0;
    if (isVisible())
        hide();
}

void SpeechBubble::hideQuietly() {
    m_hideTimer.stop();
    m_pageTimer.stop();
    stopPageFade();
    m_held = false;
    m_remainingMs = 0;
    if (isVisible()) {
        m_quietHide = true;
        hide();
    }
}

int SpeechBubble::remainingAutoHideMs() const {
    if (m_held)
        return m_remainingMs;
    if (!m_hideTimer.isActive())
        return 0;
    return qMax(0, m_remainingMs - static_cast<int>(m_elapsed.elapsed()));
}

bool SpeechBubble::holdAutoHide() {
    if (m_held)
        return true;
    if (!m_hideTimer.isActive())
        return false;
    const int elapsed = static_cast<int>(m_elapsed.elapsed());
    m_remainingMs = qMax(0, m_remainingMs - elapsed);
    m_hideTimer.stop();
    m_held = true;
    return true;
}

bool SpeechBubble::releaseAutoHide() {
    if (!m_held)
        return false;
    m_held = false;
    if (m_remainingMs <= 0) {
        dismiss();
        return true;
    }
    m_elapsed.restart();
    m_hideTimer.start(m_remainingMs);
    return true;
}

void SpeechBubble::paintEvent(QPaintEvent * /*event*/) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    // 分源强调色（D67/D69）：只染边框与来源徽标，正文仍用预设前景色。
    const QColor border = m_accent.isEmpty() ? QColor(m_preset.border) : QColor(m_accent);

    const qreal bubbleBottom = height() - kTailHeight;
    const qreal radius = m_preset.breath
                             ? qMin<qreal>(bubbleBottom / 2.2, width() / 2.2)
                             : qMin<qreal>(m_preset.radius, bubbleBottom / 2.0);
    QPainterPath path;
    if (m_preset.breath) {
        // 吐气水泡：有机椭圆轮廓 + 底部小尾巴 + 两枚小水泡点缀。
        path = bubblestyle::breathMainPath(size(), m_tailX);
        painter.setPen(QPen(border, 1.6));
        painter.setBrush(QColor(m_preset.background));
        painter.drawPath(path);
        painter.setPen(QPen(border, 1.1));
        painter.setBrush(QColor(m_preset.background));
        painter.drawEllipse(QRectF(width() - 12.0, 3.0, 7.0, 7.0));
        painter.drawEllipse(QRectF(width() - 4.0, 12.0, 4.0, 4.0));
    } else {
        path.addRoundedRect(QRectF(0.75, 0.75, width() - 1.5, bubbleBottom - 1.5),
                            radius, radius);
        // 尾巴指向桌宠（top_left / top_right 时随锚点偏移）。
        const qreal cx = m_tailX > 0 ? m_tailX : width() / 2.0;
        QPainterPath tail;
        tail.moveTo(cx - 8.0, bubbleBottom - 2.0);
        tail.lineTo(cx + 8.0, bubbleBottom - 2.0);
        tail.lineTo(cx, height() - 0.5);
        tail.closeSubpath();
        path = path.united(tail);
        QColor shadow(m_preset.shadow);
        shadow.setAlpha(45);
        painter.setPen(Qt::NoPen);
        painter.setBrush(shadow);
        painter.drawPath(path.translated(0, 2));
        painter.setPen(QPen(border, 1.4));
        painter.setBrush(QColor(m_preset.background));
        painter.drawPath(path);
    }

    if (!m_image.isNull()) {
        // 配图气泡：圆角裁剪绘制，白底衬边（彩蛋图片多为深底，白衬边统一观感）。
        painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
        QPainterPath clip;
        clip.addRoundedRect(QRectF(m_imageRect), 8, 8);
        painter.setClipPath(clip);
        painter.drawPixmap(m_imageRect, m_image);
        painter.setClipping(false);
        return;
    }

    // 正文：行是 `bubbletext` 逐字量出来的，这里逐行照画——不让 Qt 再折一次行
    // （二次排版可以差一个字，行尾会被切掉），行高按 lineSpacing 走，与量高一致。
    // 翻页淡入淡出只作用于正文（旧版 label 透明度效果；气泡背景/圆点不淡）。
    painter.save();
    painter.setOpacity(m_textOpacity);
    painter.setPen(QColor(m_preset.foreground));
    painter.setFont(font());
    const QFontMetrics fm(font());
    const QStringList lines = m_displayText.split(QLatin1Char('\n'));
    int y = m_textRect.top() + fm.ascent();
    for (const QString &line : lines) {
        painter.drawText(QPoint(m_textRect.left(), y), line);
        y += fm.lineSpacing();
    }
    painter.restore();
    if (m_subtitleRect.isValid() && !m_subtitle.isEmpty()) {
        QFont subFont = font();
        subFont.setPixelSize(qMax(1, qRound(12.0 * m_textScalePercent / 100.0)));
        painter.setFont(subFont);
        painter.setPen(m_accent.isEmpty() ? QColor(m_preset.foreground) : QColor(m_accent));
        painter.drawText(m_subtitleRect, Qt::TextWordWrap | Qt::AlignLeft | Qt::AlignTop,
                         m_subtitle);
        painter.setFont(font());
        painter.setPen(QColor(m_preset.foreground));
    }
    if (m_dotsRect.isValid()) {
        QFont dotsFont = font();
        dotsFont.setPixelSize(qMax(1, qRound(kDotsFontPx * m_textScalePercent / 100.0)));
        QColor dotsColor(m_preset.foreground);
        dotsColor.setAlpha(175);
        painter.setFont(dotsFont);
        painter.setPen(dotsColor);
        painter.drawText(m_dotsRect, Qt::AlignCenter, m_pageDots);
    }
    if (!m_buttonRects.isEmpty()) {
        QFont btnFont = font();
        btnFont.setPixelSize(12);
        painter.setFont(btnFont);
        for (int i = 0; i < m_buttonRects.size(); ++i) {
            painter.setPen(Qt::NoPen);
            painter.setBrush(QColor(45, 120, 220, 215));
            painter.drawRoundedRect(m_buttonRects.at(i), 6, 6);
            painter.setPen(Qt::white);
            painter.drawText(m_buttonRects.at(i), Qt::AlignCenter, m_buttonLabels.at(i));
        }
    }
}

void SpeechBubble::mouseReleaseEvent(QMouseEvent *event) {
    if (event->button() == Qt::LeftButton) {
        const QPoint pos = event->position().toPoint();
        for (int i = 0; i < m_buttonRects.size(); ++i) {
            if (m_buttonRects.at(i).contains(pos)) {
                emit buttonClicked(i);
                event->accept();
                return;
            }
        }
    }
    // M4-T25：普通气泡左键点击发 clicked（旧版窗口 _on_speech_bubble_clicked 口径：
    // 常驻交互/告警气泡——这里以 holdAutoHide 暂停态等价——点击必须 no-op）。
    if (event->button() == Qt::LeftButton && !m_held &&
        rect().contains(event->position().toPoint())) {
        emit clicked();
        event->accept();
        return;
    }
    QWidget::mouseReleaseEvent(event);
}

void SpeechBubble::hideEvent(QHideEvent *event) {
    m_hideTimer.stop();
    m_pageTimer.stop();
    stopPageFade();
    m_held = false;
    m_remainingMs = 0;
    QWidget::hideEvent(event);
    if (m_quietHide) {
        m_quietHide = false;  // 让位式收起：不发 hidden，上层保留提醒队列当前项
        return;
    }
    emit hidden();
}

}  // namespace pet
