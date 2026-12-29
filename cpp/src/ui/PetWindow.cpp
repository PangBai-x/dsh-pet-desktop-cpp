#include "ui/PetWindow.h"
#include "core/CharacterAlias.h"
#include "core/CharacterPack.h"
#include "core/MenuLayout.h"

#include <QApplication>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QMimeData>
#include <QUrl>

#include <QCloseEvent>
#include <QContextMenuEvent>
#include <QDebug>
#include <QDir>
#include <QEasingCurve>
#include <QFileInfo>
#include <QFont>
#include <QGuiApplication>
#include <QHideEvent>
#include <QKeyEvent>
#include <QMenu>
#include <QThread>
#include <QThreadPool>
#include <QRunnable>
#include <QPixmap>
#include <QMetaObject>
#include <QIcon>
#include <QAction>
#include <QMouseEvent>
#include <QPainter>
#include <QPropertyAnimation>
#include <QRandomGenerator>
#include <QScreen>
#include <QSet>
#include <QShowEvent>
#include <QStyle>
#include <QStyleOption>
#include <QTimer>
#include <QWidgetAction>

#include <cmath>
#include <limits>
#include <functional>

#include "core/AgentLink.h"
#include "core/AppIcon.h"
#include "core/AnimationMenu.h"
#include "core/AnimationThumbnail.h"
#include "core/ClipPlayer.h"
#include "core/ContextMenuPlacement.h"
#include "core/MediaCache.h"
#include "core/ClickSound.h"
#include "core/ClickTalk.h"
#include "core/BubbleStyle.h"
#include "core/EdgeProbe.h"
#include "core/FeatureActivation.h"
#include "core/Feeding.h"
#include "core/Festival.h"
#include "core/FunEntry.h"
#include "core/Logging.h"
#include "core/PerfStats.h"
#include "core/GuiStallSampler.h"
#include "core/MemDebug.h"
#include "core/Movement.h"
#include "core/Physics.h"
#include "core/Squash.h"
#include "core/MenuLayout.h"
#include "core/QuietMode.h"
#include "platform/AutoStart.h"
#include "platform/CaptureExclusion.h"
#include "platform/SoundPlayer.h"
#include "ui/OjingjingMenuEntry.h"
#include "ui/SpeechBubble.h"
#include "core/AgentLinkAnim.h"
#include "core/MenuIcons.h"
#include "core/WindowPlacement.h"
#include "ui/MenuCheckLayer.h"
#include "ui/UiTheme.h"
#include "core/MacWindowSpec.h"
#include "platform/WindowBehavior.h"

namespace pet {

namespace {
constexpr int kCornerMarginX = 64;
constexpr int kCornerMarginY = 96;
constexpr int kDragThreshold = 5;
constexpr int kHeadTopY = 60;  // 画布坐标（640×360）；manifest 缺失时的气泡锚点
constexpr int kPhysicsTickMs = 16;
constexpr double kPhysicsSubstepSec = 0.008;  // 旧版 _tick_throw_physics 分段积分上限
constexpr double kThrowSlowAnimSpeed = 400.0;  // 旧版 THROW_SLOW_ANIM_SPEED

/// 动画叶子菜单（M4-T29，旧版 anim_menu_stay_open）：stayOpen 时点击带
/// animStayOpen 属性的叶子只触发动作、不收起菜单（可连点多个动作连播）。
class AnimMenu : public QMenu {
public:
    explicit AnimMenu(QWidget *parent = nullptr) : QMenu(parent) {}
    bool stayOpen = false;

protected:
    void mouseReleaseEvent(QMouseEvent *event) override {
        if (stayOpen && event->button() == Qt::LeftButton) {
            QAction *act = actionAt(event->pos());
            if (act != nullptr && act->isEnabled() && !act->isSeparator() &&
                act->menu() == nullptr && act->property("animStayOpen").toBool()) {
                act->trigger();
                event->accept();
                return;
            }
        }
        QMenu::mouseReleaseEvent(event);
    }
};

class AnimationMenuIconBinder;

/// 后台解码一个动画代表帧（QThreadPool worker；结果经 QMetaObject::invokeMethod
/// 投递回 GUI 线程，菜单先销毁时自动丢弃，不碰已删 QAction）。
class AnimationIconTask : public QRunnable {
public:
    AnimationIconTask(QAction *action, const QString &path, QObject *binder)
        : m_action(action), m_path(path), m_binder(binder) {
        setAutoDelete(true);
    }
    void run() override;

private:
    QAction *m_action = nullptr;  // 仅作回传标识，绝不解引用
    QString m_path;
    QObject *m_binder = nullptr;
};

/// 动画菜单缩略图绑定器（M4-T34，旧版 context_menus/shared.py 口径）：
/// 命中缓存立即上图标；未命中先给中性占位圆点，仅在该子菜单展开时按最多
/// 2 并发后台解码代表帧（0.62 位置、128px），完成再替换 QAction 图标。
class AnimationMenuIconBinder : public QObject {
public:
    explicit AnimationMenuIconBinder(QObject *parent = nullptr) : QObject(parent) {}

    void bind(QAction *action, const QString &clipPath) {
        if (action == nullptr || clipPath.isEmpty())
            return;
        const QImage cached = animthumb::ThumbnailCache::instance().find(clipPath);
        if (!cached.isNull()) {
            action->setIcon(fittedIcon(cached));
            return;
        }
        action->setIcon(loadingIcon());
        m_queue.append({action, clipPath});
    }

    void start() {
        while (m_active < animthumb::kMaxConcurrentDecodes && !m_queue.isEmpty()) {
            const Item item = m_queue.takeFirst();
            ++m_active;
            QThreadPool::globalInstance()->start(
                new AnimationIconTask(item.action, item.path, this));
        }
    }

    void onDecoded(QAction *action, const QImage &image) {
        --m_active;
        if (!image.isNull() && action != nullptr)
            action->setIcon(fittedIcon(image));
        start();
    }

private:
    static QIcon fittedIcon(const QImage &image) {
        QPixmap pix = QPixmap::fromImage(image);
        if (pix.width() > 20 || pix.height() > 20)
            pix = pix.scaled(20, 20, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        return QIcon(pix);
    }
    static QIcon loadingIcon() {
        static const QIcon icon = [] {
            QPixmap pix(18, 18);
            pix.fill(Qt::transparent);
            QPainter painter(&pix);
            painter.setRenderHint(QPainter::Antialiasing, true);
            painter.setPen(Qt::NoPen);
            painter.setBrush(QColor(190, 196, 208, 160));
            painter.drawEllipse(QRectF(3, 3, 12, 12));
            painter.end();
            return QIcon(pix);
        }();
        return icon;
    }
    struct Item {
        QAction *action;
        QString path;
    };
    QList<Item> m_queue;
    int m_active = 0;
};

void AnimationIconTask::run() {
    const QImage image = animthumb::ThumbnailCache::instance().load(m_path);
    QAction *action = m_action;
    AnimationMenuIconBinder *binder = static_cast<AnimationMenuIconBinder *>(m_binder);
    QMetaObject::invokeMethod(binder, [action, binder, image]() {
        binder->onDecoded(action, image);
    });
}

AnimationMenuIconBinder *iconBinderFor(AnimMenu *menu) {
    static QHash<const QMenu *, AnimationMenuIconBinder *> binders;
    if (AnimationMenuIconBinder *binder = binders.value(menu, nullptr))
        return binder;
    auto *binder = new AnimationMenuIconBinder(menu);
    binders.insert(menu, binder);
    QObject::connect(menu, &QMenu::aboutToShow, binder, [binder]() { binder->start(); });
    QObject::connect(menu, &QObject::destroyed, [menu]() { binders.remove(menu); });
    return binder;
}

QStringList clipNames(const QList<CharacterClip> &clips) {
    QStringList names;
    for (const CharacterClip &clip : clips)
        names.append(clip.name);
    return names;
}

bool prewarmAborted(const std::shared_ptr<AnimationPrewarmControl> &control, qint64 generation) {
    return control->cancelled.load() || control->paused.load()
           || control->generation.load() != generation;
}

bool waitInteractionClear(const std::shared_ptr<AnimationPrewarmControl> &control,
                          qint64 generation) {
    while (mediacache::interactionHeld()) {
        if (prewarmAborted(control, generation))
            return false;
        QThread::msleep(50);
    }
    return !prewarmAborted(control, generation);
}

void warmFirstFrameTimed(const QString &path) {
    const bool on = perfstats::enabled();
    const double start = on ? perfstats::clock() : 0.0;
    mediacache::firstFrame(path);
    if (on)
        perfstats::time(QStringLiteral("prewarm.ff_ms"), perfstats::clock() - start);
}

/// 单路径首帧预热任务（R60：高优先级交互核 / 预测预热共用）。
class PrewarmPathTask : public QRunnable {
public:
    PrewarmPathTask(QString path, std::shared_ptr<AnimationPrewarmControl> control,
                    qint64 generation, bool yieldToInteraction, bool stagger)
        : m_path(std::move(path)),
          m_control(std::move(control)),
          m_generation(generation),
          m_yieldToInteraction(yieldToInteraction),
          m_stagger(stagger) {
        setAutoDelete(true);
    }
    void run() override {
        if (m_stagger)
            QThread::msleep(QRandomGenerator::global()->bounded(51));
        if (prewarmAborted(m_control, m_generation))
            return;
        if (m_yieldToInteraction && !waitInteractionClear(m_control, m_generation))
            return;
        if (prewarmAborted(m_control, m_generation))
            return;
        if (!mediacache::sharedDecodeEnabled())
            return;
        warmFirstFrameTimed(m_path);
    }

private:
    QString m_path;
    std::shared_ptr<AnimationPrewarmControl> m_control;
    qint64 m_generation = 0;
    bool m_yieldToInteraction = false;
    bool m_stagger = false;
};

/// 低优先级串行预热批次（1 worker；每段前阻塞让路交互；代次失配不写完成标志）。
class PrewarmBatchTask : public QRunnable {
public:
    PrewarmBatchTask(QStringList paths, std::shared_ptr<AnimationPrewarmControl> control,
                     qint64 generation)
        : m_paths(std::move(paths)), m_control(std::move(control)), m_generation(generation) {
        setAutoDelete(true);
    }
    void run() override {
        bool completed = true;
        for (const QString &path : m_paths) {
            if (prewarmAborted(m_control, m_generation)) {
                completed = false;
                break;
            }
            if (!waitInteractionClear(m_control, m_generation)) {
                completed = false;
                break;
            }
            if (!mediacache::sharedDecodeEnabled()) {
                completed = false;
                break;
            }
            warmFirstFrameTimed(path);
        }
        if (m_generation == m_control->generation.load()) {
            m_control->lowInFlight.store(false);
            if (completed && !m_control->paused.load() && !m_control->cancelled.load())
                m_control->lowDone.store(true);
        }
    }

private:
    QStringList m_paths;
    std::shared_ptr<AnimationPrewarmControl> m_control;
    qint64 m_generation = 0;
};

/// R63 观测计时作用域：只在 perfstats 开启时读时钟并记 `name`。
class PerfTimeScope {
public:
    explicit PerfTimeScope(const char *name)
        : m_name(name), m_on(perfstats::enabled()),
          m_start(m_on ? perfstats::clock() : 0.0) {}
    ~PerfTimeScope() {
        if (m_on)
            perfstats::time(QString::fromLatin1(m_name), perfstats::clock() - m_start);
    }
private:
    const char *m_name;
    bool m_on;
    double m_start;
};

/// R63 冻结现场活动面包屑：进入重路径标活动名，退出恢复 event-loop。
class GuiActivityScope {
public:
    explicit GuiActivityScope(const char *activity) : m_on(perfstats::enabled()) {
        if (m_on)
            guistall::setActivity(QString::fromLatin1(activity));
    }
    ~GuiActivityScope() {
        if (m_on)
            guistall::setActivity(QStringLiteral("event-loop"));
    }
private:
    bool m_on;
};

}  // namespace

int PetWindow::displayWidth() const {
    return qRound(CharacterLibrary::kCanvasWidth * m_scale);
}
int PetWindow::displayHeight() const {
    return qRound(CharacterLibrary::kCanvasHeight * m_scale);
}
double PetWindow::playerSpeed() const {
    return m_player != nullptr ? m_player->speed() : 0.0;
}

void PetWindow::setPetScale(double scale) {
    if (!qIsFinite(scale) || scale <= 0.0)
        return;
    scale = qBound(0.1, scale, 4.0);
    if (std::abs(scale - m_scale) < 1e-6)
        return;
    if (m_edgeProbe.active() || m_probeWindowActive) {
        // 缩放改窗尺寸前先退出探头姿态（M4-T28）
        m_edgeProbe.reset();
        applyProbePose();
    }
    // 旧版 change_scale 口径：保持角色脚底不动（这里取虚拟帧底边中心）。
    const QPoint oldFrame = virtualFramePos();
    const int oldCenterX = oldFrame.x() + displayWidth() / 2;
    const int oldBottom = oldFrame.y() + displayHeight();
    m_scale = scale;
    m_drawDelta = QPoint();
    setFixedSize(displayWidth(), displayHeight() + m_captureHeadroom);
    if (isVisible()) {
        applyVirtualFramePos(QPointF(oldCenterX - displayWidth() / 2,
                                     oldBottom - displayHeight()));
    }
    update();
}

bool PetWindow::setCaptureHeadroom(int px) {
    px = qMax(0, px);
    if (m_probeWindowActive)
        return false;  // 探头窗口是旋转外接正方形，不叠加头顶余量
    if (px == m_captureHeadroom)
        return false;
    const QPointF oldFrame = frameOriginOnScreen();
    m_captureHeadroom = px;
    m_drawDelta = QPoint();
    setFixedSize(displayWidth(), displayHeight() + m_captureHeadroom);
    applyVirtualFramePos(oldFrame);  // 帧内容位置不动：余量只改变窗口透明上沿
    update();
    return true;
}

QRect PetWindow::contentRect() const {
    const QPointF origin = frameOriginOnScreen();
    return QRect(QPoint(qRound(origin.x()), qRound(origin.y())),
                 QSize(displayWidth(), displayHeight()));
}

QRect PetWindow::visibleContentRect() const {
    const QRect content = contentRect();
    if (m_frame.isNull() || m_probeWindowActive)
        return content;
    if (!m_visibleBoundsValid) {
        m_visibleBoundsValid = true;
        m_visibleBoundsSource = QRect();
        QImage image = m_frame;
        if (image.format() != QImage::Format_RGBA8888
            && image.format() != QImage::Format_ARGB32
            && image.format() != QImage::Format_ARGB32_Premultiplied) {
            image = image.convertToFormat(QImage::Format_RGBA8888);
        }
        int minX = image.width();
        int minY = image.height();
        int maxX = -1;
        int maxY = -1;
        const bool rgba = image.format() == QImage::Format_RGBA8888;
        for (int y = 0; y < image.height(); ++y) {
            const uchar *line = image.constScanLine(y);
            for (int x = 0; x < image.width(); ++x) {
                const int alpha = rgba ? line[x * 4 + 3]
                                       : qAlpha(reinterpret_cast<const QRgb *>(line)[x]);
                if (alpha >= 16) {
                    minX = std::min(minX, x);
                    minY = std::min(minY, y);
                    maxX = std::max(maxX, x);
                    maxY = std::max(maxY, y);
                }
            }
        }
        if (maxX >= minX && maxY >= minY)
            m_visibleBoundsSource = QRect(minX, minY, maxX - minX + 1, maxY - minY + 1);
    }
    if (m_visibleBoundsSource.isEmpty())
        return content;
    const int bw = displayWidth();
    const int bh = displayHeight();
    const double sx = static_cast<double>(bw) / m_frame.width();
    const double sy = static_cast<double>(bh) / m_frame.height();
    QRect local(qRound(m_visibleBoundsSource.x() * sx),
                qRound(m_visibleBoundsSource.y() * sy),
                qMax(1, qRound(m_visibleBoundsSource.width() * sx)),
                qMax(1, qRound(m_visibleBoundsSource.height() * sy)));
    if (frameMirrored())
        local.moveLeft(bw - local.x() - local.width());
    const QPointF origin = frameOriginOnScreen();
    return local.translated(qRound(origin.x()), qRound(origin.y()));
}

QPoint PetWindow::virtualFramePos() const {
    const QPointF origin = frameOriginOnScreen();
    return QPoint(qRound(origin.x()), qRound(origin.y()));
}

QPoint PetWindow::frameBaseOffsetLocal() const {
    const double bw = displayWidth();
    const double bh = displayHeight();
    const double oy = m_probeWindowActive ? (height() - bh) / 2.0
                                          : static_cast<double>(height() - bh);
    return QPoint(qRound((width() - bw) / 2.0), qRound(oy));
}

QRect PetWindow::bodyWindowLocalRect() const {
    return bodyLocalRect().translated(frameBaseOffsetLocal());
}

QPoint PetWindow::frameOriginLocal() const {
    const QPoint base = frameBaseOffsetLocal();
    return m_probeWindowActive ? base : base + m_drawDelta;
}

void PetWindow::setDrawDelta(const QPoint &delta) {
    if (m_drawDelta == delta)
        return;
    m_drawDelta = delta;
    update();
    if (m_bubble != nullptr && m_bubble->isVisible())
        m_bubble->moveAnchor(bubbleAnchorGlobal(), false);
    emit moved(framePos());
}

void PetWindow::setScreenRectsForTest(const QList<QRect> &screens) {
    m_screenRectsOverride.clear();
    for (const QRect &rect : screens) {
        if (rect.width() > 0 && rect.height() > 0)
            m_screenRectsOverride.append(rect);
    }
}

QList<QRect> PetWindow::availableScreenRects() const {
    if (!m_screenRectsOverride.isEmpty())
        return m_screenRectsOverride;
    QList<QRect> out;
    const QList<QScreen *> screens = QGuiApplication::screens();
    for (const QScreen *screen : screens) {
        if (screen == nullptr)
            continue;
        const QRect rect = screen->availableGeometry();
        if (rect.width() > 0 && rect.height() > 0)
            out.append(rect);
    }
    if (out.isEmpty()) {
        const QScreen *primary = QGuiApplication::primaryScreen();
        if (primary != nullptr) {
            const QRect rect = primary->availableGeometry();
            if (rect.width() > 0 && rect.height() > 0)
                out.append(rect);
        }
    }
    return out;
}

QRect PetWindow::currentScreenRect() const {
    const QList<QRect> screens = availableScreenRects();
    if (screens.isEmpty())
        return QRect();
    const QPoint center = frameGeometry().center();
    for (const QRect &rect : screens) {
        if (rect.contains(center))
            return rect;
    }
    int best = 0;
    double bestDistance = std::numeric_limits<double>::infinity();
    for (int i = 0; i < screens.size(); ++i) {
        const QRect &rect = screens.at(i);
        const double dx = qMax(qMax(double(rect.left()) - center.x(), 0.0),
                               double(center.x()) - rect.right());
        const double dy = qMax(qMax(double(rect.top()) - center.y(), 0.0),
                               double(center.y()) - rect.bottom());
        const double distance = dx * dx + dy * dy;
        if (distance < bestDistance) {
            bestDistance = distance;
            best = i;
        }
    }
    return screens.at(best);
}

QList<QRect> PetWindow::screenRects() const {
    const QList<QRect> all = availableScreenRects();
    if (all.isEmpty())
        return {};
    if (!m_allowCrossScreen) {
        const QRect current = currentScreenRect();
        return current.isValid() ? QList<QRect>{current} : QList<QRect>{};
    }
    return all;
}

bool PetWindow::corridorMotion() const {
    return m_dragging || m_mode == Mode::Drag || m_mode == Mode::Thrown;
}

void PetWindow::applyVirtualFramePos(const QPointF &virtualTopLeft,
                                     const QRect &bodyBounds) {
    const QList<QRect> screens = screenRects();
    const QPoint baseOffset = frameBaseOffsetLocal();
    const QPointF virtualWindowTopLeft = virtualTopLeft - QPointF(baseOffset);
    // R62：多屏过缝通行（旧版 overlay/corridor 语义）——拖拽/抛掷期间活动域放宽
    // 到各屏并集外接矩形（可经过空洞）；常规移动身体逐点须被并集覆盖，落空洞
    // 则夹进最近屏（`PetWindow` 单窗直接移动；无需 drawDelta，跨屏窗可跨屏显示）。
    if (m_allowCrossScreen && bodyBounds.isNull() && screens.size() >= 2) {
        const QPoint frame = placement::clampFrameToScreens(
            virtualTopLeft, bodyLocalRect(), screens, corridorMotion());
        const QPoint windowTopLeft = frame - baseOffset;
        setDrawDelta(QPoint());
        if (windowTopLeft != pos())
            move(windowTopLeft);
        return;
    }
    const QRect avail = bodyBounds.isNull()
                            ? (screens.isEmpty() ? QRect() : screens.first())
                            : currentScreenRect();
    if (avail.isEmpty()) {
        setDrawDelta(QPoint());
        const QPoint p(qRound(virtualWindowTopLeft.x()), qRound(virtualWindowTopLeft.y()));
        if (p != pos())
            move(p);
        return;
    }
    const placement::BodyPlacement placed = placement::placeByBody(
        virtualWindowTopLeft, size(), bodyWindowLocalRectForClamp(), avail, bodyBounds);
    setDrawDelta(placed.drawDelta);
    if (placed.windowTopLeft != pos())
        move(placed.windowTopLeft);
}

QPoint PetWindow::clampVirtualTarget(const QPoint &virtualTopLeft) const {
    const QList<QRect> screens = screenRects();
    if (m_allowCrossScreen && screens.size() >= 2) {
        return placement::clampFrameToScreens(QPointF(virtualTopLeft), bodyLocalRect(),
                                              screens, corridorMotion());
    }
    if (screens.isEmpty())
        return virtualTopLeft;
    const QPoint baseOffset = frameBaseOffsetLocal();
    const placement::BodyPlacement placed = placement::placeByBody(
        QPointF(virtualTopLeft) - QPointF(baseOffset), size(),
        bodyWindowLocalRectForClamp(), screens.first());
    return placed.windowTopLeft + placed.drawDelta + baseOffset;
}

bool PetWindow::snapBodyToNearestScreen() {
    if (!m_allowCrossScreen)
        return false;
    const QList<QRect> screens = screenRects();
    if (screens.size() < 2)
        return false;
    const QRect body = bodyRectOnScreen();
    const auto snapped = placement::snapToNearestScreen(body, screens);
    if (!snapped.has_value())
        return false;
    const QRect bodyLocal = bodyLocalRect();
    const QPoint frame(snapped->x() - bodyLocal.x(), snapped->y() - bodyLocal.y());
    applyVirtualFramePos(QPointF(frame));
    return true;
}

bool PetWindow::isAtGround() const {
    const QList<QRect> screens = screenRects();
    if (screens.isEmpty())
        return true;
    const QRect body = bodyRectOnScreen();
    QRect target = screens.first();
    if (screens.size() > 1) {
        const int index = placement::nearestScreenIndex(body, screens);
        if (index >= 0)
            target = screens.at(index);
    }
    return body.bottom() >= target.bottom() - 1;
}

QRect PetWindow::playBounds() const {
    // 允许跨屏（M4-T27，旧键 allow_cross_screen）：所有屏可用区的并集包围矩形；
    // 关闭时只看当前所在一屏（旧版默认：桌宠留在启动那块屏）。
    const QList<QRect> screens = screenRects();
    if (screens.isEmpty())
        return QRect();
    if (m_allowCrossScreen)
        return placement::unitedRect(screens);
    return screens.first();
}

QPoint PetWindow::clampDragTarget(const QPoint &topLeft) const {
    const QList<QRect> screens = screenRects();
    if (m_allowCrossScreen && screens.size() >= 2) {
        return placement::clampFrameToScreens(QPointF(topLeft), bodyLocalRect(), screens,
                                              true);
    }
    return clampVirtualTarget(topLeft);
}

void PetWindow::applyCaptureExclusion() {
    if (!m_cfg.hideFromCapture) {
        if (m_captureApplied) {
            setWindowCaptureExclusion(reinterpret_cast<quintptr>(winId()), false);
            m_captureApplied = false;
        }
        return;
    }
    m_captureApplied = setWindowCaptureExclusion(reinterpret_cast<quintptr>(winId()), true);
}

void PetWindow::applyClickThrough() {
    const bool want = effectiveMouseThrough();
    if (m_clickThroughApplied == want)
        return;
    m_clickThroughApplied = want;
    const bool wasVisible = isVisible();
    setWindowFlag(Qt::WindowTransparentForInput, want);
    if (wasVisible)
        show();  // setWindowFlag 会隐窗：恢复显示（showEvent 里重放捕获排除）
    applyCaptureExclusion();
}

void PetWindow::setFullscreenPassthrough(bool on) {
    if (m_fsPassthrough == on)
        return;
    m_fsPassthrough = on;
    applyClickThrough();
    qInfo().noquote() << "全屏鼠标穿透：" << (on ? QStringLiteral("开") : QStringLiteral("关"));
}

void PetWindow::setMouseThrough(bool on) {
    if (m_userMouseThrough == on)
        return;
    m_userMouseThrough = on;
    applyClickThrough();
    qInfo().noquote() << "鼠标穿透：" << (on ? QStringLiteral("开") : QStringLiteral("关"));
}

// ── 边缘探头（M4-T28，移植旧版 pet/sprite_edge_probe.py）──────────────────

QRect PetWindow::bodyLocalRect() const {
    const QRect box = m_library.bodyBox();
    if (box.isValid()) {
        return QRect(qRound(box.x() * m_scale), qRound(box.y() * m_scale),
                     qMax(1, qRound(box.width() * m_scale)),
                     qMax(1, qRound(box.height() * m_scale)));
    }
    const int w = displayWidth();
    const int h = displayHeight();
    return QRect(qMax(1, w / 4), qMax(1, h / 4), qMax(1, w / 2), qMax(1, h / 2));
}

QRectF PetWindow::bodyLocalRectF() const {
    const QRect body = bodyLocalRect();
    return QRectF(body);
}

QRect PetWindow::bodyWindowLocalRectForClamp() const {
    const QRect body = bodyWindowLocalRect();
    if (!corridorMotion() || m_frame.isNull() || m_probeWindowActive)
        return body;
    // 拖拽/抛掷动作的可见轮廓常比 manifest 的 body_box 更舒展（如 xiaoke drag
    // 帧头顶比 body_box 高 10 画布像素）；贴边钳制用「身体框 ∪ 当前帧可见轮廓」，
    // 避免鼠标把桌宠提到屏幕上沿时头顶被裁。静止落位仍按 body_box 保持身体贴四边。
    if (!m_visibleBoundsValid)
        visibleContentRect();
    if (m_visibleBoundsSource.isEmpty())
        return body;
    const double sx = static_cast<double>(displayWidth()) / m_frame.width();
    const double sy = static_cast<double>(displayHeight()) / m_frame.height();
    const QPoint base = frameBaseOffsetLocal();
    const QRect visible(qRound(m_visibleBoundsSource.x() * sx) + base.x(),
                        qRound(m_visibleBoundsSource.y() * sy) + base.y(),
                        qMax(1, qRound(m_visibleBoundsSource.width() * sx)),
                        qMax(1, qRound(m_visibleBoundsSource.height() * sy)));
    return body.united(visible);
}

QPointF PetWindow::frameOriginOnScreen() const {
    const double bw = displayWidth();
    const double bh = displayHeight();
    // 探头放大窗口时帧居中；平时帧贴窗口底部——头顶余量只往上长（M4-T85）。
    const double oy = m_probeWindowActive ? (height() - bh) / 2.0
                                          : static_cast<double>(height() - bh);
    const QPointF base(x() + (width() - bw) / 2.0, y() + oy);
    return m_probeWindowActive ? base : base + QPointF(m_drawDelta);
}

QRect PetWindow::bodyRectOnScreen() const {
    const QPointF origin = frameOriginOnScreen();
    const QRectF body = bodyLocalRectF();
    return QRect(qRound(origin.x() + body.x()), qRound(origin.y() + body.y()),
                 qRound(body.width()), qRound(body.height()));
}

int PetWindow::probeWindowSide() const {
    // 旋转最大 45° 时投影 bbox 边长为 (w+h)/√2；放 2px 余量避免抗锯齿裁边。
    const double bw = displayWidth();
    const double bh = displayHeight();
    const int side = static_cast<int>(std::ceil((bw + bh) / std::sqrt(2.0))) + 2;
    return qMax(side, static_cast<int>(qMax(bw, bh)) + 2);
}

void PetWindow::onEdgeProbeTick() {
    if (!m_cfg.edgeProbeEnabled || !isVisible())
        return;
    const QRect bounds = playBounds();
    if (bounds.isEmpty())
        return;
    const QString side = edgeprobe::edgeSideAtRest(bodyRectOnScreen(), bounds);
    const bool thrown = m_mode == Mode::Thrown;
    const bool atRest =
        m_mode == Mode::Idle && !m_dragging && !m_slingAiming && !m_throwEggActive;
    if (m_edgeProbe.tick(nowSeconds(), side, atRest, thrown))
        applyProbePose();
}

void PetWindow::applyProbePose() {
    const bool active = m_edgeProbe.active();
    const double angle = m_edgeProbe.angle();
    const double exposure = m_edgeProbe.exposure();
    const QString side = m_edgeProbe.side();
    const int bw = displayWidth();
    const int bh = displayHeight();

    if (active) {
        if (side == QLatin1String("left") || side == QLatin1String("right"))
            m_probeExitSide = side;
        if (!m_probeWindowActive) {
            const QPoint oldVirtual = virtualFramePos();
            if (m_captureHeadroom > 0) {
                // 探头窗口是旋转外接正方形，不叠加头顶余量：先收回（脚底不动）。
                const int bottom = y() + height();
                m_captureHeadroom = 0;
                setFixedSize(bw, bh);
                move(x(), bottom - bh);
            }
            // 进入：放大窗口为旋转外接正方形（保持帧中心不动），停掉随机行为。
            m_probeBounds = playBounds();
            if (m_probeBounds.isEmpty())
                m_probeBounds = QRect(oldVirtual.x(), oldVirtual.y(), bw, bh);
            m_probeCenterY = oldVirtual.y() + bh / 2.0;
            m_drawDelta = QPoint();
            m_probeWindowActive = true;
            m_movePlan.active = false;
            m_idleTimer->stop();
            if (m_mode == Mode::Move || m_mode == Mode::Turn || m_mode == Mode::Action) {
                m_mode = Mode::Idle;
                playIdle();
                m_idleTimer->stop();
            }
            const int probeSide = probeWindowSide();
            setFixedSize(probeSide, probeSide);
            move(qRound(oldVirtual.x() + bw / 2.0 - probeSide / 2.0),
                 qRound(m_probeCenterY - probeSide / 2.0));
            qInfo().noquote() << QStringLiteral("边缘探头：进入侧=%1").arg(m_probeExitSide);
        }
        const QRect bounds = m_probeBounds;
        const QPointF origin((width() - bw) / 2.0, (height() - bh) / 2.0);
        const QRectF bodyWin = bodyLocalRectF().translated(origin.x(), origin.y());
        const QRectF projected =
            edgeprobe::rotatedBounds(bodyWin, QRectF(0, 0, width(), height()), angle);
        const double targetX = edgeprobe::probeTargetX(side, exposure, projected, bounds);
        const int nx = qRound(targetX);
        const int ny = qRound(m_probeCenterY - height() / 2.0);
        if (pos() != QPoint(nx, ny))
            move(nx, ny);
    } else if (m_probeWindowActive) {
        // 退出：恢复基础尺寸并把身体摆回贴边（屏内）位置（旧 cancel → 常规钳制）。
        m_probeWindowActive = false;
        setFixedSize(bw, bh);
        const QRect bounds = m_probeBounds.isNull() ? playBounds() : m_probeBounds;
        const QRectF body = bodyLocalRectF();
        double nx = x();
        if (!bounds.isNull()) {
            if (m_probeExitSide == QLatin1String("right"))
                nx = (bounds.x() + bounds.width()) - (body.x() + body.width());
            else
                nx = bounds.x() - body.x();
        }
        const int ny = qRound(m_probeCenterY - bh / 2.0);
        applyVirtualFramePos(QPointF(nx, ny));
        m_suggestedPos = framePos();
        qInfo().noquote() << QStringLiteral("边缘探头：退出侧=%1").arg(m_probeExitSide);
        emit positionCommitted(framePos());
    }
    update();
}

PetWindow::PetWindow(QString assetsDir, QWidget *parent, const QString &userDataDir)
    : QWidget(parent),
      m_assetsDir(std::move(assetsDir)),
      m_userDataDir(userDataDir),
      m_player(new ClipPlayer(this)),
      m_idleTimer(new QTimer(this)),
      m_lowFpsTimer(new QTimer(this)),
      m_mediaPrewarmTimer(new QTimer(this)),
      m_selfTalkTimer(new QTimer(this)),
      m_clickSpeechTimer(new QTimer(this)),
      m_physicsTimer(new QTimer(this)),
      m_dragMoveCoalesceTimer(new QTimer(this)),
      m_positionSyncTimer(new QTimer(this)),
      m_squashTimer(new QTimer(this)),
      m_probeTimer(new QTimer(this)) {
    // 无边框 + 置顶 + 工具窗（Windows 上是 WS_EX_TOOLWINDOW，不进任务栏/Alt-Tab）
    // + 不抢焦点（点击桌宠不应把用户正在用的窗口顶掉前台）。
    setWindowFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::Tool |
                   Qt::WindowDoesNotAcceptFocus | macwindow::noShadowFlag());
    macwindow::prepareToolWindow(this);
    if (auto *app = qobject_cast<QApplication *>(QCoreApplication::instance())) {
        connect(app, &QGuiApplication::applicationStateChanged, this,
                [this](Qt::ApplicationState state) { onApplicationStateChanged(state); });
    }
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_ShowWithoutActivating);
    setAcceptDrops(true);
    setAutoFillBackground(false);
    setFixedSize(displayWidth(), displayHeight());
    setWindowTitle(QStringLiteral("dsh-pet-desktop-cpp"));
    // 标题栏图标（4.4.195，旧版 pet/application_icon.py）：直播捕获模式会露出标题栏。
    setWindowIcon(loadApplicationIcon(m_assetsDir));

    m_clock.start();
    m_lastInteractionSec = nowSeconds();

    m_prewarmPool = new QThreadPool(this);
    m_prewarmPool->setMaxThreadCount(3);  // 旧版高优先级并发上限 3
    m_prewarmControl = std::make_shared<AnimationPrewarmControl>();

    m_idleTimer->setSingleShot(true);
    m_lowFpsTimer->setInterval(1000);  // 每秒判定一次闲置降帧
    m_mediaPrewarmTimer->setSingleShot(true);
    connect(m_mediaPrewarmTimer, &QTimer::timeout, this, &PetWindow::onMediaPrewarmTimeout);
    connect(m_lowFpsTimer, &QTimer::timeout, this, &PetWindow::onLowFpsTick);
    m_selfTalkTimer->setSingleShot(true);
    m_clickSpeechTimer->setSingleShot(true);
    m_clickSpeechTimer->setInterval(600000);  // 旧版 _CLICK_GATE_MAX_SECONDS = 600s
    connect(m_clickSpeechTimer, &QTimer::timeout, this,
            [this]() { endClickSelfTalkSpeech(m_clickSpeechText); });
    m_physicsTimer->setTimerType(Qt::PreciseTimer);
    // 普通拖拽 8ms 合帧 + moveEvent 0ms 同帧合并（R68 D2，旧版
    // `DRAG_MOVE_COALESCE_MS` / `_position_sync_pending`）：高回报率鼠标下
    // 只消费最新目标，同一 GUI 帧内多次 moveEvent 只同步一次气泡与监听器。
    m_dragMoveCoalesceTimer->setSingleShot(true);
    m_dragMoveCoalesceTimer->setInterval(8);
    m_dragMoveCoalesceTimer->setTimerType(Qt::PreciseTimer);
    connect(m_dragMoveCoalesceTimer, &QTimer::timeout, this, &PetWindow::consumeDragMove);
    m_positionSyncTimer->setSingleShot(true);
    m_positionSyncTimer->setInterval(0);
    connect(m_positionSyncTimer, &QTimer::timeout, this, &PetWindow::syncPositionNow);
    connect(m_idleTimer, &QTimer::timeout, this, &PetWindow::onIdleRollTimeout);
    connect(m_selfTalkTimer, &QTimer::timeout, this, &PetWindow::onSelfTalkTimeout);
    connect(m_physicsTimer, &QTimer::timeout, this, &PetWindow::onPhysicsTick);
    // Q 弹挤压（R55，旧版 _squash_timer）：16ms 精确定时，时长 220ms。
    m_squashTimer->setInterval(kPhysicsTickMs);
    m_squashTimer->setTimerType(Qt::PreciseTimer);
    connect(m_squashTimer, &QTimer::timeout, this, &PetWindow::onSquashTick);
    m_probeTimer->setInterval(33);  // 边缘探头 ~30Hz 驱动（M4-T28）
    connect(m_probeTimer, &QTimer::timeout, this, &PetWindow::onEdgeProbeTick);

    refreshTrayIcon();

    connect(m_player, &ClipPlayer::frameReady, this, &PetWindow::onClipFrame);
    connect(m_player, &ClipPlayer::clipFinished, this, &PetWindow::onClipFinished);
    connect(m_player, &ClipPlayer::failed, this, &PetWindow::onClipFailed);

    QString error;
    if (!m_library.load(m_assetsDir, m_cfg.character, &error, m_userDataDir))
        qWarning().noquote() << "角色动画素材加载失败：" << error;

    // R63 观测模式 GUI 帧间隔看门狗（默认关闭零开销；>50ms 分桶 / >100ms 落日志+冻结现场）
    if (perfstats::enabled()) {
        m_jankLastSec = perfstats::clock();
        m_jankTimer = new QTimer(this);
        m_jankTimer->setInterval(4);
        m_jankTimer->setTimerType(Qt::PreciseTimer);
        connect(m_jankTimer, &QTimer::timeout, this, &PetWindow::onJankCheck);
        m_jankTimer->start();
        guistall::attach(this);
    }

    // 预测式接力预热（R60，旧版 predictive_prewarm.PredictivePrewarm）：
    // 掷骰与现场共用 rollNextCandidateName；预热经 warmPredicted 后台任务。
    m_predictivePrewarm = std::make_unique<predictive::PredictivePrewarm>(
        [this](const QString &exclude) { return rollNextCandidateName(exclude); },
        [this](const QString &name) { warmPredicted(name); },
        [this](const QString &name) { return shouldPredictPrewarm(name); });
}

PetWindow::~PetWindow() {
    shutdown();
    if (m_bubble != nullptr) {
        m_bubble->disconnect(this);
        delete m_bubble;
        m_bubble = nullptr;
    }
}

void PetWindow::shutdown() {
    if (m_prewarmControl) {
        m_prewarmControl->cancelled.store(true);
        m_prewarmControl->paused.store(true);
        m_prewarmControl->generation.fetch_add(1);
    }
    if (m_predictivePrewarm)
        m_predictivePrewarm->clear();
    mediacache::setPinnedPaths({});
    m_idleTimer->stop();
    m_mediaPrewarmTimer->stop();
    m_lowFpsTimer->stop();
    m_selfTalkTimer->stop();
    if (m_clickSpeechTimer != nullptr)
        m_clickSpeechTimer->stop();
    m_physicsTimer->stop();
    clearDragMove();
    m_positionSyncPending = false;
    if (m_positionSyncTimer != nullptr)
        m_positionSyncTimer->stop();
    if (m_squashTimer != nullptr) {
        m_squashTimer->stop();
        m_squashActive = false;
        m_squashProgress = 1.0;
        m_slingshotReboundProgress = 0.0;
    }
    if (m_probeTimer != nullptr)
        m_probeTimer->stop();
    if (m_jankTimer != nullptr)
        m_jankTimer->stop();
    guistall::detach();
    m_movePlan.active = false;
    if (m_bubble != nullptr)
        m_bubble->dismiss();
    if (m_player != nullptr)
        m_player->stop();
    if (m_prewarmPool != nullptr) {
        m_prewarmPool->clear();
        m_prewarmPool->waitForDone(5000);
    }
}

void PetWindow::setAudioDuck(bool duck) {
    m_audioDuck = duck;
}

void PetWindow::setStreamCaptureMode(bool on) {
    if (m_streamCaptureMode == on)
        return;
    m_streamCaptureMode = on;
    const bool wasVisible = isVisible();
    const QPoint oldPos = pos();
    const QSize oldSize = size();
    // Qt::Tool 映射 WS_EX_TOOLWINDOW，会被 OBS/直播姬窗口捕获过滤；
    // 切到普通顶层窗并给可见标题（旧版 pet/window.py build_window_flags 口径）。
    Qt::WindowFlags flags = windowFlags();
    flags &= ~(Qt::Window | Qt::Tool);
    flags |= on ? Qt::Window : Qt::Tool;
    // 捕获模式下气泡是主窗的子控件，快速对话要在里面敲字：主窗不能再拒绝焦点
    // （旧版直播捕获形态本就不带这个标志）。代价是点桌宠会抢一下前台。
    if (on)
        flags &= ~Qt::WindowDoesNotAcceptFocus;
    else
        flags |= Qt::WindowDoesNotAcceptFocus;
    setWindowFlags(flags);
    setWindowTitle(on ? QStringLiteral("dsh-pet 桌宠")
                      : QStringLiteral("dsh-pet-desktop-cpp"));
    if (wasVisible) {
        move(oldPos);
        resize(oldSize);
        show();  // setWindowFlags 会重建原生窗并先隐藏；showEvent 会重放捕获排除
    }
    // 头顶气泡随主窗一起被捕获（M4-T85）：改为主窗子控件；关闭时收回头顶余量。
    if (m_bubble != nullptr)
        m_bubble->setCaptureCompat(on, this);
    if (!on)
        setCaptureHeadroom(0);
    qInfo().noquote() << "直播捕获兼容：" << (on ? QStringLiteral("开（普通顶层窗）")
                                                 : QStringLiteral("关（Tool 窗口）"));
    emit streamCaptureModeChanged(on);
}

QString PetWindow::pickLinkAnim() {
    QStringList acts;
    for (const CharacterClip &clip : m_library.randomClips())
        acts.append(clip.name);
    return agentlink::nextLinkAnim(acts, &m_linkSeq);
}

bool PetWindow::isOneShotLinkPlaying() const {
    return m_mode == Mode::Click || m_mode == Mode::Action || m_mode == Mode::Turn
           || m_mode == Mode::Move;
}

void PetWindow::setLinkBusy(bool busy) {
    if (m_linkBusy == busy)
        return;
    m_linkBusy = busy;
    if (busy) {
        if (m_linkAnimCurrent.isEmpty() && m_pendingLinkAnim.isEmpty())
            requestLinkAnim(pickLinkAnim());
    } else {
        m_pendingLinkAnim.clear();
        requestLinkIdle();
    }
}

void PetWindow::requestLinkAnim(const QString &name) {
    if (name.isEmpty() || m_dragging || m_mode == Mode::Drag || m_mode == Mode::Thrown)
        return;
    m_pendingLinkAnim = name;
    m_pendingLinkIdle = false;
    if (!isOneShotLinkPlaying())
        playPendingLinkAnim();
}

void PetWindow::playPendingLinkAnim() {
    const QString name = m_pendingLinkAnim;
    m_pendingLinkAnim.clear();
    if (name.isEmpty())
        return;
    if (!playAnimationByName(name)) {
        m_linkAnimCurrent.clear();
        if (m_pendingLinkIdle || !m_linkBusy)
            playIdle();
        return;
    }
    m_linkAnimCurrent = name;
    m_lastAnim = name;
}

void PetWindow::requestLinkIdle() {
    m_pendingLinkAnim.clear();
    m_linkAnimCurrent.clear();
    if (isOneShotLinkPlaying()) {
        m_pendingLinkIdle = true;
        return;
    }
    m_pendingLinkIdle = false;
    playIdle();
}

void PetWindow::playLinkFailAnim() {
    QStringList acts;
    for (const CharacterClip &clip : m_library.randomClips())
        acts.append(clip.name);
    const QString name = agentlink::pickFailAnim(acts);
    if (!name.isEmpty())
        requestLinkAnim(name);
}

void PetWindow::setSuspended(bool suspended) {
    if (m_suspended == suspended)
        return;
    m_suspended = suspended;
    if (suspended) {
        // 锁屏/挂起：窗口仍 isVisible()，主动压到 T3 档位并停播放节拍。
        m_idleTimer->stop();
        pausePrewarm();
        m_lowFpsTimer->stop();
        m_selfTalkTimer->stop();
        m_physicsTimer->stop();
        clearDragMove();
        if (m_probeTimer != nullptr)
            m_probeTimer->stop();
        if (m_player != nullptr)
            m_player->stop();
    } else {
        noteInteraction();
        if (!m_prewarmHidden)
            resumePrewarm();
    }
}

QString PetWindow::runtimeDisabledReason(const QString &actionId, const Config &cfg) {
    if (actionId == QLatin1String("weather") || actionId == QLatin1String("weather_cities")) {
        return cfg.weatherEnabled ? QString()
                                  : QStringLiteral("天气功能已在设置中关闭");
    }
    if (actionId == QLatin1String("network_info")) {
        return cfg.networkInfoMenuEnabled
                   ? QString()
                   : QStringLiteral("已在设置里关闭「网络信息」菜单入口");
    }
    return {};
}

void PetWindow::applyConfig(const Config &cfg) {
    m_cfg = cfg;
    refreshTrayIcon();  // R79：角色切换时窗口/托盘图标跟随角色包
    // 桌宠窗口整体不透明度（M4-T24，旧版 pet_opacity 10–100，100 = 不透明）。
    setWindowOpacity(qBound(10, cfg.petOpacity, 100) / 100.0);
    // 气泡文字缩放（M4-T24，旧版 bubble_text_scale 50–300%）。
    if (m_bubble != nullptr) {
        m_bubble->setTextScalePercent(cfg.bubbleTextScale);
        m_bubble->setStyleId(cfg.selfTalkBubbleStyle);
    }
    // 动画播放速率（M4-T23，旧版 playback_speed）：实时作用于解码帧间隔。
    m_player->setSpeed(cfg.playbackSpeed);
    // 动画间隔与闲置省电降帧（M4-T49）：改配置视为一次交互，立即恢复全帧率。
    m_animationGapSeconds = qBound(0.0, cfg.animationGapSeconds, 3600.0);
    m_idleLowFpsEnabled = cfg.idleLowFpsEnabled;
    m_idleLowFpsThreshold = qBound(1.0, cfg.idleLowFpsThreshold, 3600.0);
    // R37：首帧缓存 / 预热力度 / 预测预热提前量 / FFmpeg 定期回收（旧版 5 个性能键）。
    mediacache::configure(cfg.experimentalSharedDecode, cfg.firstFrameCacheMaxMb);
    m_mediaPrewarm = cfg.mediaPrewarm;
    m_predictPrewarmLeadMs = cfg.predictPrewarmLeadMs;
    m_ffmpegRecycleMinutes = cfg.ffmpegRecycleMinutes;
    m_lastMediaRecycleSec = nowSeconds();
    noteInteraction();
    if (m_idleLowFpsEnabled && isVisible()) {
        if (!m_lowFpsTimer->isActive())
            m_lowFpsTimer->start();
    } else {
        m_lowFpsTimer->stop();
    }
    // 显示大小（M4-T23，旧版 scale）：脚底锚定重排窗口尺寸。
    setPetScale(qIsFinite(cfg.scale) && cfg.scale > 0.0
                    ? qBound(0.1, cfg.scale, 4.0)
                    : CharacterLibrary::kDefaultScale);
    // 锁定位置生效时结束进行中的拖动 / 瞄准（旧版 set_lock_position 口径）。
    if (cfg.lockPosition) {
        if (m_slingAiming)
            cancelSlingshot(false);
        if (m_dragging) {
            m_dragging = false;
            m_dragMoved = false;
            m_physicsTimer->stop();
            m_dragTrail.clear();
            if (m_mode == Mode::Drag || m_mode == Mode::Thrown) {
                const bool wasFlying = m_mode == Mode::Thrown;
                m_mode = Mode::Idle;
                emit positionCommitted(framePos());
                playIdle();
                if (wasFlying)
                    emit flightChanged(false);
            }
        }
    }
    // 窗口置顶（旧版键 on_top；右键「桌宠控制」切换）。
    const bool currentlyOnTop = (windowFlags() & Qt::WindowStaysOnTopHint) != Qt::WindowFlags{};
    if (currentlyOnTop != cfg.onTop) {
        setWindowFlag(Qt::WindowStaysOnTopHint, cfg.onTop);
        if (isVisible())
            show();  // setWindowFlag 会隐窗，恢复显示
        macwindow::scheduleNativeWindowHints(this, cfg.onTop);
        if (cfg.onTop)
            raise();
    } else if (cfg.onTop) {
        macwindow::applyNativeWindowHints(winId(), true);
    }
    // 跨屏边界（M4-T27）与捕获排除（旧键 hide_from_capture）随配置即时生效。
    m_allowCrossScreen = cfg.allowCrossScreen;
    setStreamCaptureMode(cfg.streamCaptureMode);
    applyCaptureExclusion();
    m_facing = cfg.facing == QLatin1String("right") ? QStringLiteral("right")
                                                    : QStringLiteral("left");
    // 换角色时重扫素材。
    if (CharacterLibrary::canonicalId(cfg.character) != m_library.characterId()) {
        QString error;
        if (!m_library.load(m_assetsDir, cfg.character, &error, m_userDataDir))
            qWarning().noquote() << "切换角色素材失败：" << error;
        m_frame = QImage();
        m_visibleBoundsValid = false;
        m_movePlan.active = false;
        m_started = false;
        if (m_predictivePrewarm)
            m_predictivePrewarm->clear();
        if (isVisible()) {
            m_started = true;
            playIdle();
        }
        update();
    }
    // R60：配置/角色落定后刷新后台预热管线与 pinned 交互核。
    prewarmMedia();
    // 边缘探头（M4-T28，旧键 edge_probe_enabled）：开关即时生效/收起。
    m_edgeProbe.setEnabled(cfg.edgeProbeEnabled);
    if (m_probeTimer != nullptr) {
        if (cfg.edgeProbeEnabled && isVisible()) {
            if (!m_probeTimer->isActive())
                m_probeTimer->start();
        } else {
            m_probeTimer->stop();
        }
    }
    if (m_probeWindowActive)
        applyProbePose();
    scheduleSelfTalk(false);
}

QPoint PetWindow::defaultCornerPos() const {
    const QScreen *screen = QGuiApplication::primaryScreen();
    if (screen == nullptr)
        return QPoint(kCornerMarginX, kCornerMarginY);
    const QRect avail = screen->availableGeometry();
    const int x = avail.x() + avail.width() - width() - kCornerMarginX;
    const int y = avail.y() + avail.height() - height() - kCornerMarginY;
    return QPoint(qMax(avail.x(), x), qMax(avail.y(), y));
}

bool PetWindow::isOnSomeScreen(const QPoint &topLeft) const {
    const QPoint center = topLeft + QPoint(width() / 2, height() / 2);
    for (const QRect &rect : availableScreenRects()) {
        if (rect.contains(center))
            return true;
    }
    return false;
}

void PetWindow::restorePosition(const QPoint &saved) {
    if (saved.x() >= -displayWidth() && saved.y() >= -displayHeight()
        && isOnSomeScreen(saved)) {
        applyVirtualFramePos(saved);
        m_suggestedPos = framePos();
        return;
    }
    resetToDefaultCorner();
}

void PetWindow::resetToDefaultCorner() {
    if (m_edgeProbe.active() || m_probeWindowActive) {
        m_edgeProbe.reset();
        applyProbePose();
    }
    m_drawDelta = QPoint();
    move(defaultCornerPos());
    m_suggestedPos = framePos();
    update();
}

void PetWindow::paintEvent(QPaintEvent * /*event*/) {
    GuiActivityScope activity("paintEvent");
    PerfTimeScope perfTimer("paint.draw");
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    if (!m_frame.isNull()) {
        painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
        if (m_probeWindowActive) {
            // 边缘探头（M4-T28）：窗口放大为旋转外接正方形，帧绕窗口中心旋转 ±45°；
            // 朝向镜像先于旋转（在帧局部坐标里绕中心镜像）。
            const double bw = displayWidth();
            const double bh = displayHeight();
            painter.translate(width() / 2.0, height() / 2.0);
            painter.rotate(m_edgeProbe.angle());
            if (frameMirrored())
                painter.scale(-1.0, 1.0);
            painter.drawImage(QRectF(-bw / 2.0, -bh / 2.0, bw, bh), m_frame);
        } else {
            // 帧画在窗口里的原点处（头顶余量在位时贴窗口底部，M4-T85）；下面的镜像 /
            // 旋转 / 形变都以帧自己的中心和矩形为准，窗口尺寸变了也不走样。
            const QRectF frameRect(0, 0, displayWidth(), displayHeight());
            // Q 弹挤压（R55，旧版 squash / 弹弓回弹绘制分支）：绘制矩形与命中判定
            // 共用 drawRectLocal()；瞄准中优先走瞄准形变，不再叠 Q 弹。
            const QRectF drawRect = drawRectLocal();
            const QPointF frameCenter = drawRect.center();
            painter.save();
            painter.translate(frameOriginLocal());
            if (frameMirrored()) {
                painter.translate(frameRect.width(), 0);
                painter.scale(-1.0, 1.0);
            }
            // 扔蛋彩蛋（M4-T10-4）：飞行中整帧围绕中心旋转头随速度方向。
            if (m_throwEggActive && m_throwEggAngle != 0.0) {
                painter.translate(frameCenter);
                painter.rotate(m_throwEggAngle);
                painter.translate(-frameCenter);
            }
            // 弹弓瞄准各向异性形变（旧 slingshot_deformation 口径：拉伸/压缩轴
            // 投影到 widget 轴，任意拉拽角度连续无分支）。
            if (m_slingAiming) {
                const QPointF pull(m_slingCursor - m_slingAnchorCursor);
                const double len = std::hypot(pull.x(), pull.y());
                const double progress =
                    qBound(0.0, len / physics::kSlingshotMaxDistance, 1.0);
                const physics::SlingshotDeformation def =
                    physics::slingshotDeformation(pull.x(), pull.y(), progress);
                painter.translate(frameRect.center());
                painter.scale(def.sx, def.sy);
                painter.translate(-frameRect.center());
            }
            painter.drawImage(drawRect, m_frame);
            painter.restore();
        }
    } else if (!m_icon.isNull()) {
        const int size = qMin(width(), height()) - 40;
        const QPixmap scaled =
            m_icon.scaled(size, size, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        painter.drawPixmap((width() - scaled.width()) / 2, 20, scaled);
    } else {
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(90, 160, 220, 200));
        painter.drawEllipse(rect().center() - QPoint(50, 40), 50, 50);
        painter.setPen(QColor(70, 90, 110, 180));
        QFont caption = font();
        caption.setPointSizeF(qMax(8.0, caption.pointSizeF() - 1.0));
        painter.setFont(caption);
        painter.drawText(QRect(0, height() - 28, width(), 22), Qt::AlignCenter,
                         QStringLiteral("C++ 重构版 · 动画未加载"));
    }

    // 弹弓瞄准 UI（M4-T10-4）：橡皮带（105 alpha）+ 轨迹预览（150 alpha 渐变、
    // 半径 2.8→1.45，旧 paintEvent:2388/2411-2412 同一组观感取值）。
    if (m_slingAiming) {
        painter.setRenderHint(QPainter::Antialiasing, true);
        // 以帧内容（角色画布）自己的矩形与中心为准，与头顶余量无关。
        const QRectF frame(QRect(frameOriginLocal(), QSize(displayWidth(), displayHeight())));
        const QPointF center = frame.center();
        const QPointF topLeft(frameGeometry().topLeft());
        const QPointF cursorLocal = QPointF(m_slingCursor) - topLeft;
        QPointF dir = cursorLocal - center;
        double dirLen = std::hypot(dir.x(), dir.y());
        if (dirLen < 1e-6) {
            dir = QPointF(1.0, 0.0);
            dirLen = 1.0;
        }
        // 橡皮带起点 = 中心沿「中心→光标」方向射出可见矩形的交点（旧
        // _slingshot_band_points 同式）；终点 = 真实光标（拉到头不回缩）。
        const double tx = dir.x() != 0.0
                              ? (dir.x() > 0 ? frame.right() - center.x()
                                             : frame.left() - center.x()) / dir.x()
                              : 1e9;
        const double ty = dir.y() != 0.0
                              ? (dir.y() > 0 ? frame.bottom() - center.y()
                                             : frame.top() - center.y()) / dir.y()
                              : 1e9;
        const double tEdge = qMin(tx, ty);
        const QPointF bandStart = center + dir * tEdge;

        QPen bandPen(QColor(255, 255, 255, 105), 2.0);
        bandPen.setCapStyle(Qt::RoundCap);
        painter.setPen(bandPen);
        painter.drawLine(bandStart, cursorLocal);

        // 轨迹预览：与 fire 同口径的初速 × 0.8s 抛物线采样。
        // 弹射方向 = 拉拽的反方向（旧 sprite_slingshot.update_pull：
        // pull = anchor_cursor - cursor，往后拉、往前飞）。
        const QPointF pull(QPointF(m_slingAnchorCursor) - QPointF(m_slingCursor));
        const double length = std::hypot(pull.x(), pull.y());
        if (length >= physics::kSlingshotMinDistance) {
            const double distance = qMin(length, physics::kSlingshotMaxDistance);
            const double speed =
                physics::slingshotSpeed(distance, physics::kSlingshotMinDistance,
                                        physics::kSlingshotMaxDistance,
                                        physics::throwSpeedCap(m_cfg.throwStrength));
            const QPointF velocity(pull.x() / length * speed, pull.y() / length * speed);
            const QList<physics::SlingshotPoint> trajectory =
                physics::slingshotTrajectory(velocity.x(), velocity.y(), 0.8, 12);
            const QPointF anchorLocal = QPointF(m_slingAnchor) - topLeft;
            for (int i = 0; i < trajectory.size(); ++i) {
                const double fade =
                    1.0 - static_cast<double>(i) / qMax(1, trajectory.size() - 1);
                const double radius = 2.8 - (2.8 - 1.45) * i / qMax(1, trajectory.size() - 1);
                painter.setPen(Qt::NoPen);
                painter.setBrush(QColor(255, 255, 255,
                                        qRound(150.0 * fade)));
                painter.drawEllipse(
                    anchorLocal + QPointF(trajectory.at(i).x, trajectory.at(i).y),
                    radius, radius);
            }
        }
    }
}

void PetWindow::refreshTrayIcon() {
    // R80：角色配图池目录（dafeiyu / xiaoke / other）的 icon.ico|png 优先；
    // 用户角色包 → 内置 characters/<id> → dafeiyu 系沿用全局 icon.ico → 角色预览图 →
    // 全局 icon.ico。切换角色后窗口/托盘图标随之变化。
    const QString cid = m_cfg.character.trimmed().toLower();
    const QString poolName = funentry::characterPoolName(m_cfg.character);
    const QString family = funentry::characterFamilyName(m_cfg.character);
    QStringList candidates;
    if (!m_userDataDir.isEmpty() && !cid.isEmpty()) {
        const QString base = QDir(m_userDataDir).filePath(QStringLiteral("characters/") + cid);
        const QString pack = charpack::activeVersionDir(base);
        if (!pack.isEmpty()) {
            candidates << QDir(pack).filePath(QStringLiteral("icon.ico"))
                       << QDir(pack).filePath(QStringLiteral("icon.png"));
        }
        candidates << QDir(base).filePath(QStringLiteral("icon.ico"))
                   << QDir(base).filePath(QStringLiteral("icon.png"));
    }
    if (!m_assetsDir.isEmpty()) {
        if (!cid.isEmpty()) {
            const QString pool = QDir(m_assetsDir).filePath(poolName);
            candidates << QDir(pool).filePath(QStringLiteral("icon.ico"))
                       << QDir(pool).filePath(QStringLiteral("icon.png"));
            const QString base = QDir(m_assetsDir).filePath(QStringLiteral("characters/") + cid);
            candidates << QDir(base).filePath(QStringLiteral("icon.ico"))
                       << QDir(base).filePath(QStringLiteral("icon.png"));
            // dafeiyu 系沿用既有全局图标（assets/icon.ico），保持原有观感。
            if (family == QLatin1String("dafeiyu"))
                candidates << QDir(m_assetsDir).filePath(QStringLiteral("icon.ico"));
            candidates << QDir(m_assetsDir)
                              .filePath(QStringLiteral("pack_previews/") + family
                                        + QStringLiteral(".png"));
        }
        candidates << QDir(m_assetsDir).filePath(QStringLiteral("icon.ico"));
    }
    QPixmap icon;
    QIcon multiSizeIcon;
    for (const QString &path : candidates) {
        if (!QFileInfo::exists(path))
            continue;
        // .ico 走 QIcon 加载以保留全部尺寸（16–256），托盘 / 窗口图标按需取最优尺寸。
        QIcon candidateIcon(path);
        if (!candidateIcon.isNull()) {
            multiSizeIcon = candidateIcon;
            icon = candidateIcon.pixmap(256, 256);
            if (!icon.isNull())
                break;
        }
        icon.load(path);
        if (!icon.isNull())
            break;
    }
    m_icon = icon;
    m_trayIcon = multiSizeIcon.isNull() ? (icon.isNull() ? QIcon() : QIcon(icon))
                                        : multiSizeIcon;
    setWindowIcon(m_trayIcon);
}

QIcon PetWindow::trayIcon() const {
    if (!m_trayIcon.isNull())
        return m_trayIcon;
    if (!m_icon.isNull())
        return QIcon(m_icon);
    return style()->standardIcon(QStyle::SP_ComputerIcon);
}

bool PetWindow::alphaHit(const QPoint &widgetPos) const {
    if (widgetPos.x() < 0 || widgetPos.y() < 0 || widgetPos.x() >= width() ||
        widgetPos.y() >= height())
        return false;
    // 头顶余量是纯透明区域（M4-T85）：不算命中，否则透明头顶也能拖动桌宠。
    if (widgetPos.y() < frameOriginLocal().y())
        return false;
    if (m_frame.isNull())
        return true;
    if (m_probeWindowActive) {
        // 边缘探头旋转/放大后的反变换：绕窗口中心反转 ±angle → 镜像回原帧 → 取 alpha。
        const double bw = displayWidth();
        const double bh = displayHeight();
        const double rad = -m_edgeProbe.angle() * M_PI / 180.0;
        const double dx = widgetPos.x() + 0.5 - width() / 2.0;
        const double dy = widgetPos.y() + 0.5 - height() / 2.0;
        double fx = dx * std::cos(rad) - dy * std::sin(rad) + bw / 2.0;
        double fy = dx * std::sin(rad) + dy * std::cos(rad) + bh / 2.0;
        if (fx < 0.0 || fy < 0.0 || fx >= bw || fy >= bh)
            return false;
        if (frameMirrored())
            fx = bw - fx;
        const int px =
            qBound(0, static_cast<int>(fx * m_frame.width() / bw), m_frame.width() - 1);
        const int py =
            qBound(0, static_cast<int>(fy * m_frame.height() / bh), m_frame.height() - 1);
        return qAlpha(m_frame.pixel(px, py)) >= 16;
    }
    // 命中判定在帧坐标系里做：头顶余量在位时窗口坐标要先减去帧原点。
    const QPoint framePos = widgetPos - frameOriginLocal();
    const int bw = displayWidth();
    const int bh = displayHeight();
    // Q 弹挤压期间绘制矩形可能越出原帧框，命中也要按当前绘制矩形反算（R55）。
    const QRectF drawRect = drawRectLocal();
    double fxNorm = 0.0;
    double fyNorm = 0.0;
    if (drawRect != QRectF(0, 0, bw, bh)) {
        if (!drawRect.contains(QPointF(framePos))) {
            return false;
        }
        fxNorm = (framePos.x() - drawRect.x()) / drawRect.width();
        fyNorm = (framePos.y() - drawRect.y()) / drawRect.height();
    } else {
        if (framePos.x() < 0 || framePos.y() < 0 || framePos.x() >= bw ||
            framePos.y() >= bh)
            return false;
        fxNorm = framePos.x() / static_cast<double>(bw);
        fyNorm = framePos.y() / static_cast<double>(bh);
    }
    const int hitX = frameMirrored() ? bw - 1 - static_cast<int>(fxNorm * bw)
                                     : static_cast<int>(fxNorm * bw);
    const int fx = qBound(0, hitX * m_frame.width() / bw, m_frame.width() - 1);
    const int fy = qBound(0, static_cast<int>(fyNorm * bh) * m_frame.height() / bh,
                          m_frame.height() - 1);
    return qAlpha(m_frame.pixel(fx, fy)) >= 16;
}

bool PetWindow::playClip(const QString &path, bool loop, Mode mode) {
    if (path.isEmpty())
        return false;
    m_idleTimer->stop();
    // 切换素材即复位播放速率到用户倍率（旧版 _switch 口径；飞行期另由物理 tick 叠加）。
    m_player->setSpeed(qBound(0.1, m_cfg.playbackSpeed, 8.0));
    QString error;
    const QString playbackPath = m_library.playbackPathFor(path);
    if (!m_player->playFile(playbackPath, loop, 0, &error)) {
        qWarning().noquote() << "播放动画失败：" << error;
        emit animationError(error);
        return false;
    }
    m_mode = mode;
    m_currentClipPath = path;  // 逻辑源路径：菜单/预热/测试按源素材认身份
    m_currentClipName = QFileInfo(path).completeBaseName();
    // 旧版 _switch 换代：作废上一动画代次的预测（记录由 consume 校验自然失效）。
    if (m_predictivePrewarm)
        m_predictivePrewarm->beginAnim(m_currentClipName);
    return true;
}

bool PetWindow::frameMirrored() const {
    // 朝右且当前片段没有登记 no_mirror 时镜像（旧版 pet_sprite._mirror_frame）：
    // 内含文字的动画（text_clips.json）不做水平镜像，否则文字反着显示。
    return m_facing == QLatin1String("right") && !m_library.noMirror().contains(m_currentClipName);
}

bool PetWindow::predictionPending() const {
    return m_predictivePrewarm && m_predictivePrewarm->hasPrediction();
}

QString PetWindow::predictedAnimation() const {
    return m_predictivePrewarm ? m_predictivePrewarm->predictedName() : QString();
}

int PetWindow::predictionMadeCount() const {
    return m_predictivePrewarm ? m_predictivePrewarm->made() : 0;
}

int PetWindow::predictionHitCount() const {
    return m_predictivePrewarm ? m_predictivePrewarm->hit() : 0;
}

int PetWindow::predictionMissInvalidCount() const {
    return m_predictivePrewarm ? m_predictivePrewarm->missInvalid() : 0;
}

bool PetWindow::prewarmEnabled() const {
    return m_prewarmControl && !m_prewarmControl->cancelled.load() && !m_idleLowFpsEnabled
           && !m_suspended && mediacache::sharedDecodeEnabled();
}

bool PetWindow::prewarmPausedNow() const {
    return m_prewarmHidden || m_suspended || !prewarmEnabled()
           || (m_prewarmControl && m_prewarmControl->paused.load());
}

QStringList PetWindow::highPriorityPrewarmPaths() const {
    QStringList paths;
    QSet<QString> seen;
    const auto add = [&](const CharacterClip &clip) {
        const QString path = clip.playbackPath();
        if (path.isEmpty() || seen.contains(path))
            return;
        seen.insert(path);
        paths.append(path);
    };
    // 旧版优先级：click（点击回应）→ turn（转向）→ drag（拖拽），首帧 pinned。
    for (const CharacterClip &clip : m_library.clickClips())
        add(clip);
    for (const CharacterClip &clip : m_library.turnClips())
        add(clip);
    add(m_library.dragClip());
    return paths;
}

QStringList PetWindow::lowPriorityPrewarmPaths() const {
    if (m_mediaPrewarm != QLatin1String("full"))
        return {};
    const QStringList high = highPriorityPrewarmPaths();
    QSet<QString> seen(high.begin(), high.end());
    QStringList paths;
    const auto add = [&](const CharacterClip &clip) {
        const QString path = clip.playbackPath();
        if (path.isEmpty() || seen.contains(path))
            return;
        seen.insert(path);
        paths.append(path);
    };
    // 旧版低优池：idle + move + random（排除已在高优的素材，保序去重）。
    for (const CharacterClip &clip : m_library.idleClips())
        add(clip);
    for (const CharacterClip &clip : m_library.moveClips())
        add(clip);
    for (const CharacterClip &clip : m_library.randomClips())
        add(clip);
    return paths;
}

QStringList PetWindow::prewarmMoveNames() const {
    QStringList names;
    for (const CharacterClip &clip : m_library.moveClips())
        names.append(clip.name);
    return names;
}

void PetWindow::prewarmMedia() {
    m_mediaPrewarmTimer->stop();
    if (m_prewarmControl) {
        // 配置/角色重建：换代作废旧批次并允许重新排期。
        m_prewarmControl->generation.fetch_add(1);
        m_prewarmControl->lowInFlight.store(false);
        m_prewarmControl->lowDone.store(false);
    }
    if (!prewarmEnabled()) {
        if (m_prewarmControl)
            m_prewarmControl->paused.store(true);
        mediacache::setPinnedPaths({});
        return;
    }
    const QStringList high = highPriorityPrewarmPaths();
    mediacache::setPinnedPaths(high);
    const bool lifecyclePaused = m_prewarmHidden || m_suspended;
    m_prewarmControl->paused.store(lifecyclePaused);
    if (lifecyclePaused)
        return;
    // 高优先级交互核立刻后台预热（minimal 只保元信息不预解码首帧）；
    // 低优先级池由 2s 定时器补全（仅 full 档预解码首帧）。
    if (m_mediaPrewarm != QLatin1String("minimal"))
        startHighPriorityPrewarm();
    scheduleLowPriorityPrewarm();
}

void PetWindow::startHighPriorityPrewarm() {
    if (!prewarmEnabled() || !m_prewarmControl || m_prewarmControl->paused.load()
        || m_prewarmControl->cancelled.load())
        return;
    if (m_mediaPrewarm == QLatin1String("minimal"))
        return;
    const QStringList paths = highPriorityPrewarmPaths();
    if (paths.isEmpty())
        return;
    const qint64 generation = m_prewarmControl->generation.load();
    for (const QString &path : paths) {
        m_prewarmPool->start(
            new PrewarmPathTask(path, m_prewarmControl, generation,
                                /*yieldToInteraction=*/false, /*stagger=*/true));
    }
}

void PetWindow::scheduleLowPriorityPrewarm() {
    if (!prewarmEnabled() || !m_prewarmControl)
        return;
    if (m_mediaPrewarm != QLatin1String("full"))
        return;  // balanced/minimal 低优只建元信息、不预解码首帧
    if (m_prewarmControl->paused.load() || m_prewarmControl->cancelled.load()
        || m_prewarmControl->lowDone.load())
        return;
    if (lowPriorityPrewarmPaths().isEmpty()) {
        m_prewarmControl->lowDone.store(true);
        return;
    }
    if (!m_mediaPrewarmTimer->isActive())
        m_mediaPrewarmTimer->start(2000);
}

void PetWindow::startLowPriorityPrewarm() {
    if (!prewarmEnabled() || !m_prewarmControl || m_prewarmControl->paused.load()
        || m_prewarmControl->cancelled.load())
        return;
    if (m_mediaPrewarm != QLatin1String("full") || m_prewarmControl->lowDone.load())
        return;
    if (m_prewarmControl->lowInFlight.exchange(true))
        return;  // 同一时间最多一个在飞批次
    const QStringList paths = lowPriorityPrewarmPaths();
    if (paths.isEmpty()) {
        m_prewarmControl->lowInFlight.store(false);
        m_prewarmControl->lowDone.store(true);
        return;
    }
    const qint64 generation = m_prewarmControl->generation.load();
    m_prewarmPool->start(new PrewarmBatchTask(paths, m_prewarmControl, generation));
}

void PetWindow::pausePrewarm() {
    m_mediaPrewarmTimer->stop();
    if (m_prewarmControl) {
        m_prewarmControl->paused.store(true);
        m_prewarmControl->generation.fetch_add(1);
    }
    if (m_predictivePrewarm)
        m_predictivePrewarm->clear();
}

void PetWindow::resumePrewarm() {
    if (!prewarmEnabled() || !m_prewarmControl || m_prewarmHidden || m_suspended)
        return;
    m_prewarmControl->paused.store(false);
    m_prewarmControl->generation.fetch_add(1);
    m_prewarmControl->lowInFlight.store(false);
    mediacache::setPinnedPaths(highPriorityPrewarmPaths());
    if (m_mediaPrewarm != QLatin1String("minimal"))
        startHighPriorityPrewarm();
    if (!m_prewarmControl->lowDone.load())
        scheduleLowPriorityPrewarm();
}

void PetWindow::onMediaPrewarmTimeout() {
    if (!prewarmEnabled() || !m_prewarmControl)
        return;
    if (m_prewarmControl->paused.load() || m_prewarmControl->cancelled.load())
        return;
    // 交互让路：菜单/拖拽/点击动画期间不启动低优批次，50ms 短间隔重排期。
    if (m_contextMenuOpen || mediacache::interactionHeld()) {
        m_mediaPrewarmTimer->start(50);
        return;
    }
    startLowPriorityPrewarm();
}

void PetWindow::warmPredicted(const QString &name) {
    if (name.isEmpty() || !prewarmEnabled() || !m_prewarmControl)
        return;
    if (m_prewarmControl->paused.load() || m_prewarmControl->cancelled.load())
        return;
    const auto findPath = [&](const QList<CharacterClip> &clips) -> QString {
        for (const CharacterClip &clip : clips) {
            if (clip.name == name)
                return clip.playbackPath();
        }
        return QString();
    };
    QString path = findPath(m_library.randomClips());
    if (path.isEmpty())
        path = findPath(m_library.idleClips());
    if (path.isEmpty())
        path = findPath(m_library.moveClips());
    if (path.isEmpty())
        path = findPath(m_library.turnClips());
    if (path.isEmpty())
        path = findPath(m_library.clickClips());
    if (path.isEmpty() && m_library.dragClip().name == name)
        path = m_library.dragClip().playbackPath();
    if (path.isEmpty())
        return;
    const qint64 generation = m_prewarmControl->generation.load();
    m_prewarmPool->start(
        new PrewarmPathTask(path, m_prewarmControl, generation,
                            /*yieldToInteraction=*/true, /*stagger=*/false));
}

bool PetWindow::shouldPredictPrewarm(const QString &name) const {
    const auto contains = [&name](const QList<CharacterClip> &clips) {
        for (const CharacterClip &clip : clips) {
            if (clip.name == name)
                return true;
        }
        return false;
    };
    return contains(m_library.randomClips()) || contains(m_library.idleClips())
           || (!m_cfg.noMove && contains(m_library.moveClips()));
}

void PetWindow::predictPrewarmOnFrame() {
    if (!m_predictivePrewarm || m_library.randomClips().isEmpty() || m_gapStartedAt >= 0.0)
        return;  // gap 期间不预测（旧版 _predict_prewarm 守卫）
    if (m_prewarmHidden || m_suspended)
        return;  // 隐藏/挂起后迟到的帧不重建预测（旧版 _hidden_paused 生命周期守卫）
    if (m_mode == Mode::Move && m_movePlan.active && m_movePlan.framesPerLoop > 0) {
        const int loopsDone =
            qMax(0, (m_movePlan.framesPlayed - 1) / m_movePlan.framesPerLoop);
        if (m_movePlan.loops - loopsDone > 1)
            return;  // 多圈移动非末圈不预测：避免逐圈重掷
    }
    const media::ClipInfo info = m_player->clipInfo();
    const int frames = m_player->frameCount() > 0 ? m_player->frameCount() : info.frameCount;
    const int n = m_player->lastFrameIndex();
    const int divisor = m_lowFpsActive ? 2 : 1;  // 闲置降帧拉长墙钟（旧版 decode_throttle）
    m_predictivePrewarm->onFrame(m_lastAnim, n, frames, info.fps, divisor,
                                 m_predictPrewarmLeadMs / 1000.0, m_lastAnim);
}

void PetWindow::scheduleIdleRoll(int durationMs) {
    m_idleTimer->stop();
    if (durationMs <= 0 || !isVisible() || m_dragging || m_mode != Mode::Idle)
        return;
    m_idleTimer->start(qMax(200, durationMs));
}

void PetWindow::rescheduleIdleRollFromCurrent() {
    const double duration = m_player->clipInfo().durationSeconds;
    if (duration > 0.0)
        scheduleIdleRoll(static_cast<int>(duration * 1000.0 + 0.5));
    else
        m_idleTimer->stop();
}

CharacterClip PetWindow::pickIdleClip() const {
    const QList<CharacterClip> idles = m_library.idleClips();
    if (idles.isEmpty())
        return m_library.idleClip();
    if (idles.size() == 1)
        return idles.first();
    QString exclude;
    for (const CharacterClip &clip : idles) {
        if (clip.path == m_currentClipPath) {
            exclude = clip.name;
            break;
        }
    }
    return pickClip(idles, exclude);
}

void PetWindow::playIdle() {
    const CharacterClip chosen = pickIdleClip();
    const QString idlePath = chosen.path;
    if (idlePath.isEmpty())
        return;
    if (m_mode == Mode::Idle && m_currentClipPath == idlePath && m_player->isPlaying()) {
        rescheduleIdleRollFromCurrent();  // 同一待机素材续播：不重启，只重开掷骰计时
        return;
    }
    if (!playClip(idlePath, true, Mode::Idle)) {
        qWarning() << "待机动画无法播放，保留当前画面";
        return;
    }
    m_lastAnim = chosen.name;
    rescheduleIdleRollFromCurrent();
}

void PetWindow::onIdleRollTimeout() {
    if (m_mode != Mode::Idle || !isVisible() || m_dragging)
        return;
    if (m_edgeProbe.active()) {
        // 边缘探头会话期间不掷骰（旧版行为门禁：等点击拉直或拖走）。
        scheduleIdleRoll(1000);
        return;
    }
    // R37：FFmpeg 解码器定期回收只在动作圈边界做（清缓存并停当前解码器，
    // 后续 rollNextAction / playIdle 自然重开 fresh decoder）。
    if (m_ffmpegRecycleMinutes > 0
        && (nowSeconds() - m_lastMediaRecycleSec) >= m_ffmpegRecycleMinutes * 60.0) {
        m_lastMediaRecycleSec = nowSeconds();
        mediacache::clear();
        m_player->stop();
    }
    if (m_gapStartedAt >= 0.0) {
        // 动画间隔到点：退出氛围步，恢复常规待机掷骰链。
        m_gapStartedAt = -1.0;
        playIdle();
        return;
    }
    rollNextAction();
}

CharacterClip PetWindow::pickClip(const QList<CharacterClip> &clips,
                                  const QString &excludeName) const {
    if (clips.isEmpty())
        return CharacterClip();
    int index = QRandomGenerator::global()->bounded(static_cast<int>(clips.size()));
    if (clips.size() > 1 && clips.at(index).name == excludeName)
        index = (index + 1) % static_cast<int>(clips.size());
    return clips.at(index);
}

QString PetWindow::pickPoolName(const QList<CharacterClip> &clips,
                                     const QString &exclude) const {
    QStringList names;
    names.reserve(clips.size());
    for (const CharacterClip &clip : clips)
        names.append(clip.name);
    return predictive::pickFromPool(names, exclude);
}

QString PetWindow::rollNextCandidateName(const QString &exclude) const {
    predictive::Pools pools;
    for (const CharacterClip &clip : m_library.idleClips())
        pools.idles.append(clip.name);
    for (const CharacterClip &clip : m_library.turnClips())
        pools.turns.append(clip.name);
    for (const CharacterClip &clip : m_library.randomClips())
        pools.acts.append(clip.name);
    for (const CharacterClip &clip : m_library.moveClips())
        pools.moves.append(clip.name);
    return predictive::rollNext(pools, exclude);
}

bool PetWindow::playIdleByName(const QString &name) {
    for (const CharacterClip &clip : m_library.idleClips()) {
        if (clip.name != name)
            continue;
        if (m_mode == Mode::Idle && m_currentClipPath == clip.path && m_player->isPlaying()) {
            rescheduleIdleRollFromCurrent();
            return true;
        }
        if (!playClip(clip.path, /*loop=*/true, Mode::Idle))
            return false;
        m_lastAnim = clip.name;
        rescheduleIdleRollFromCurrent();
        return true;
    }
    return false;
}

bool PetWindow::playTurnByName(const QString &name) {
    for (const CharacterClip &clip : m_library.turnClips()) {
        if (clip.name != name)
            continue;
        if (!playClip(clip.path, /*loop=*/false, Mode::Turn))
            return false;
        m_lastAnim = clip.name;
        return true;
    }
    return false;
}

bool PetWindow::playActionByName(const QString &name) {
    for (const CharacterClip &clip : m_library.randomClips()) {
        if (clip.name != name)
            continue;
        if (!playClip(clip.path, /*loop=*/false, Mode::Action))
            return false;
        m_lastAnim = clip.name;
        return true;
    }
    return false;
}

void PetWindow::playRollCandidate(const QString &name) {
    if (name.isEmpty()) {
        playIdle();
        return;
    }
    const auto inPool = [&name](const QList<CharacterClip> &clips) {
        for (const CharacterClip &clip : clips) {
            if (clip.name == name)
                return true;
        }
        return false;
    };
    const QList<CharacterClip> &idles = m_library.idleClips();
    const QList<CharacterClip> &turns = m_library.turnClips();
    const QList<CharacterClip> &moves = m_library.moveClips();
    const QList<CharacterClip> &acts = m_library.randomClips();

    // 移动：no_move 或建立位移失败（空间不足/物理中/探头）回退动作池（旧版 _play_roll）。
    if (inPool(moves)) {
        if (!m_cfg.noMove && beginMove(name))
            return;
        const QString fallback = pickPoolName(acts, m_lastAnim);
        if (!fallback.isEmpty() && playActionByName(fallback))
            return;
        playIdle();
        return;
    }

    QString want;
    if (inPool(idles) || inPool(turns)) {
        double cx = 0.0;
        double left = 0.0;
        double right = 0.0;
        if (moveSpace(&cx, &left, &right, nullptr, nullptr))
            want = movement::inwardFacing(cx, left, right);
    }
    if (inPool(idles)) {
        // 朝外掷中待机 → 换成一次转向（边缘探头冻结朝向时不换）。
        if (!m_edgeProbe.active() && !m_probeWindowActive && !want.isEmpty()
            && want != m_facing && !turns.isEmpty() && beginTurn())
            return;
        if (playIdleByName(name))
            return;
        playIdle();
        return;
    }
    if (inPool(turns)) {
        // 无需纠正朝向（中线滞回带内或已朝内）掷中转向 → 降级为待机。
        if (!idles.isEmpty() && (want.isEmpty() || want == m_facing)) {
            const QString idleName = pickPoolName(idles, m_lastAnim);
            if (!idleName.isEmpty() && playIdleByName(idleName))
                return;
            playIdle();
            return;
        }
        if (playTurnByName(name))
            return;
        playIdle();
        return;
    }
    if (playActionByName(name))
        return;
    playIdle();
}

void PetWindow::rollNextAction() {
    if (m_library.randomClips().isEmpty()) {
        // 没有随机动作素材：待机链退化（只继续待机）。
        playIdle();
        return;
    }
    // 旧版 _pick_next：先尝试消费同代次同上下文的预测，不符即弃、现场掷骰。
    QString predicted;
    if (m_predictivePrewarm) {
        predicted = m_predictivePrewarm->consume(m_lastAnim, m_lastAnim,
                                                  m_gapStartedAt >= 0.0,
                                                  prewarmMoveNames());
    }
    if (!predicted.isEmpty()) {
        playRollCandidate(predicted);
        return;
    }
    const QString name = rollNextCandidateName(m_lastAnim);
    if (!name.isEmpty())
        playRollCandidate(name);
    else
        playIdle();
}

bool PetWindow::beginTurn() {
    if (m_library.turnClips().isEmpty() || m_dragging || m_mode == Mode::Drag ||
        m_mode == Mode::Thrown)
        return false;
    const CharacterClip clip = pickClip(m_library.turnClips(), m_lastAnim);
    if (!playClip(clip.path, false, Mode::Turn))
        return false;
    m_lastAnim = clip.name;
    return true;
}

bool PetWindow::beginRandomAction() {
    if (m_library.randomClips().isEmpty() || m_dragging || m_mode == Mode::Drag ||
        m_mode == Mode::Thrown)
        return false;
    const CharacterClip clip = pickClip(m_library.randomClips(), m_lastAnim);
    if (!playClip(clip.path, false, Mode::Action))
        return false;
    m_lastAnim = clip.name;
    return true;
}

bool PetWindow::playAnimationByName(const QString &name) {
    if (name.isEmpty())
        return false;
    if (m_dragging || m_mode == Mode::Drag || m_mode == Mode::Thrown)
        return false;
    if (m_edgeProbe.active() || m_probeWindowActive) {
        m_edgeProbe.reset();
        applyProbePose();
    }
    m_movePlan.active = false;
    m_idleTimer->stop();
    // 手动切换动画即打断进行中的点击回应：清掉点击门禁（点击回应分支下面重设）。
    m_clickReactionActive = false;
    m_clickBubbleActive = false;

    // 待机（多素材池）：任一带 manifest 名的待机片段都按待机循环处理。
    for (const CharacterClip &idle : m_library.idleClips()) {
        if (idle.name != name)
            continue;
        if (m_mode != Mode::Idle || m_currentClipPath != idle.path ||
            !m_player->isPlaying()) {
            if (!playClip(idle.path, /*loop=*/true, Mode::Idle))
                return false;
        }
        m_lastAnim = name;
        rescheduleIdleRollFromCurrent();
        return true;
    }
    // 转向：播完才翻朝向（走既有 onClipFinished 收口）。
    for (const CharacterClip &clip : m_library.turnClips()) {
        if (clip.name != name)
            continue;
        if (!playClip(clip.path, /*loop=*/false, Mode::Turn))
            return false;
        m_lastAnim = name;
        return true;
    }
    // 点击回应：置点击门禁（与点击互动同口径）。
    for (const CharacterClip &clip : m_library.clickClips()) {
        if (clip.name != name)
            continue;
        m_clickReactionActive = true;
        m_clickBubbleActive = false;
        if (!playClip(clip.path, /*loop=*/false, Mode::Click)) {
            m_clickReactionActive = false;
            return false;
        }
        m_lastAnim = name;
        return true;
    }
    // 随机动作。
    for (const CharacterClip &clip : m_library.randomClips()) {
        if (clip.name != name)
            continue;
        if (!playClip(clip.path, /*loop=*/false, Mode::Action))
            return false;
        m_lastAnim = name;
        return true;
    }
    // 移动：走既有 beginMove（空间/朝向/步幅量化都在里面）。
    for (const CharacterClip &clip : m_library.moveClips()) {
        if (clip.name == name)
            return beginMove(name);
    }
    return false;
}

bool PetWindow::playFestivalAnimation(const QString &festivalName, bool birthday) {
    if (festivalName.trimmed().isEmpty() || m_library.randomClips().isEmpty())
        return false;
    const QString matched = matchFestivalClip(clipNames(m_library.randomClips()),
                                             festivalName, birthday);
    if (matched.isEmpty())
        return false;
    return playAnimationByName(matched);
}

bool PetWindow::playEatingAnimation() {
    const QList<CharacterClip> &acts = m_library.randomClips();
    if (acts.isEmpty() || m_dragging || m_mode == Mode::Drag || m_mode == Mode::Thrown)
        return false;
    QStringList names;
    for (const CharacterClip &clip : acts)
        names.append(clip.name);
    const QString picked = feeding::pickEatingAnimation(names);
    for (const CharacterClip &clip : acts) {
        if (clip.name == picked)
            return playClip(clip.path, false, Mode::Action);
    }
    return false;
}

bool PetWindow::moveSpace(double *cx, double *left, double *right, QRect *availOut,
                          QRect *bodyLocalOut) const {
    const QRect avail = playBounds();
    if (avail.isEmpty())
        return false;

    const QRect bodyLocal = bodyLocalRect();
    if (bodyLocal.width() <= 0 || bodyLocal.height() <= 0)
        return false;

    const movement::Reach reach = movement::bodyReach(
        avail.left(), avail.right(), framePos().x() + bodyLocal.x(), bodyLocal.width());
    if (cx != nullptr)
        *cx = reach.cx;
    if (left != nullptr)
        *left = reach.leftBound;
    if (right != nullptr)
        *right = reach.rightBound;
    if (availOut != nullptr)
        *availOut = avail;
    if (bodyLocalOut != nullptr)
        *bodyLocalOut = bodyLocal;
    return true;
}

void PetWindow::cancelMovePlan() {
    m_movePlan.active = false;
}

bool PetWindow::beginMove(const QString &clipName) {
    if (m_mode == Mode::Drag || m_mode == Mode::Thrown || m_dragging)
        return false;
    if (m_edgeProbe.active())
        return false;  // 探头会话期间不允许位移（旧 cancel_move 口径）
    if (m_library.moveClips().isEmpty())
        return false;

    double cx = 0.0;
    double left = 0.0;
    double right = 0.0;
    QRect avail;
    QRect bodyLocal;
    if (!moveSpace(&cx, &left, &right, &avail, &bodyLocal))
        return false;

    const int dir = movement::chooseMoveDirection(cx, left, right);
    if (dir == 0)
        return false;
    const double room = dir < 0 ? (cx - left) : (right - cx);
    if (room < movement::kMinDistancePx)
        return false;

    CharacterClip clip;
    if (!clipName.isEmpty()) {
        for (const CharacterClip &c : m_library.moveClips()) {
            if (c.name == clipName) {
                clip = c;
                break;
            }
        }
        if (clip.path.isEmpty())
            return false;
    } else {
        clip = pickClip(m_library.moveClips(), QString());
    }

    // 元信息探测（只开容器，毫秒级）；duration 未就绪（<=0）本轮放弃移动。
    media::ClipInfo info;
    QString probeError;
    if (!ClipPlayer::probe(clip.playbackPath(), &info, nullptr, &probeError)) {
        qWarning().noquote() << "移动素材探测失败：" << probeError;
        return false;
    }
    const double loopDuration = info.durationSeconds;
    if (loopDuration <= 0.0)
        return false;

    const double stride = m_library.moveStride(clip.name) * m_scale;
    const int maxDistance =
        qMax(static_cast<int>(movement::kMinDistancePx),
             static_cast<int>(qMin(movement::kMaxDistancePx, room)));
    const int wantedDistance =
        QRandomGenerator::global()->bounded(static_cast<int>(movement::kMinDistancePx),
                                            maxDistance + 1);
    const movement::QuantizedMove quantized =
        movement::quantizeMove(wantedDistance, stride, room, loopDuration);

    const double startBodyTopY = framePos().y() + bodyLocal.y();
    const double targetBodyTopY =
        movement::wanderTargetY(startBodyTopY, avail.top(), avail.bottom(), bodyLocal.height());
    const double targetCx = cx + dir * quantized.distance;
    const QPointF targetPos(qRound(targetCx - bodyLocal.width() / 2.0) - bodyLocal.x(),
                            qRound(targetBodyTopY) - bodyLocal.y());

    if (!playClip(clip.path, /*loop=*/true, Mode::Move))
        return false;
    m_lastAnim = clip.name;

    const QString newFacing = dir > 0 ? QStringLiteral("right") : QStringLiteral("left");
    if (newFacing != m_facing) {
        m_facing = newFacing;
        update();
        emit facingChanged(m_facing);
    }

    const int framesPerLoop =
        qMax(1, static_cast<int>(qRound(info.durationSeconds * info.fps)));
    m_movePlan = MovePlan();
    m_movePlan.active = true;
    m_movePlan.startPos = QPointF(framePos());
    m_movePlan.targetPos = targetPos;
    m_movePlan.loops = quantized.loops;
    m_movePlan.framesPerLoop = framesPerLoop;
    m_movePlan.totalFrames = qMax(1, framesPerLoop * quantized.loops);
    m_movePlan.curve = m_library.moveCurve(clip.name);
    m_movePlan.framesPlayed = 0;
    qInfo().noquote() << QStringLiteral("开始走动：%1 方向=%2 圈数=%3 位移=%4px 目标=%5,%6")
                             .arg(clip.name, dir < 0 ? QStringLiteral("左") : QStringLiteral("右"))
                             .arg(quantized.loops)
                             .arg(qRound(quantized.distance))
                             .arg(qRound(targetPos.x()))
                             .arg(qRound(targetPos.y()));
    return true;
}

void PetWindow::finishMove() {
    if (!m_movePlan.active)
        return;
    m_movePlan.active = false;
    applyVirtualFramePos(m_movePlan.targetPos);
    m_suggestedPos = framePos();
    emit positionCommitted(framePos());
    qInfo().noquote() << QStringLiteral("走动到位：%1,%2").arg(framePos().x()).arg(framePos().y());
    playIdle();
}

void PetWindow::onClipFrame(const QImage &frame) {
    GuiActivityScope activity("onClipFrame");
    const bool perfOn = perfstats::enabled();
    const double perfStart = perfOn ? perfstats::clock() : 0.0;
    if (perfOn)
        perfstats::note(QStringLiteral("rebuild.calls"));
    if (m_mode == Mode::Move && m_movePlan.active) {
        ++m_movePlan.framesPlayed;
        const double progress = movement::moveProgressAtFrames(
            m_movePlan.curve, m_movePlan.framesPerLoop, m_movePlan.loops,
            static_cast<double>(m_movePlan.framesPlayed));
        const QPointF p =
            m_movePlan.startPos + (m_movePlan.targetPos - m_movePlan.startPos) * progress;
        applyVirtualFramePos(p);
        if (m_movePlan.framesPlayed >= m_movePlan.totalFrames)
            finishMove();
    }
    // 帧驱动预测预热（R60，旧版 _predict_prewarm）：剩余墙钟 ≤ lead 时提前掷骰。
    predictPrewarmOnFrame();
    m_frame = frame;
    m_visibleBoundsValid = false;
    // 闲置省电降帧（M4-T49）：隔帧呈现（24fps→12fps），但 Move 位置推进与帧计数
    // 照常每帧走，避免降帧改变走动距离/时长；任何交互立即恢复全帧率。
    if (m_lowFpsActive) {
        m_lowFpsSkipNext = !m_lowFpsSkipNext;
        if (!m_lowFpsSkipNext) {
            if (perfOn) {
                perfstats::note(QStringLiteral("rebuild.skip"));
                perfstats::time(QStringLiteral("rebuild.total"),
                                perfstats::clock() - perfStart);
            }
            return;
        }
    } else {
        m_lowFpsSkipNext = false;
    }
    update();
    if (perfOn)
        perfstats::time(QStringLiteral("rebuild.total"), perfstats::clock() - perfStart);
}

void PetWindow::onClipFinished() {
    if (m_mode == Mode::Thrown) {
        // 飞行途中动作播完（旧版 _on_anim_ended throw 分支）：高速固定切悬空
        // 动画循环；低速段先尝试切到已热目标，全冷则续播当前 clip。
        const double speed = std::hypot(m_throwVx, m_throwVy);
        if (speed < kThrowSlowAnimSpeed && tryThrowLowSpeedSwitch())
            return;
        QString flightPath;
        if (!m_library.dragClip().path.isEmpty())
            flightPath = m_library.dragClip().path;
        else if (!m_library.idleClips().isEmpty())
            flightPath = m_library.idleClips().first().path;
        if (!flightPath.isEmpty() && flightPath != m_currentClipPath
            && playClip(flightPath, /*loop=*/true, Mode::Thrown))
            return;
        if (!m_currentClipPath.isEmpty())
            playClip(m_currentClipPath, /*loop=*/true, Mode::Thrown);
        return;
    }
    // 动画间隔氛围步播完（M4-T49）：间隔未到就续播下一段氛围步，到点回待机掷骰链。
    if (m_gapStartedAt >= 0.0 && m_mode == Mode::Idle) {
        if ((nowSeconds() - m_gapStartedAt) < m_animationGapSeconds && playGapStep())
            return;
        m_gapStartedAt = -1.0;
        playIdle();
        return;
    }
    if (m_mode == Mode::Click) {
        m_mode = Mode::Idle;
        if (m_animationGapSeconds > 0.0)
            startAnimationGap();
        else
            playIdle();
        if (!m_clickBubbleActive || m_bubble == nullptr || !m_bubble->isVisible())
            m_clickReactionActive = false;
        return;
    }
    if (m_mode == Mode::Drag) {
        // 拖拽动画正常是循环的；万一被当成一次性播完，松开时再回待机。
        m_mode = Mode::Idle;
        if (!m_dragging)
            playIdle();
        return;
    }
    if (m_mode == Mode::Turn) {
        // 转向播完才翻朝向（画面已转向，此刻翻无跳变）。
        m_facing = m_facing == QLatin1String("left") ? QStringLiteral("right")
                                                      : QStringLiteral("left");
        update();
        emit facingChanged(m_facing);
        if (m_animationGapSeconds > 0.0)
            startAnimationGap();
        else
            playIdle();
        return;
    }
    if (m_mode == Mode::Action) {
        // Agent 联动动作链（M4-T75）：一次性联动动作播完后，仍在忙则轮换下一个；
        // 全员空闲或收到回待机请求则立即回待机（不打断当前一次性动作）。
        if (!m_linkAnimCurrent.isEmpty()) {
            m_linkAnimCurrent.clear();
            if (m_pendingLinkIdle || !m_linkBusy) {
                m_pendingLinkIdle = false;
                playIdle();
            } else {
                m_linkSeq = 0;
                const QString next = m_pendingLinkAnim.isEmpty() ? pickLinkAnim()
                                                                  : m_pendingLinkAnim;
                requestLinkAnim(next);
            }
            return;
        }
        if (m_animationGapSeconds > 0.0)
            startAnimationGap();
        else
            playIdle();
        return;
    }
    if (m_mode == Mode::Move) {
        // 循环素材正常不会 finished；万一一次性播完也收口到目标。
        if (m_movePlan.active) {
            finishMove();
        } else if (m_animationGapSeconds > 0.0) {
            startAnimationGap();
        } else {
            playIdle();
        }
    }
}

void PetWindow::onClipFailed(const QString &error) {
    qWarning().noquote() << "动画解码失败：" << error;
    emit animationError(error);
    m_movePlan.active = false;
    if (m_mode == Mode::Click) {
        m_mode = Mode::Idle;
        m_clickReactionActive = false;
        playIdle();
    } else if (m_mode == Mode::Drag) {
        m_mode = Mode::Idle;
        if (!m_dragging)
            playIdle();
    } else if (m_mode == Mode::Turn || m_mode == Mode::Action || m_mode == Mode::Move) {
        m_mode = Mode::Idle;
        playIdle();
    }
}

SpeechBubble *PetWindow::ensureBubble() {
    if (m_bubble == nullptr) {
        m_bubble = new SpeechBubble(nullptr);
        connect(m_bubble, &SpeechBubble::hidden, this, &PetWindow::onBubbleHidden);
        connect(m_bubble, &SpeechBubble::buttonClicked, this,
                &PetWindow::alertButtonClicked);
        // 点普通气泡 → 快捷对话（M4-T25，旧版 _on_speech_bubble_clicked）。
        connect(m_bubble, &SpeechBubble::clicked, this, &PetWindow::quickChatRequested);
        if (m_streamCaptureMode)
            m_bubble->setCaptureCompat(true, this);  // 捕获模式开着时才建出来的气泡
    }
    m_bubble->setTextScalePercent(m_cfg.bubbleTextScale);
    m_bubble->setStyleId(m_cfg.selfTalkBubbleStyle);
    // 锚点矩形 = 当前帧角色可见轮廓（旧版 bubble_anchor_rect 口径，贴紧角色而非整张画布）。
    m_bubble->setAnchorRect(visibleContentRect());
    return m_bubble;
}

SpeechBubble *PetWindow::bubble() {
    return ensureBubble();
}

bool PetWindow::showBubbleNotice(const QString &text, bool hold, int durationMs,
                                 bool sticky, const QString &subtitle, const QString &accent) {
    // 桌宠已关闭/挂起时不弹孤儿气泡（M4-T72）；设置页打开期间暂停普通气泡（M4-T77）；
    // 抛掷飞行期所有气泡入口统一禁弹（旧版 `_bubble_blocked`，不占 `m_bubbleSuppressed`）。
    if (m_suspended || m_bubbleSuppressed || inFlight())
        return false;
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty())
        return false;
    SpeechBubble *speech = ensureBubble();
    const int ms = durationMs > 0 ? durationMs
                                  : qRound(m_cfg.selfTalkDurationSeconds * 1000.0);
    // sticky（常驻提醒）强制单页；hold 只是暂停倒计时，长文照旧分页翻着看
    // （M4-T80；旧版语音绑定气泡 = 普通分页气泡 + begin_click_interaction）。
    speech->showText(trimmed, bubbleAnchorGlobal(), ms, sticky, subtitle, accent);
    if (hold)
        speech->holdAutoHide();
    // 重要气泡占用时长（4.4.195，旧版 show_bubble → hold_bubble(duration_ms/1000+2)）：
    // 非 sticky 普通气泡显示后，自言自语在占用期内让路，避免刚冒出的提醒被顶掉。
    if (!sticky)
        m_bubbleBusyUntil = qMax(m_bubbleBusyUntil, nowSeconds() + ms / 1000.0 + 2.0);
    return true;
}

void PetWindow::setBubbleSuppressed(bool suppressed) {
    m_bubbleSuppressed = suppressed;
    if (suppressed && m_bubble != nullptr && m_bubble->isVisible())
        m_bubble->hideQuietly();  // M4-T94：静默让位，别把提醒队列当前项当用户关闭丢掉
}

void PetWindow::releaseBubbleHold() {
    if (m_bubble != nullptr && m_bubble->isHoldingAutoHide())
        m_bubble->releaseAutoHide();
}

bool PetWindow::selfTalkScheduled() const {
    return m_selfTalkTimer != nullptr && m_selfTalkTimer->isActive();
}

void PetWindow::dismissBubble() {
    if (m_bubble != nullptr)
        m_bubble->dismiss();
}

bool PetWindow::dragMoveCoalescing() const {
    return m_dragMovePendingValid && m_dragMoveCoalesceTimer != nullptr
           && m_dragMoveCoalesceTimer->isActive();
}

void PetWindow::scheduleDragMove(const QPoint &target) {
    // 普通拖拽合帧（旧版 `_schedule_drag_move`）：只记最新目标，8ms PreciseTimer
    // 到点消费，丢弃中间的过期位置。物理拖拽走 16ms m_physicsTimer，不参与。
    m_dragMovePending = target;
    m_dragMovePendingValid = true;
    if (!m_dragMoveCoalesceTimer->isActive())
        m_dragMoveCoalesceTimer->start();
}

void PetWindow::consumeDragMove() {
    if (!m_dragMovePendingValid) {
        m_dragMoveCoalesceTimer->stop();
        return;
    }
    const QPoint target = m_dragMovePending;
    m_dragMovePendingValid = false;
    applyVirtualFramePos(QPointF(target));
    if (perfstats::enabled())
        perfstats::note(QStringLiteral("drag.move_applied"));
}

void PetWindow::flushDragMove() {
    m_dragMoveCoalesceTimer->stop();
    if (m_dragMovePendingValid)
        consumeDragMove();
}

void PetWindow::clearDragMove() {
    m_dragMoveCoalesceTimer->stop();
    m_dragMovePendingValid = false;
}

void PetWindow::schedulePositionSync() {
    // moveEvent 同帧合并（旧版 `_schedule_position_sync`）：同一 GUI 帧内多次
    // moveEvent 只排一次 0ms 去抖；拖拽起手 / 松手由 syncPositionNow 立即同步。
    if (m_positionSyncPending)
        return;
    m_positionSyncPending = true;
    m_positionSyncTimer->start();
}

void PetWindow::syncPositionNow() {
    m_positionSyncPending = false;
    m_positionSyncTimer->stop();
    if (m_bubble != nullptr && m_bubble->isVisible())
        m_bubble->moveAnchor(bubbleAnchorGlobal(), false);
    emit moved(framePos());
}

QPoint PetWindow::bubbleAnchorGlobal() const {
    const int headTop = m_library.headBox().isValid() ? m_library.headBox().top() : kHeadTopY;
    const int localY = qRound(headTop * m_scale);
    const int bh = displayHeight();
    // 锚点按帧坐标换算：帧原点 + 头顶位置（探头时帧居中；头顶余量时帧贴底——
    // 锚点是角色头顶，不是带余量的窗口上沿）。
    const QPoint origin = frameOriginLocal();
    const int fy = origin.y() + qBound(0, localY, bh - 1);
    return mapToGlobal(QPoint(qRound(width() / 2.0), qBound(0, fy, height() - 1)));
}

void PetWindow::setAlertButtons(const QStringList &labels) {
    ensureBubble()->setButtons(labels);
}

void PetWindow::setAlertActive(bool active) {
    m_alertActive = active;
}

bool PetWindow::isBubbleHeld() const {
    return m_bubble != nullptr && m_bubble->isHoldingAutoHide();
}

bool PetWindow::clickInteractionLocked() const {
    // 锁跟着气泡内容走：气泡还在、还是这条文本、仍处于暂停态才算数。
    return !m_clickLockText.isEmpty() && m_bubble != nullptr && m_bubble->isVisible()
           && m_bubble->isHoldingAutoHide() && m_bubble->text() == m_clickLockText;
}

void PetWindow::beginClickSelfTalkSpeech(const QString &text) {
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty())
        return;
    m_clickSpeechPending = true;
    m_clickSpeechText = trimmed;
    // 语音还在生成/朗读期间暂停气泡自动隐藏：固定兜底时长可能先到期
    // （旧版 begin_click_interaction(speech_pending=True) → _hold_bubble_auto_hide）。
    if (m_bubble != nullptr && m_bubble->isVisible() && m_bubble->text() == trimmed)
        m_bubble->holdAutoHide();
    if (m_clickSpeechTimer != nullptr)
        m_clickSpeechTimer->start();
}

void PetWindow::endClickSelfTalkSpeech(const QString &text) {
    if (!m_clickSpeechPending)
        return;
    if (!text.isEmpty() && m_clickSpeechText != text.trimmed())
        return;
    const QString held = m_clickSpeechText;
    m_clickSpeechPending = false;
    m_clickSpeechText.clear();
    if (m_clickSpeechTimer != nullptr)
        m_clickSpeechTimer->stop();
    // 只恢复自己为这条点击台词暂停的气泡（被新内容顶掉时别动别人的暂停态）。
    if (m_bubble != nullptr && m_bubble->isVisible() && m_bubble->text() == held
        && m_bubble->isHoldingAutoHide())
        m_bubble->releaseAutoHide();
}

void PetWindow::onBubbleHidden() {
    emit bubbleHidden();
    m_clickBubbleActive = false;
    if (m_mode != Mode::Click && m_mode != Mode::Drag)
        m_clickReactionActive = false;
}

void PetWindow::scheduleSelfTalk(bool afterDisplay) {
    if (m_selfTalkTimer == nullptr)
        return;
    m_selfTalkTimer->stop();
    if (!m_cfg.selfTalkEnabled || m_cfg.selfTalkTexts.isEmpty())
        return;
    const double lo = qMax(5.0, m_cfg.selfTalkMinInterval);
    const double hi = qMax(lo, m_cfg.selfTalkMaxInterval);
    double delay = lo + QRandomGenerator::global()->generateDouble() * (hi - lo);
    if (afterDisplay)
        delay += m_cfg.selfTalkDurationSeconds;
    m_selfTalkTimer->start(qMax(1000, static_cast<int>(qRound(delay * 1000.0))));
}

// ---- 气泡配图（M4-T11R，旧 pick_self_talk_choice / self_talk_image_* 口径）----

void PetWindow::refreshSelfTalkImages() {
    // R80：配图按文件夹分类分流——dafeiyu 系 → dafeiyu，xiaoke 系 → xiaoke，
    // 未指定 → other；General 为所有角色共用池。显式自定义非默认目录仍尊重。
    const QStringList dirs =
        funentry::characterImageDirs(m_cfg.selfTalkImageDir, m_assetsDir, m_cfg.character);
    const QString key = dirs.join(QLatin1Char('\n'));
    if (key == m_selfTalkImageDirCache)
        return;
    m_selfTalkImageDirCache = key;
    m_selfTalkImages.clear();
    for (const QString &dir : dirs) {
        const QFileInfoList entries = QDir(dir).entryInfoList(
            {QStringLiteral("*.png"), QStringLiteral("*.jpg"), QStringLiteral("*.jpeg"),
             QStringLiteral("*.webp"), QStringLiteral("*.gif"), QStringLiteral("*.bmp")},
            QDir::Files, QDir::Name | QDir::LocaleAware);
        for (const QFileInfo &entry : entries) {
            const QString path = entry.absoluteFilePath();
            if (!m_selfTalkImages.contains(path))
                m_selfTalkImages.append(path);
        }
    }
}

bool PetWindow::maybeShowSelfTalkImage(int durationMs) {
    const int chance = qBound(0, m_cfg.selfTalkImageChance, 100);
    if (chance <= 0)
        return false;
    if (QRandomGenerator::global()->bounded(100) >= chance)
        return false;
    refreshSelfTalkImages();
    if (m_selfTalkImages.isEmpty())
        return false;
    const QString path = m_selfTalkImages.at(
        QRandomGenerator::global()->bounded(static_cast<int>(m_selfTalkImages.size())));
    const QPixmap image(path);
    if (image.isNull())
        return false;
    ensureBubble()->showImage(image, bubbleAnchorGlobal(), durationMs,
                              m_cfg.selfTalkImageScale);
    return true;
}

void PetWindow::onSelfTalkTimeout() {
    bool displayed = false;
    // 重要气泡占用期内（4.4.195，旧版 _bubble_busy_until）自言自语跳过、重新排队。
    const bool blocked = m_dragging || m_mode == Mode::Click || m_mode == Mode::Drag ||
                         m_mode == Mode::Thrown || m_clickReactionActive ||
                         m_clickSpeechPending || m_bubbleSuppressed ||
                         clickInteractionLocked() || nowSeconds() < m_bubbleBusyUntil ||
                         m_alertActive;  // 审批/提问等提醒挂着时自言自语不覆盖（旧版 _sticky_bubble_active/_alert_current）
    if (m_cfg.selfTalkEnabled && isVisible() && !blocked) {
        const int durationMs = qRound(m_cfg.selfTalkDurationSeconds * 1000.0);
        // 掷骰配图（二选一）：出图就不出文本（旧 pick_self_talk_choice 口径）。
        if (maybeShowSelfTalkImage(durationMs)) {
            displayed = true;
        } else if (!m_cfg.selfTalkTexts.isEmpty()) {
            const QString text = m_cfg.selfTalkTexts.at(
                QRandomGenerator::global()->bounded(static_cast<int>(m_cfg.selfTalkTexts.size())));
            SpeechBubble *speech = ensureBubble();
            speech->showText(text, bubbleAnchorGlobal(), durationMs);
            displayed = true;
            emit selfTalkShown(text);
            qInfo().noquote() << "自动自言自语：" << text;
        }
    }
    scheduleSelfTalk(displayed);
}

bool PetWindow::triggerClickReaction() {
    if (m_clickReactionActive || m_clickSpeechPending || m_mode == Mode::Thrown)
        return false;
    if (clickInteractionLocked())
        return false;  // 语音绑定气泡期间不产生新互动（旧版 begin_click_interaction）
    if (m_library.clickClips().isEmpty())
        return false;

    m_movePlan.active = false;
    m_idleTimer->stop();

    const QList<CharacterClip> &clips = m_library.clickClips();
    int index = QRandomGenerator::global()->bounded(static_cast<int>(clips.size()));
    if (clips.size() > 1 && index == m_lastClickIndex)
        index = (index + 1) % static_cast<int>(clips.size());
    m_lastClickIndex = index;
    const CharacterClip clip = clips.at(index);

    m_clickReactionActive = true;
    m_clickBubbleActive = false;
    // 点击 Q 弹（R55，旧版 `_start_squash`）：先起挤压再切点击动画。
    startSquash();
    const bool clipStarted = playClip(clip.path, false, Mode::Click);
    if (clipStarted) {
        m_lastAnim = clip.name;
        emit clickReactionStarted(clip.name);
    }

    if (m_cfg.clickSoundEnabled) {
        const int volume = m_audioDuck ? m_cfg.clickSoundVolume * 30 / 100 : m_cfg.clickSoundVolume;
        QString usedSoundPath;
        if (!clicksound::playPair(m_cfg.clickSoundPack, m_assetsDir, m_userDataDir, volume,
                                  &usedSoundPath))
            qWarning().noquote() << "点击音效播放失败：" << usedSoundPath;
    }

    bool bubbleShown = false;
    if (m_cfg.clickShowSelfTalk) {
        const int durationMs = qRound(m_cfg.selfTalkDurationSeconds * 1000.0);
        // 点击回应同一条配图链路（旧版两条链路共读 chance/dir/scale）。
        if (maybeShowSelfTalkImage(durationMs)) {
            m_clickBubbleActive = true;
            bubbleShown = true;
        } else {
            // M4-T33：优先当前点击动画绑定的台词，未绑定再回退全局随机自言自语。
            const QString text = clicktalk::pickText(
                m_cfg.characterProfiles, m_cfg.character,
                clipStarted ? clip.name : QString(), m_cfg.selfTalkTexts);
            if (!text.isEmpty()) {
                SpeechBubble *speech = ensureBubble();
                m_clickBubbleActive = true;
                speech->showText(text, bubbleAnchorGlobal(), durationMs);
                bubbleShown = true;
                // 点击台词朗读（M4-T11R3 → 4.4.195）：点击专用信号，控制器据此朗读并
                // 开启点击语音门禁（自动自言自语仍走 selfTalkShown）。
                emit clickSelfTalkShown(text);
            }
        }
    }

    if (!clipStarted && !bubbleShown) {
        m_clickReactionActive = false;
        m_mode = Mode::Idle;
        return false;
    }
    return true;
}

void PetWindow::interruptAutoBehavior() {
    m_movePlan.active = false;
    m_idleTimer->stop();
    if (m_mode == Mode::Thrown) {
        m_physicsTimer->stop();
        m_mode = Mode::Idle;
        emit flightChanged(false);
    }
}

void PetWindow::updateModeForDrag() {
    if (m_mode == Mode::Drag)
        return;
    m_clickReactionActive = false;
    m_clickBubbleActive = false;
    m_movePlan.active = false;
    m_idleTimer->stop();
    if (!m_library.dragClip().path.isEmpty()) {
        if (!playClip(m_library.dragClip().path, true, Mode::Drag)) {
            m_mode = Mode::Idle;
            playIdle();
        }
        return;
    }
    playIdle();  // 没有拖拽素材：把正在播的动画换回待机
}

double PetWindow::nowSeconds() const {
    return static_cast<double>(m_clock.nsecsElapsed()) / 1e9;
}

void PetWindow::noteInteraction() {
    m_lastInteractionSec = nowSeconds();
    // 任何交互立即恢复全帧率，并打断动画间隔的氛围步（旧版 _cancel_animation_gap）。
    m_lowFpsActive = false;
    m_lowFpsSkipNext = false;
    m_gapStartedAt = -1.0;
}

void PetWindow::onLowFpsTick() {
    if (!m_idleLowFpsEnabled || !isVisible() || m_dragging) {
        m_lowFpsActive = false;
        m_lowFpsSkipNext = false;
        return;
    }
    const bool idle = (nowSeconds() - m_lastInteractionSec) >= m_idleLowFpsThreshold;
    m_lowFpsActive = idle;
    if (!idle)
        m_lowFpsSkipNext = false;
}

bool PetWindow::playGapStep() {
    // 氛围步池 = 待机 + 转向，滤掉与移动素材同名者（旧版 _gap_pool）。
    QList<CharacterClip> pool;
    QStringList moveNames;
    for (const CharacterClip &c : m_library.moveClips())
        moveNames.append(c.name);
    for (const CharacterClip &c : m_library.idleClips()) {
        if (!moveNames.contains(c.name))
            pool.append(c);
    }
    for (const CharacterClip &c : m_library.turnClips()) {
        if (!moveNames.contains(c.name))
            pool.append(c);
    }
    if (pool.isEmpty())
        return false;
    const CharacterClip step = pickClip(pool, m_lastAnim);
    if (!playClip(step.path, /*loop=*/false, Mode::Idle))
        return false;
    m_mode = Mode::Idle;
    m_lastAnim = step.name;
    // 间隔期间不掷骰：用 idleTimer 在间隔结束再收口（氛围步播完由 onClipFinished 续播）。
    scheduleIdleRoll(static_cast<int>(m_animationGapSeconds * 1000.0));
    return true;
}

void PetWindow::startAnimationGap() {
    if (m_animationGapSeconds <= 0.0 || m_dragging)
        return;
    m_gapStartedAt = nowSeconds();
    if (!playGapStep()) {
        m_gapStartedAt = -1.0;
        playIdle();
    }
}

void PetWindow::refreshThrowBounds(const QPointF &throwFramePos) {
    const QRect body = bodyLocalRect();
    const QList<QRect> screens = screenRects();
    QRect area;
    if (m_allowCrossScreen && screens.size() >= 2) {
        const QRect bodyRect(static_cast<int>(throwFramePos.x()) + body.x(),
                             static_cast<int>(throwFramePos.y()) + body.y(),
                             qMax(1, body.width()), qMax(1, body.height()));
        area = placement::throwAreaForBody(screens, bodyRect);
    } else if (!screens.isEmpty()) {
        area = screens.first();
    }
    if (area.isNull() || area.width() <= 0 || area.height() <= 0) {
        const QPoint virtualPos(qRound(throwFramePos.x()), qRound(throwFramePos.y()));
        area = QRect(virtualPos.x() - 2000, virtualPos.y() - 2000, width() + 4000,
                     height() + 4000);
    }
    // 抛掷边界 = 虚拟帧坐标下身体框贴到活动区四边（旧版 throw_bounds 口径）。
    m_throwBounds.left = area.left() - body.x();
    m_throwBounds.top = area.top() - body.y();
    m_throwBounds.right = qMax(m_throwBounds.left,
                               double(area.left() + area.width() - body.x() - body.width()));
    m_throwBounds.bottom = qMax(m_throwBounds.top,
                                double(area.top() + area.height() - body.y() - body.height()));
}

void PetWindow::startThrow(double vx, double vy) {
    if (m_edgeProbe.onThrow(nowSeconds()))
        applyProbePose();  // 抛掷取消探头并 arm 5s 重进倒计时（M4-T28）
    const QPoint virtualPos = framePos();
    refreshThrowBounds(QPointF(virtualPos));
    m_throwPx = virtualPos.x();
    m_throwPy = virtualPos.y();
    m_throwVx = vx;
    m_throwVy = vy;
    m_throwBounced = false;
    m_throwSlowSwitched = false;
    m_mode = Mode::Thrown;
    m_lastPhysicsNs = m_clock.nsecsElapsed();
    m_physicsTimer->start(kPhysicsTickMs);
    // 飞行边沿（旧版 `_on_sprite_flight_changed`）：静默收起当前气泡（不按用户
    // 关闭处理，提醒队列条目保留），并通知控制器停掉提醒倒计时；飞行期各气泡
    // 入口由 `inFlight()` 统一挡住，落地后由控制器补投。
    if (m_bubble != nullptr)
        m_bubble->hideQuietly();
    emit flightChanged(true);
    qInfo().noquote() << QStringLiteral("甩出：v=(%1,%2) px/s").arg(qRound(vx)).arg(qRound(vy));
}

// ---- 弹弓瞄准（M4-T10-4，移植自旧 Python `pet/sprite_slingshot.py` 交互协议）----

bool PetWindow::enterSlingshot(const QPoint &globalCursor) {
    // 弹弓开关（M4-T23，旧版 slingshot_enabled，默认开）：关闭时拖拽中右键不进瞄准。
    if (!m_dragging || m_slingAiming || !m_cfg.dragPhysics || !m_cfg.slingshotEnabled)
        return false;
    flushDragMove();  // 进入瞄准前冲掉在途合帧目标（旧版 `_enter_slingshot`）
    clearDragMove();
    m_slingAiming = true;
    m_slingAnchor = framePos();
    m_slingAnchorCursor = globalCursor;
    m_slingCursor = globalCursor;
    // 角色定锚不动：弹簧目标定在当前位置、速度清零（drag 无限质量语义，
    // 等价旧版「瞄准免疫态四项豁免」在 C++ 单窗架构下的口径）。
    m_dragTarget = m_slingAnchor;
    m_springX = static_cast<double>(framePos().x());
    m_springY = static_cast<double>(framePos().y());
    m_springVx = 0.0;
    m_springVy = 0.0;
    grabKeyboard();  // 保证 Esc 能收到（瞄准是短时会话）
    update();
    return true;
}

void PetWindow::updateSlingshotPull(const QPoint &globalCursor) {
    if (!m_slingAiming)
        return;
    m_slingCursor = globalCursor;
    update();
}

void PetWindow::cancelSlingshot(bool resumeDrag) {
    if (!m_slingAiming)
        return;
    clearDragMove();  // 防御：丢弃上一次普通拖拽遗留的未消费合帧目标
    const double progress = slingshotProgress();
    m_slingAiming = false;
    releaseKeyboard();
    // 取消保护窗：就地恢复拖拽时按住的右键随后松开同样会走 WM_CONTEXTMENU。
    m_contextMenuSuppressUntilNs = m_clock.nsecsElapsed() + 600000000LL;
    if (resumeDrag) {
        // 就地恢复拖拽（旧 _cancel_slingshot_to_drag 语义：位置不变、
        // grab 偏移按当前光标重建，不跳位）。
        m_dragOffset = m_slingCursor - framePos();
        m_pressGlobal = m_slingCursor;
        m_dragTarget = framePos();
        m_springX = static_cast<double>(framePos().x());
        m_springY = static_cast<double>(framePos().y());
        m_springVx = 0.0;
        m_springVy = 0.0;
    } else {
        // Esc：回锚点 + 回普通态（旧 _cancel_slingshot_to_anchor 语义）。
        m_dragging = false;
        m_dragMoved = false;
        m_physicsTimer->stop();
        m_dragTrail.clear();
        applyVirtualFramePos(m_slingAnchor);
        snapBodyToNearestScreen();  // R62：旧版弹弓取消强制 NORMAL 前先吸附
        m_mode = Mode::Idle;
        m_suggestedPos = framePos();
        emit positionCommitted(framePos());
        playIdle();
    }
    startSlingshotRebound(progress);
    update();
}

double PetWindow::slingshotProgress() const {
    if (!m_slingAiming)
        return 0.0;
    const double length =
        std::hypot(static_cast<double>(m_slingAnchorCursor.x() - m_slingCursor.x()),
                   static_cast<double>(m_slingAnchorCursor.y() - m_slingCursor.y()));
    const double maximum = physics::kSlingshotMaxDistance;
    return qBound(0.0, qMin(length, maximum) / qMax(1.0, maximum), 1.0);
}

void PetWindow::startSquash() {
    m_squashActive = true;
    m_slingshotReboundProgress = 0.0;
    m_squashProgress = 0.0;
    m_squashClock.start();
    m_squashTimer->start();
    update();
}

void PetWindow::startSlingshotRebound(double progress) {
    progress = qBound(0.0, progress, 1.0);
    if (progress <= 0.0)
        return;
    m_slingshotReboundProgress = progress;
    m_squashActive = true;
    m_squashProgress = 0.0;
    m_squashClock.start();
    m_squashTimer->start();
    update();
}

void PetWindow::onSquashTick() {
    GuiActivityScope activity("onSquashTick");
    PerfTimeScope perfTimer("squash.tick_ms");
    const qint64 elapsedMs = m_squashClock.elapsed();
    m_squashProgress = qBound(0.0, static_cast<double>(elapsedMs) / 220.0, 1.0);
    if (m_squashProgress >= 1.0) {
        m_squashActive = false;
        m_slingshotReboundProgress = 0.0;
        m_squashTimer->stop();
    }
    update();
}

void PetWindow::onJankCheck() {
    const double now = perfstats::clock();
    const double gap = now - m_jankLastSec;
    m_jankLastSec = now;
    if (gap > 0.10) {
        perfstats::note(QStringLiteral("jank.100ms+"));
        const QString state = m_slingAiming
                                  ? QStringLiteral("slingshot")
                                  : (m_dragging ? QStringLiteral("dragging")
                                                : (m_mode == Mode::Thrown
                                                       ? QStringLiteral("thrown")
                                                       : QStringLiteral("idle")));
        const QString physics =
            m_mode == Mode::Thrown
                ? QStringLiteral("throw")
                : ((m_dragging && m_cfg.dragPhysics) ? QStringLiteral("drag")
                                                      : QStringLiteral("none"));
        qWarning().noquote() << QStringLiteral("GUI 卡顿 %1ms state=%2 anim=%3 physics=%4")
                                    .arg(qRound(gap * 1000.0))
                                    .arg(state, m_lastAnim, physics);
        guistall::dumpGap(gap);
    } else if (gap > 0.05) {
        perfstats::note(QStringLiteral("jank.50_100ms"));
    }
}

QRectF PetWindow::drawRectLocal() const {
    const int bw = displayWidth();
    const int bh = displayHeight();
    const QRectF frameRect(0, 0, bw, bh);
    if (!m_squashActive || m_slingAiming)
        return frameRect;
    if (m_slingshotReboundProgress > 0.0) {
        const double remaining = 1.0 - qBound(0.0, m_squashProgress, 1.0);
        const double amount = m_slingshotReboundProgress * remaining * remaining;
        const QPoint origin = frameOriginLocal();
        const QRect r = squash::slingshotReboundRect(
            0, 0, bw, bh, amount, -origin.x(), -origin.y(), width(), height());
        return QRectF(r);
    }
    return QRectF(squash::clickSquashRect(bw, bh, bw, bh, m_squashProgress));
}

bool PetWindow::fireSlingshot() {
    if (!m_slingAiming)
        return false;
    // 弹射方向 = 拉拽的反方向（旧 sprite_slingshot.update_pull:295
    // pull = anchor_cursor - cursor：往后拉、往前飞）。
    const double progress = slingshotProgress();
    const QPointF pull(QPointF(m_slingAnchorCursor) - QPointF(m_slingCursor));
    const double length = std::hypot(pull.x(), pull.y());
    if (length < physics::kSlingshotMinDistance) {
        cancelSlingshot(false);  // 拉拽不足最小距离视为取消（旧 fire 口径）
        return false;
    }
    const double distance = qMin(length, physics::kSlingshotMaxDistance);
    const double speed =
        physics::slingshotSpeed(distance, physics::kSlingshotMinDistance,
                                physics::kSlingshotMaxDistance,
                                physics::throwSpeedCap(m_cfg.throwStrength));
    m_slingAiming = false;
    releaseKeyboard();
    m_dragging = false;
    m_dragMoved = false;
    m_physicsTimer->stop();
    m_dragTrail.clear();
    applyVirtualFramePos(m_slingAnchor);  // 位置钉回锚点（旧 fire 口径）
    startThrow(pull.x() / length * speed, pull.y() / length * speed);
    // 发射回弹 q 弹（R55，旧版 `_launch_slingshot` 末尾 `_start_slingshot_rebound`）。
    startSlingshotRebound(progress);
    // 4.4.103 用户裁定：弹射保持桌宠站立，不再触发扔蛋旋转（旧 throw_egg 链路保留代码不触发）。
    // 发射保护窗：瞄准中按住的右键在发射后松开会走 Windows WM_CONTEXTMENU。
    m_contextMenuSuppressUntilNs = m_clock.nsecsElapsed() + 600000000LL;
    qInfo().noquote() << QStringLiteral("弹弓发射：拉拽 %1px，v=%2 px/s")
                             .arg(qRound(length))
                             .arg(qRound(speed));
    return true;
}

void PetWindow::endThrowEgg() {
    m_throwEggActive = false;
    m_throwEggAngle = 0.0;
    update();
}

bool PetWindow::tryThrowLowSpeedSwitch() {
    // 旧版 _throw_low_speed_switch：低速滚动段允许切到动作/待机/转向/移动，
    // 但只碰首帧已热的目标（避免 GUI 同步冷解码）；全冷则原地续播当前 clip。
    if (m_library.idleClips().isEmpty() && m_library.turnClips().isEmpty())
        return false;
    auto isWarm = [this](const CharacterClip &clip) {
        return clip.path == m_currentClipPath || mediacache::hasFirstFrame(clip.playbackPath());
    };
    auto pickWarm = [&](const QList<CharacterClip> &pool) -> CharacterClip {
        QList<CharacterClip> warm;
        for (const CharacterClip &clip : pool) {
            if (clip.path != m_currentClipPath && isWarm(clip))
                warm.append(clip);
        }
        if (warm.isEmpty())
            return {};
        return pickClip(warm, QString());
    };
    const double roll = QRandomGenerator::global()->generateDouble();
    QList<CharacterClip> targetPool;
    if (roll < movement::kProbIdle)
        targetPool = m_library.idleClips();
    else if (roll < movement::kProbTurn)
        targetPool = m_library.turnClips();
    else if (roll < movement::kProbAction)
        targetPool = m_library.randomClips();
    else
        targetPool = m_library.moveClips();
    CharacterClip next = pickWarm(targetPool);
    if (next.path.isEmpty()) {
        QList<CharacterClip> fallback;
        for (const CharacterClip &clip : m_library.idleClips()) {
            if (clip.path != m_currentClipPath && isWarm(clip))
                fallback.append(clip);
        }
        for (const CharacterClip &clip : m_library.turnClips()) {
            if (clip.path != m_currentClipPath && isWarm(clip))
                fallback.append(clip);
        }
        if (!fallback.isEmpty())
            next = pickClip(fallback, QString());
    }
    if (!next.path.isEmpty()) {
        if (playClip(next.path, /*loop=*/true, Mode::Thrown)) {
            m_lastAnim = next.name;
            return true;
        }
    }
    // 池整体失温：续播当前 clip（刚播完必热），不碰冷目标。
    if (!m_currentClipPath.isEmpty() && playClip(m_currentClipPath, /*loop=*/true, Mode::Thrown))
        return true;
    return false;
}

void PetWindow::onPhysicsTick() {
    GuiActivityScope activity("onPhysicsTick");
    PerfTimeScope perfTimer("physics.tick_ms");
    if (perfstats::enabled())
        perfstats::note(QStringLiteral("physics.tick"));
    const qint64 nowNs = m_clock.nsecsElapsed();
    double dt = static_cast<double>(nowNs - m_lastPhysicsNs) / 1e9;
    m_lastPhysicsNs = nowNs;
    dt = qBound(0.0, dt, 0.05);
    if (dt <= 0.0)
        return;

    if (m_dragging && m_cfg.dragPhysics && m_mode != Mode::Thrown) {
        // 过阻尼弹簧跟随鼠标目标（拖拽手感：跟手但不硬绑）。
        m_springVx = physics::springVelocity(m_springVx, m_springX, m_dragTarget.x(), dt);
        m_springVy = physics::springVelocity(m_springVy, m_springY, m_dragTarget.y(), dt);
        m_springX += m_springVx * dt;
        m_springY += m_springVy * dt;
        applyVirtualFramePos(QPointF(m_springX, m_springY));
        const QPointF virtualPos = QPointF(m_springX, m_springY);
        const double t = static_cast<double>(nowNs) / 1e9;
        m_dragTrail.append(physics::TrailSample{t, virtualPos.x(), virtualPos.y()});
        while (!m_dragTrail.isEmpty() &&
               m_dragTrail.first().t < t - physics::kTrailKeepSeconds)
            m_dragTrail.removeFirst();
        return;
    }

    if (m_mode == Mode::Thrown) {
        // R62：每 tick 按当前身体所在屏幕带刷新上下界（左右恒并集外接，过缝通行）。
        refreshThrowBounds(QPointF(m_throwPx, m_throwPy));
        physics::ThrowState state;
        state.px = m_throwPx;
        state.py = m_throwPy;
        state.vx = m_throwVx;
        state.vy = m_throwVy;
        state.bounced = m_throwBounced;
        // 旧版 8ms 最大子步：高速抛掷单 tick 分多段积分，避免穿墙/边界过冲。
        double remaining = dt;
        bool bouncedAny = false;
        while (remaining > 1e-6) {
            const double stepDt = qMin(kPhysicsSubstepSec, remaining);
            state = physics::throwStep(state, stepDt, m_throwBounds);
            bouncedAny = bouncedAny || state.bounced;
            remaining -= stepDt;
            state.bounced = bouncedAny;
            if (physics::isAtRest(state, m_throwBounds.bottom))
                break;
        }
        state.bounced = bouncedAny;
        m_throwPx = state.px;
        m_throwPy = state.py;
        m_throwVx = state.vx;
        m_throwVy = state.vy;
        m_throwBounced = bouncedAny;
        applyVirtualFramePos(QPointF(m_throwPx, m_throwPy));
        const double speed = std::hypot(state.vx, state.vy);
        // 飞行期动画随速度加速（叠加在用户播放速率之上；旧版 flight_anim_speed）。
        if (!m_throwSlowSwitched && speed < kThrowSlowAnimSpeed) {
            m_throwSlowSwitched = true;
            tryThrowLowSpeedSwitch();
        }
        const double userSpeed = qBound(0.1, m_cfg.playbackSpeed, 8.0);
        const double flightSpeed = userSpeed * physics::flightAnimSpeed(speed);
        if (m_player->isPlaying() && std::abs(m_player->speed() - flightSpeed) > 0.05)
            m_player->setSpeed(flightSpeed);
        // 扔蛋彩蛋（M4-T10-4）：飞行中整帧旋转头随速度方向；低速触界回正。
        if (m_throwEggActive) {
            const bool touching = state.px <= m_throwBounds.left + 1.0 ||
                                  state.px >= m_throwBounds.right - 1.0 ||
                                  state.py <= m_throwBounds.top + 1.0 ||
                                  state.py >= m_throwBounds.bottom - 1.0;
            const double follow = touching ? physics::kThrowEggRecoverSpeed
                                           : physics::kThrowEggAirFollowSpeed;
            if (speed >= follow)
                m_throwEggAngle = physics::throwEggAngle(state.vx, state.vy);
            if (speed < physics::kThrowEggRecoverSpeed && touching)
                m_throwEggActive = false;
        }
        if (physics::isAtRest(state, m_throwBounds.bottom)) {
            snapBodyToNearestScreen();  // R62：落地静止前收进最近屏，不留在空洞
            m_physicsTimer->stop();
            m_mode = Mode::Idle;
            m_suggestedPos = framePos();
            m_throwEggActive = false;  // 落地停稳兜底回正（旧 _stop_physics 口径）
            m_player->setSpeed(userSpeed);  // 落地复位到用户播放速率
            emit flightChanged(false);
            emit positionCommitted(framePos());
            qInfo().noquote() << QStringLiteral("抛掷落地：%1,%2").arg(framePos().x()).arg(framePos().y());
            playIdle();
        }
        return;
    }

    m_physicsTimer->stop();
}

void PetWindow::mousePressEvent(QMouseEvent *event) {
    noteInteraction();
    if (event->button() == Qt::RightButton) {
        // 弹弓瞄准（M4-T10-4）：瞄准中再点右键=取消并就地恢复拖拽；拖拽中
        // 右键=进瞄准（角色定锚不动）。两种情况都不弹菜单。
        if (m_slingAiming) {
            cancelSlingshot(true);
            event->accept();
            return;
        }
        if (m_dragging) {
            enterSlingshot(event->globalPosition().toPoint());
            event->accept();
            return;
        }
        QWidget::mousePressEvent(event);
        return;
    }
    if (event->button() == Qt::LeftButton) {
        if (!alphaHit(event->position().toPoint())) {
            event->ignore();  // 透明区域不响应点击（右键菜单仍可用）
            return;
        }
        interruptAutoBehavior();
        // 边缘探头（M4-T28）：会话中的左键被探头消费——原地松手拉直（不是点击
        // 回应），越过拖动阈值则取消探头进入拖拽（见 mouseMove/ReleaseEvent）。
        m_probeClickPending = m_edgeProbe.active();
        if (m_cfg.lockPosition) {
            // 锁定位置（M4-T23，旧版 lock_position）：不进入拖动，按住/松手仍按点击处理。
            m_clickOnlyPress = true;
            m_pressGlobal = event->globalPosition().toPoint();
            event->accept();
            return;
        }
        clearDragMove();  // 丢弃上一次拖拽遗留的未消费合帧目标（旧版 _clear_drag_move）
        m_dragging = true;
        m_dragMoved = false;
        m_dragOffset = event->globalPosition().toPoint() - framePos();
        m_pressGlobal = event->globalPosition().toPoint();
        if (m_cfg.dragPhysics) {
            m_dragTarget = framePos();
            m_springX = static_cast<double>(framePos().x());
            m_springY = static_cast<double>(framePos().y());
            m_springVx = 0.0;
            m_springVy = 0.0;
            m_dragTrail.clear();
            m_dragTrail.append(physics::TrailSample{nowSeconds(),
                                                    static_cast<double>(framePos().x()),
                                                    static_cast<double>(framePos().y())});
            m_lastPhysicsNs = m_clock.nsecsElapsed();
            m_physicsTimer->start(kPhysicsTickMs);
        }
        event->accept();
        return;
    }
    QWidget::mousePressEvent(event);
}

void PetWindow::mouseMoveEvent(QMouseEvent *event) {
    if (event->buttons() != Qt::NoButton)
        noteInteraction();  // 拖动中持续记交互
    if (m_slingAiming) {
        // 瞄准中：只更新拉拽，角色定锚不动（drag 无限质量语义）。
        updateSlingshotPull(event->globalPosition().toPoint());
        event->accept();
        return;
    }
    if (m_dragging && (event->buttons() & Qt::LeftButton)) {
        const QPoint global = event->globalPosition().toPoint();
        if (!m_dragMoved && (global - m_pressGlobal).manhattanLength() < kDragThreshold) {
            event->accept();
            return;
        }
        const bool firstDragFrame = !m_dragMoved;
        if (!m_dragMoved) {
            if (m_cfg.shiftDrag && !(event->modifiers() & Qt::ShiftModifier)) {
                // SHIFT+左键才能拖动（M4-T23，旧版 shift_drag）：越过阈值时未按
                // SHIFT 取消本次拖动尝试，松手不再触发点击回应。
                m_dragging = false;
                m_dragMoved = false;
                if (m_physicsTimer->isActive()) {
                    m_physicsTimer->stop();
                    m_dragTrail.clear();
                }
                m_mode = Mode::Idle;
                playIdle();
                event->accept();
                return;
            }
            m_dragMoved = true;
            if (m_probeClickPending || m_edgeProbe.active()) {
                // 拖动取消探头并恢复基础窗口；按恢复后的位置重算拖拽偏移，
                // 避免沿用放大窗口时的偏移让桌宠瞬间跳位。
                m_probeClickPending = false;
                m_edgeProbe.onDragStarted();
                applyProbePose();
                m_dragOffset = global - framePos();
                if (m_cfg.dragPhysics) {
                    m_dragTarget = framePos();
                    m_springX = static_cast<double>(framePos().x());
                    m_springY = static_cast<double>(framePos().y());
                    m_springVx = 0.0;
                    m_springVy = 0.0;
                    m_dragTrail.clear();
                    m_lastPhysicsNs = m_clock.nsecsElapsed();
                }
            }
            updateModeForDrag();
        }
        if (m_cfg.dragPhysics) {
            m_dragTarget = clampVirtualTarget(global - m_dragOffset);
            event->accept();
            return;
        }
        const QPoint target = clampVirtualTarget(global - m_dragOffset);
        if (firstDragFrame) {
            // 拖拽开始的第一帧立即跟手并同步（R68 D2，旧版 `_position_sync_now`），
            // 同时丢弃 moveEvent 排到的 0ms 去抖回调。
            applyVirtualFramePos(QPointF(target));
            syncPositionNow();
            if (perfstats::enabled())
                perfstats::note(QStringLiteral("drag.move_applied"));
        } else {
            scheduleDragMove(target);
        }
        event->accept();
        return;
    }
    QWidget::mouseMoveEvent(event);
}

void PetWindow::mouseReleaseEvent(QMouseEvent *event) {
    noteInteraction();
    if (event->button() == Qt::LeftButton && m_slingAiming) {
        // 瞄准中松左键=发射（拉拽不足最小距离时 fireSlingshot 内部按取消处理）。
        fireSlingshot();
        event->accept();
        return;
    }
    if (event->button() == Qt::LeftButton && m_probeClickPending) {
        // 边缘探头：原地松手 = 点击真实角色 → 拉直 / 重置倒计时（不触发点击回应）。
        m_probeClickPending = false;
        m_clickOnlyPress = false;
        m_dragging = false;
        if (m_physicsTimer->isActive()) {
            m_physicsTimer->stop();
            m_dragTrail.clear();
        }
        if (m_edgeProbe.onClicked(nowSeconds()))
            applyProbePose();
        event->accept();
        return;
    }
    if (event->button() == Qt::LeftButton && m_clickOnlyPress) {
        // 锁定位置（M4-T23）：松手走点击回应。
        m_clickOnlyPress = false;
        event->accept();
        triggerClickReaction();
        return;
    }
    if (event->button() == Qt::LeftButton && m_dragging) {
        m_dragging = false;
        event->accept();
        if (m_dragMoved) {
            // 松手关键帧（旧版 `_flush_drag_move` + `_position_sync_now`）：应用
            // 最后一次合帧目标并立即同步气泡/监听器，不等 0ms 去抖，也不丢最后位置。
            flushDragMove();
            syncPositionNow();
            m_dragMoved = false;
            m_suggestedPos = framePos();
            if (m_cfg.dragPhysics) {
                m_physicsTimer->stop();
                const physics::Velocity velocity = physics::estimateReleaseVelocity(
                    m_dragTrail, nowSeconds(), physics::throwSpeedCap(m_cfg.throwStrength));
                m_dragTrail.clear();
                if (velocity.speed() >= physics::kDeadZoneSpeed) {
                    startThrow(velocity.vx, velocity.vy);
                    return;
                }
                if (m_cfg.dropGravity && !isAtGround()) {
                    // 静止放手下落（M4-T23，旧版 drop_gravity）：低速松手零初速受重力落地。
                    startThrow(0.0, 0.0);
                    return;
                }
                snapBodyToNearestScreen();  // R62：原地放下在空洞时收进最近屏
                m_mode = Mode::Idle;
                emit positionCommitted(framePos());
                playIdle();
                return;
            }
            if (m_cfg.dropGravity && !isAtGround()) {
                startThrow(0.0, 0.0);
                return;
            }
            snapBodyToNearestScreen();  // R62：原地放下在空洞时收进最近屏
            m_mode = Mode::Idle;
            emit positionCommitted(framePos());
            playIdle();
            return;
        }
        if (m_physicsTimer->isActive()) {
            m_physicsTimer->stop();
            m_dragTrail.clear();
        }
        triggerClickReaction();
        return;
    }
    QWidget::mouseReleaseEvent(event);
}

void PetWindow::contextMenuEvent(QContextMenuEvent *event) {
    // 瞄准/拖拽中右键由 mousePressEvent 消费（进瞄准/取消瞄准），不弹菜单；
    // 发射/取消后的保护窗内也屏蔽（右键松开触发的 WM_CONTEXTMENU）。
    if (m_slingAiming || m_dragging ||
        m_clock.nsecsElapsed() < m_contextMenuSuppressUntilNs) {
        event->accept();
        return;
    }
    showContextMenu(event->globalPos());
    event->accept();
}

void PetWindow::keyPressEvent(QKeyEvent *event) {
    noteInteraction();
    if (event->key() == Qt::Key_Escape && m_slingAiming) {
        cancelSlingshot(false);  // Esc：取消回锚点（旧 _cancel_slingshot_to_anchor 语义）
        event->accept();
        return;
    }
    QWidget::keyPressEvent(event);
}

void PetWindow::dragEnterEvent(QDragEnterEvent *event) {
    if (event->mimeData() != nullptr && event->mimeData()->hasUrls())
        event->acceptProposedAction();
}

void PetWindow::dropEvent(QDropEvent *event) {
    if (event->mimeData() == nullptr)
        return;
    QStringList paths;
    for (const QUrl &url : event->mimeData()->urls()) {
        if (url.isLocalFile())
            paths.append(url.toLocalFile());
    }
    if (paths.isEmpty())
        return;
    event->acceptProposedAction();
    emit filesDropped(paths);
}

uitheme::Theme PetWindow::theme() const {
    return uitheme::themeForCharacter(m_library.characterId(), m_library.themeColor(),
                                      m_library.displayName());
}

void PetWindow::showContextMenu(const QPoint &globalPos) {
    Q_UNUSED(globalPos);
    // 右键菜单（M4-T21）：布局由 core/MenuLayout 解析（默认布局 = 旧版
    // modern-default-v1 的 C++ 能力交集；用户可在 设置 → 菜单 调整显隐/顺序/
    // 别名/子菜单/分割线），外观由 core/MenuAppearance 驱动（角色主题 / 浅 /
    // 深 / 跟随系统 + 圆角/密度/字体/字号/半透明）。图标取 core/MenuIcons
    // （动作默认矢量图标，节点可覆写），勾选状态画在每行右侧（M4-T86）。
    const uitheme::Theme theme = this->theme();
    const MenuAppearance appearance = m_cfg.menuAppearance;
    const uitheme::ThemePalette palette = uitheme::paletteForTheme(theme);
    const bool systemDark =
        QGuiApplication::palette().color(QPalette::Window).lightness() < 128;
    const bool dark = appearance.theme == QLatin1String("dark")
                      || (appearance.theme == QLatin1String("system") && systemDark);

    QMenu menu(this);
    menu.setAttribute(Qt::WA_TranslucentBackground, true);
    menu.setWindowFlags(menu.windowFlags() | Qt::NoDropShadowWindowHint);
    menu.setStyleSheet(uitheme::menuStyleSheet(theme, appearance, systemDark));
    menu.setFont(uitheme::menuFont(appearance));
    // 右侧勾选圈的强调色跟随角色主题（蓝白 / 橙白）。
    menu.setProperty("petMenuAccent",
                     appearance.theme == QLatin1String("theme")
                         ? palette.accentStrong
                         : (dark ? palette.darkAccent : palette.accentStrong));

    QSet<QString> available = menulayout::registeredIds();
    if (!m_cfg.menuEasterEggEnabled)
        available.remove(QStringLiteral("ojingjing"));
    // 网络信息入口开关（M4-T66）：旧版是 Runtime Disabled（保留菜单位置并置灰），
    // 不在这里从 available 剔除；置灰与原因见 runtimeDisabledReason。
#ifndef Q_OS_WIN
    available.remove(QStringLiteral("memory_trim"));
    // 主动识屏（M4-T24）：旧版 add_proactive_menu 仅 win32 显示；非 Windows 无
    // 前景窗口查询，菜单整条不出现。
    available.remove(QStringLiteral("proactive_screen"));
#endif
    const menulayout::Resolved resolved = menulayout::resolve(m_cfg.menuLayout, available);
    if (!resolved.diagnostics.isEmpty()) {
        qWarning().noquote() << "右键菜单布局回退："
                             << resolved.diagnostics.join(QStringLiteral(","));
    }

    auto displayText = [](const menulayout::Node &node, const QString &fallback) {
        return node.alias.isEmpty() ? fallback : node.alias;
    };

    // 图标（M4-T86）：节点覆写 > 动作默认；描边色随菜单深浅（旧版 modern 菜单的固定灰）。
    const qreal iconDpr = menu.devicePixelRatioF();
    // 角色主题菜单的图标描边用主题色（蓝白/橙白一眼可辨）；其余外观沿用旧版灰。
    const QColor stroke = appearance.theme == QLatin1String("theme")
                              ? QColor(palette.accentStrong)
                              : menuicons::strokeColor(dark);
    auto applyIcon = [stroke, iconDpr](QAction *action, const menulayout::Node &node) {
        // 彩蛋入口是自带头像的 QWidgetAction，不另加图标。
        if (action == nullptr || qobject_cast<QWidgetAction *>(action) != nullptr)
            return;
        action->setIcon(menuicons::resolveIcon(node.id, node.icon, stroke, iconDpr));
    };

    auto attachSubmenu = [](QAction *action, QMenu *sub) {
        sub->setFont(action->font());
        action->setMenu(sub);
    };

    auto addToggle = [this, &displayText](QMenu *target, const menulayout::Node &node,
                                          const QString &fallback, bool checked,
                                          const QString &key) -> QAction * {
        QAction *act = target->addAction(displayText(node, fallback));
        act->setCheckable(true);
        act->setChecked(checked);
        connect(act, &QAction::triggered, this, [this, act, key]() {
            emit configToggled(key, act->isChecked());
        });
        return act;
    };

    std::function<QAction *(QMenu *, const menulayout::Node &)> buildAction =
        [&](QMenu *target, const menulayout::Node &node) -> QAction * {
        const QString &id = node.id;
        if (id == QLatin1String("ojingjing")) {
            // 彩蛋入口（M4-T29，旧版 fun_entry.OjingjingMenuEntry）：圆形头像 + 标题
            // + 右侧「请点击」提示的 QWidgetAction；标题/提示/头像可配置，enabled 关
            // 时本项已从 available 里剔除。
            const QString avatar = funentry::characterAvatarPath(
                m_cfg.menuEasterEggAvatar, m_assetsDir, m_cfg.character);
            const QString title =
                node.alias.isEmpty() ? m_cfg.menuEasterEggTitle : node.alias;
            QColor foreground;
            QColor hover;
            if (appearance.theme == QLatin1String("theme")) {
                foreground = QColor(palette.ink);
                hover = QColor(palette.accentSoft);
            } else {
                foreground =
                    QColor(dark ? appearance.darkForeground : appearance.lightForeground);
                hover = QColor(dark ? appearance.darkHover : appearance.lightHover);
            }
            auto *action = new QWidgetAction(target);
            action->setText(title);
            auto *entry = new OjingjingMenuEntry(title, m_cfg.menuEasterEggHint, avatar,
                                                 foreground, hover, target->font(), target);
            action->setDefaultWidget(entry);
            connect(entry, &OjingjingMenuEntry::activated, this, [this, &menu]() {
                // 等菜单事件收尾后关菜单再弹趣图（旧版 defer_menu_callback 口径）。
                QTimer::singleShot(0, &menu, [this, &menu]() {
                    menu.close();
                    emit funImagesRequested();
                });
            });
            target->addAction(action);
            return action;
        }
        if (id == QLatin1String("chat")) {
            QAction *act = target->addAction(displayText(node, QStringLiteral("AI 对话")));
            connect(act, &QAction::triggered, this, &PetWindow::chatRequested);
            return act;
        }
        if (id == QLatin1String("look_screen")) {
            QAction *act = target->addAction(displayText(node, QStringLiteral("看看屏幕")));
            connect(act, &QAction::triggered, this, &PetWindow::lookScreenRequested);
            return act;
        }
        if (id == QLatin1String("screen_capture")) {
            QAction *act = target->addAction(displayText(node, QStringLiteral("截图提问")));
            connect(act, &QAction::triggered, this, &PetWindow::screenCaptureRequested);
            return act;
        }
        if (id == QLatin1String("animations_hub")) {
            // 播放动画（M4-T29，旧版 build_animation_categories）：五类子菜单
            // 待机/转向/移动/点击回应/随机动作；随机动作按前缀家族再分一层
            // （旧版 group_animation_entries），叶子按素材名播放。
            QAction *act = target->addAction(displayText(node, QStringLiteral("播放动画")));
            auto *sub = new AnimMenu(target);
            sub->stayOpen = m_cfg.animMenuStayOpen;
            sub->setFont(target->font());
            auto addPlayLeaf = [this](AnimMenu *parentMenu,
                                                     const CharacterClip &clip) {
                QAction *item = parentMenu->addAction(clip.name);
                if (m_cfg.animMenuStayOpen)
                    item->setProperty("animStayOpen", true);
                connect(item, &QAction::triggered, this,
                        [this, clipName = clip.name]() { playAnimationByName(clipName); });
                iconBinderFor(parentMenu)->bind(item, clip.path);
                return item;
            };
            auto addCategory = [&](const QString &label, const QList<CharacterClip> &clips) {
                if (clips.isEmpty())
                    return;
                auto *category = new AnimMenu(sub);
                category->stayOpen = m_cfg.animMenuStayOpen;
                category->setFont(target->font());
                for (const CharacterClip &clip : clips)
                    addPlayLeaf(category, clip);
                QAction *catAct = sub->addMenu(category);
                catAct->setText(label);
            };
            addCategory(QStringLiteral("待机"), m_library.idleClips());
            addCategory(QStringLiteral("转向"), m_library.turnClips());
            addCategory(QStringLiteral("移动"), m_library.moveClips());
            addCategory(QStringLiteral("点击回应"), m_library.clickClips());
            const QList<CharacterClip> allRandom = m_library.randomClips();
            const QStringList acts = clipNames(allRandom);
            if (!acts.isEmpty()) {
                QHash<QString, CharacterClip> byName;
                for (const CharacterClip &clip : allRandom)
                    byName.insert(clip.name, clip);
                const QVector<animmenu::Group> groups = animmenu::groupRandomActions(acts);
                if (groups.isEmpty()) {
                    addCategory(QStringLiteral("随机动作"), allRandom);
                } else {
                    auto *root = new AnimMenu(sub);
                    root->stayOpen = m_cfg.animMenuStayOpen;
                    root->setFont(target->font());
                    for (const animmenu::Group &group : groups) {
                        auto *family = new AnimMenu(root);
                        family->stayOpen = m_cfg.animMenuStayOpen;
                        family->setFont(target->font());
                        for (const QString &name : group.names)
                            addPlayLeaf(family, byName.value(name));
                        QAction *familyAct = root->addMenu(family);
                        familyAct->setText(group.label);
                    }
                    QAction *rootAct = sub->addMenu(root);
                    rootAct->setText(QStringLiteral("随机动作"));
                }
            }
            if (sub->actions().isEmpty()) {
                QAction *empty = sub->addAction(QStringLiteral("（没有可用动画）"));
                empty->setEnabled(false);
            }
            attachSubmenu(act, sub);
            return act;
        }
        if (id == QLatin1String("character")) {
            // 切换角色（动态子菜单）：内置 / 用户目录下的全部可用角色，当前角色打勾。
            const QStringList characterIds = CharacterLibrary::discoverCharacterIds(
                m_assetsDir, m_userDataDir);
            const QString currentId = CharacterLibrary::canonicalId(m_cfg.character);
            QAction *act = target->addAction(displayText(node, QStringLiteral("切换角色")));
            QMenu *sub = new QMenu(target);
            if (characterIds.isEmpty()) {
                QAction *empty = sub->addAction(QStringLiteral("（没有可用角色）"));
                empty->setEnabled(false);
            }
            for (const QString &cid : characterIds) {
                // B10：与旧版 config.character_display_name 同口径——用户别名 > manifest name > cid
                //（xiaoke 的发行包清单写着「小克」，右键菜单不该显示 xiaoke）。
                const QString fallback = CharacterLibrary::manifestDisplayName(
                    m_assetsDir, m_userDataDir, cid);
                const QString label = charalias::displayName(
                    cid, fallback.isEmpty() ? cid : fallback, m_cfg.characterAliases);
                QAction *item = sub->addAction(label);
                item->setCheckable(true);
                item->setChecked(cid == currentId);
                connect(item, &QAction::triggered, this, [this, cid]() {
                    emit characterSwitchRequested(cid);
                });
            }
            // 角色显示名别名（旧版「重命名当前角色…」，空名恢复默认）。
            sub->addSeparator();
            QAction *rename = sub->addAction(QStringLiteral("重命名当前角色…"));
            connect(rename, &QAction::triggered, this, [this]() {
                emit characterRenameRequested();
            });
            attachSubmenu(act, sub);
            return act;
        }
        if (id == QLatin1String("playback_speed")) {
            // 播放速率（M4-T23，旧版 build_speed_menu）：1.0x–2.0x 每 0.1 一档单选。
            QAction *act =
                target->addAction(displayText(node, QStringLiteral("播放速率")));
            QMenu *sub = new QMenu(target);
            for (int i = 10; i <= 20; ++i) {
                const double value = i / 10.0;
                QAction *item =
                    sub->addAction(QStringLiteral("%1x").arg(value, 0, 'f', 1));
                item->setCheckable(true);
                item->setChecked(std::abs(m_cfg.playbackSpeed - value) < 0.01);
                connect(item, &QAction::triggered, this, [this, value]() {
                    emit playbackSpeedChangeRequested(value);
                });
            }
            attachSubmenu(act, sub);
            return act;
        }
        if (id == QLatin1String("size")) {
            // 大小（M4-T23，旧版 build_size_menu）：0.5 / 0.72 / 0.85 / 1.0 四档，
            // 标签按 640 画布宽换算 px（320 / 461 / 544 / 640 px）。
            QAction *act = target->addAction(displayText(node, QStringLiteral("大小")));
            QMenu *sub = new QMenu(target);
            for (double sc : {0.5, 0.72, 0.85, 1.0}) {
                const int px = qRound(CharacterLibrary::kCanvasWidth * sc);
                QAction *item = sub->addAction(QStringLiteral("%1px").arg(px));
                item->setCheckable(true);
                item->setChecked(std::abs(m_scale - sc) < 0.02);
                connect(item, &QAction::triggered, this, [this, sc]() {
                    emit scaleChangeRequested(sc);
                });
            }
            attachSubmenu(act, sub);
            return act;
        }
        if (id == QLatin1String("drag_physics"))
            return addToggle(target, node, QStringLiteral("拖动物理"), m_cfg.dragPhysics,
                             QStringLiteral("drag_physics"));
        if (id == QLatin1String("no_move"))
            return addToggle(target, node, QStringLiteral("不移动"), m_cfg.noMove,
                             QStringLiteral("no_move"));
        if (id == QLatin1String("on_top"))
            return addToggle(target, node, QStringLiteral("窗口置顶"), m_cfg.onTop,
                             QStringLiteral("on_top"));
        if (id == QLatin1String("autostart"))
            return addToggle(target, node, QStringLiteral("开机自启"), AutoStart::isEnabled(),
                             QStringLiteral("autostart"));
        if (id == QLatin1String("return_corner")) {
            QAction *act = target->addAction(displayText(node, QStringLiteral("回到右下角")));
            connect(act, &QAction::triggered, this, [this]() {
                resetToDefaultCorner();
                emit positionCommitted(framePos());
            });
            return act;
        }
        if (id == QLatin1String("hide_pet")) {
            QAction *act = target->addAction(displayText(node, QStringLiteral("隐藏桌宠")));
            connect(act, &QAction::triggered, this, &PetWindow::hideRequested);
            return act;
        }
        if (id == QLatin1String("edge_probe"))
            return addToggle(target, node, QStringLiteral("边缘探头"), m_cfg.edgeProbeEnabled,
                             QStringLiteral("edge_probe_enabled"));
        if (id == QLatin1String("deepseek_web")) {
            QAction *act = target->addAction(
                displayText(node, QStringLiteral("打开网页版 DeepSeek")));
            connect(act, &QAction::triggered, this, &PetWindow::deepseekWebRequested);
            return act;
        }
        if (id == QLatin1String("check_update")) {
            QAction *act = target->addAction(displayText(node, QStringLiteral("检查更新")));
            connect(act, &QAction::triggered, this, &PetWindow::checkUpdateRequested);
            return act;
        }
        if (id == QLatin1String("github_project")) {
            QAction *act = target->addAction(displayText(node, QStringLiteral("GitHub 项目页")));
            connect(act, &QAction::triggered, this, &PetWindow::githubProjectRequested);
            return act;
        }
        if (id == QLatin1String("network_info")) {
            QAction *act = target->addAction(displayText(node, QStringLiteral("网络信息")));
            const QString reason = runtimeDisabledReason(id, m_cfg);
            act->setEnabled(reason.isEmpty());
            if (!reason.isEmpty())
                act->setToolTip(reason);
            connect(act, &QAction::triggered, this, &PetWindow::networkInfoRequested);
            return act;
        }
        if (id == QLatin1String("voice_chime_now")) {
            QAction *act = target->addAction(displayText(node, QStringLiteral("立即报时")));
            connect(act, &QAction::triggered, this, &PetWindow::chimeNowRequested);
            return act;
        }
        if (id == QLatin1String("voice_chime_toggle")) {
            // 旧版 context_menus/registry.py：标签按当前开关翻转（启用态显示「关闭…」）。
            const QString label = m_cfg.chimeEnabled ? QStringLiteral("关闭语音报时")
                                                      : QStringLiteral("启用语音报时");
            return addToggle(target, node, label, m_cfg.chimeEnabled,
                             QStringLiteral("chime_enabled"));
        }
        if (id == QLatin1String("festival_now")) {
            QAction *act = target->addAction(displayText(node, QStringLiteral("今日节日")));
            connect(act, &QAction::triggered, this, &PetWindow::festivalNowRequested);
            return act;
        }
        if (id == QLatin1String("festival_toggle")) {
            const QString label = m_cfg.festivalReminderEnabled
                                      ? QStringLiteral("关闭节日提醒")
                                      : QStringLiteral("启用节日提醒");
            return addToggle(target, node, label, m_cfg.festivalReminderEnabled,
                             QStringLiteral("festival_reminder_enabled"));
        }
        if (id == QLatin1String("divination_draw")) {
            QAction *act = target->addAction(displayText(node, QStringLiteral("抽支签")));
            connect(act, &QAction::triggered, this, &PetWindow::divinationDrawRequested);
            return act;
        }
        if (id == QLatin1String("weather")) {
            QAction *act = target->addAction(displayText(node, QStringLiteral("查看天气")));
            const QString reason = runtimeDisabledReason(id, m_cfg);
            act->setEnabled(reason.isEmpty());
            if (!reason.isEmpty())
                act->setToolTip(reason);
            connect(act, &QAction::triggered, this, &PetWindow::weatherNowRequested);
            return act;
        }
        if (id == QLatin1String("weather_cities")) {
            // 4.4.197（B11，旧版 weather/menu.py::add_weather_cities）：空列表给禁用
            // 空态提示；城市清单后固定一条分割线 +「添加城市…」；有城市时「删除城市」
            // 收成二级子菜单（不再把每个「删除「城市」」平铺在菜单里）。
            QAction *act = target->addAction(displayText(node, QStringLiteral("天气城市")));
            const QString reason = runtimeDisabledReason(id, m_cfg);
            act->setEnabled(reason.isEmpty());
            if (!reason.isEmpty())
                act->setToolTip(reason);
            QMenu *sub = new QMenu(target);
            if (m_cfg.weatherCityList.isEmpty()) {
                QAction *empty = sub->addAction(
                    QStringLiteral("（还没有城市，先点下面的「添加城市…」）"));
                empty->setEnabled(false);
            }
            for (const QString &city : m_cfg.weatherCityList) {
                QAction *item = sub->addAction(city);
                item->setCheckable(true);
                item->setChecked(city == m_cfg.weatherCity);
                connect(item, &QAction::triggered, this, [this, city]() {
                    emit weatherCityRequested(QStringLiteral("select"), city);
                });
            }
            sub->addSeparator();
            QAction *addAct = sub->addAction(QStringLiteral("添加城市…"));
            connect(addAct, &QAction::triggered, this, [this]() {
                emit weatherCityRequested(QStringLiteral("add"), QString());
            });
            if (!m_cfg.weatherCityList.isEmpty()) {
                QMenu *removeMenu = new QMenu(QStringLiteral("删除城市"), sub);
                for (const QString &city : m_cfg.weatherCityList) {
                    QAction *removeAct = removeMenu->addAction(city);
                    connect(removeAct, &QAction::triggered, this, [this, city]() {
                        emit weatherCityRequested(QStringLiteral("remove"), city);
                    });
                }
                sub->addMenu(removeMenu);
            }
            attachSubmenu(act, sub);
            return act;
        }
        if (id == QLatin1String("proactive_screen")) {
            // 主动识屏（M4-T24，旧版 add_proactive_menu）：5 个开关 + 打开设置…
            QAction *act = target->addAction(displayText(node, QStringLiteral("主动识屏")));
            QMenu *sub = new QMenu(target);
            auto addSubToggle = [this, sub](const QString &text, bool checked,
                                            const QString &key) {
                QAction *item = sub->addAction(text);
                item->setCheckable(true);
                item->setChecked(checked);
                connect(item, &QAction::triggered, this, [this, item, key]() {
                    emit configToggled(key, item->isChecked());
                });
                return item;
            };
            addSubToggle(QStringLiteral("开启主动识屏"), m_cfg.proactiveScreenEnabled,
                         QStringLiteral("proactive_screen_enabled"));
            addSubToggle(QStringLiteral("鼠标穿透时仍允许主动识屏"),
                         m_cfg.proactiveScreenAllowMouseThrough,
                         QStringLiteral("proactive_screen_allow_when_mouse_through"));
            addSubToggle(QStringLiteral("触发前先兆提示"), m_cfg.proactiveScreenPreCue,
                         QStringLiteral("proactive_screen_pre_cue"));
            addSubToggle(QStringLiteral("仅当我闲置时触发"), m_cfg.proactiveScreenRequireIdle,
                         QStringLiteral("proactive_screen_require_idle"));
            addSubToggle(QStringLiteral("dry-run 验证模式"), m_cfg.proactiveScreenDryRun,
                         QStringLiteral("proactive_screen_dry_run"));
            sub->addSeparator();
            QAction *openSettingsAct = sub->addAction(QStringLiteral("打开设置…"));
            connect(openSettingsAct, &QAction::triggered, this,
                    &PetWindow::settingsRequested);
            attachSubmenu(act, sub);
            return act;
        }
        if (id == QLatin1String("agent_link")) {
            // Agent 联动（M4-T24，旧版 add_agent_link_menu）：四内置开关 + 自定义联动
            // Agent 三级子菜单（name 或 key 显示，当前配置打勾）。
            QAction *act = target->addAction(displayText(node, QStringLiteral("Agent 联动")));
            QMenu *sub = new QMenu(target);
            auto addAgentToggle = [this, sub](const QString &text, bool checked,
                                              const QString &key) {
                QAction *item = sub->addAction(text);
                item->setCheckable(true);
                item->setChecked(checked);
                connect(item, &QAction::triggered, this, [this, item, key]() {
                    emit agentLinkToggleRequested(key, item->isChecked());
                });
                return item;
            };
            addAgentToggle(QStringLiteral("DeepSeek Harness (DSH)"),
                           agentlink::agentLinkFlag(m_cfg.agentLink, QStringLiteral("dsh")),
                           QStringLiteral("dsh"));
            addAgentToggle(QStringLiteral("Claude Code"),
                           agentlink::agentLinkFlag(m_cfg.agentLink, QStringLiteral("claude")),
                           QStringLiteral("claude"));
            addAgentToggle(QStringLiteral("Cursor"),
                           agentlink::agentLinkFlag(m_cfg.agentLink, QStringLiteral("cursor")),
                           QStringLiteral("cursor"));
            addAgentToggle(QStringLiteral("OpenCode"),
                           agentlink::agentLinkFlag(m_cfg.agentLink, QStringLiteral("opencode")),
                           QStringLiteral("opencode"));
            const QList<agentlink::CustomAgent> custom =
                agentlink::customAgents(m_cfg.agentLink);
            if (!custom.isEmpty()) {
                QMenu *customSub = new QMenu(sub);
                for (const agentlink::CustomAgent &agent : custom) {
                    QAction *item = customSub->addAction(
                        agent.name.isEmpty() ? agent.key : agent.name);
                    item->setCheckable(true);
                    item->setChecked(agentlink::agentLinkFlag(m_cfg.agentLink, agent.key));
                    const QString key = agent.key;
                    connect(item, &QAction::triggered, this, [this, item, key]() {
                        emit agentLinkToggleRequested(key, item->isChecked());
                    });
                }
                QAction *customAct = sub->addMenu(customSub);
                customAct->setText(QStringLiteral("自定义联动 Agent"));
            }
            attachSubmenu(act, sub);
            return act;
        }
        if (id == QLatin1String("todo_panel")) {
            QAction *act = target->addAction(displayText(node, QStringLiteral("待办提醒")));
            connect(act, &QAction::triggered, this, &PetWindow::todoPanelRequested);
            return act;
        }
        if (id == QLatin1String("quiet_mode")) {
            // 免打扰（M4-T18）：四档时长 + 提前结束；开启期间标题显示剩余时间、
            // 进行中档位标注；未开启时「提前结束」置灰而不是整条隐藏。
            const bool quietActive = m_quiet != nullptr && m_quiet->manualActive();
            const int quietStarted = quietActive ? m_quiet->state().startedMinutes() : 0;
            const QString quietRemaining =
                quietActive ? m_quiet->state().remainingLabel() : QString();
            const QString fallbackLabel =
                quietActive ? QStringLiteral("免打扰 · 剩余 %1").arg(quietRemaining)
                            : QStringLiteral("免打扰");
            QAction *act = target->addAction(displayText(node, fallbackLabel));
            QMenu *sub = new QMenu(target);
            const int quietDefault = normalizeQuietMinutes(double(m_cfg.quietMinutesDefault));
            for (int minutes : quietMinuteChoices()) {
                QString label = quietDurationLabel(minutes);
                if (minutes == quietDefault)
                    label += QStringLiteral("（默认）");
                if (quietActive && minutes == quietStarted)
                    label += QStringLiteral(" · 进行中");
                QAction *item = sub->addAction(label);
                connect(item, &QAction::triggered, this, [this, minutes]() {
                    emit quietModeStartRequested(minutes);
                });
            }
            sub->addSeparator();
            QAction *quietEndAct = sub->addAction(
                quietActive ? QStringLiteral("提前结束（剩余 %1）").arg(quietRemaining)
                            : QStringLiteral("提前结束"));
            quietEndAct->setEnabled(quietActive);
            connect(quietEndAct, &QAction::triggered, this,
                    &PetWindow::quietModeEndRequested);
            attachSubmenu(act, sub);
            return act;
        }
        if (id == QLatin1String("memory_trim")) {
#ifdef Q_OS_WIN
            QAction *act = target->addAction(displayText(node, QStringLiteral("回收内存")));
            connect(act, &QAction::triggered, this, &PetWindow::memoryTrimRequested);
            return act;
#else
            return nullptr;
#endif
        }
        if (id == QLatin1String("modern_settings")) {
            QAction *act = target->addAction(displayText(node, QStringLiteral("桌宠设置")));
            connect(act, &QAction::triggered, this, &PetWindow::settingsRequested);
            return act;
        }
        if (id == QLatin1String("quit")) {
            QAction *act = target->addAction(displayText(node, QStringLiteral("退出")));
            connect(act, &QAction::triggered, this, &PetWindow::quitRequested);
            return act;
        }
        // 注册表里有但本条构建不可用（理论上已被 resolve 过滤）：占位禁用项。
        QAction *fallbackAct = target->addAction(displayText(node, menulayout::defaultLabel(id)));
        fallbackAct->setEnabled(false);
        return fallbackAct;
    };

    std::function<void(QMenu *, const QList<menulayout::Node> &)> fill;
    // 功能模块激活门控（M4-T37）：未激活的可停用模块动作直接从菜单剔除。
    auto featureIdForMenuNode = [](const QString &id) -> QString {
        if (id == QLatin1String("look_screen") || id == QLatin1String("screen_capture"))
            return QStringLiteral("vision");
        if (id == QLatin1String("proactive_screen"))
            return QStringLiteral("proactive");
        if (id == QLatin1String("agent_link"))
            return QStringLiteral("agent_link");
        return QString();
    };
    fill = [&](QMenu *target, const QList<menulayout::Node> &nodes) {
        for (const menulayout::Node &node : nodes) {
            const QString featureId = featureIdForMenuNode(node.id);
            if (!featureId.isEmpty() && !featureactivation::isActive(featureId))
                continue;
            if (node.type == QLatin1String(menulayout::kTypeSeparator)) {
                target->addSeparator();
                continue;
            }
            if (node.type == QLatin1String(menulayout::kTypeSubmenu)) {
                QMenu *sub = target->addMenu(node.alias.isEmpty() ? node.label : node.alias);
                sub->setFont(target->font());
                fill(sub, node.children);
                applyIcon(sub->menuAction(), node);
                continue;
            }
            applyIcon(buildAction(target, node), node);
        }
    };
    fill(&menu, resolved.nodes);
    // 勾选状态画在每行右侧（菜单及其全部子菜单），图标槽位只放图标。
    menucheck::installRecursive(&menu);

    // R57 右键菜单避让落位 / 滑入动画 / 预热让路（对齐旧版 _show_context_menu）：
    // 根菜单优先角色右侧（子菜单有空间），再左侧，最后四角最小重叠；始终 LTR。
    const QRect petRect = visibleContentRect();
    QRect avail;
    const QScreen *menuScreen = QGuiApplication::screenAt(petRect.center());
    if (menuScreen == nullptr)
        menuScreen = screen() != nullptr ? screen() : QGuiApplication::primaryScreen();
    if (menuScreen != nullptr)
        avail = menuScreen->availableGeometry();
    int submenuWidth = 0;
    for (QMenu *child : menu.findChildren<QMenu *>())
        submenuWidth = qMax(submenuWidth, child->sizeHint().width());
    const QSize menuSize = menu.sizeHint();
    const contextmenu::Placement placement =
        contextmenu::pickContextMenuPosition(petRect, menuSize, submenuWidth, avail);
    menu.setLayoutDirection(placement.direction);
    for (QMenu *child : menu.findChildren<QMenu *>())
        child->setLayoutDirection(placement.direction);
    const QPoint transitionStart =
        contextmenu::slideStartPoint(placement.pos, menuSize, petRect, avail);

    auto *slide = new QPropertyAnimation(&menu, "pos", &menu);
    slide->setDuration(140);
    slide->setEasingCurve(QEasingCurve::OutCubic);
    connect(&menu, &QMenu::aboutToShow, &menu, [&menu, slide, target = placement.pos]() {
        QTimer::singleShot(0, &menu, [&menu, slide, target]() {
            if (!menu.isVisible() || menu.pos() == target)
                return;
            slide->stop();
            slide->setStartValue(menu.pos());
            slide->setEndValue(target);
            slide->start();
        });
    });

    // R65：菜单关闭/应用切回后重放 macOS 原生置顶层级（旧版 aboutToHide →
    // singleShot(0, _restore_on_top_after_context_menu)）。
    connect(&menu, &QMenu::aboutToHide, this, [this]() {
        QTimer::singleShot(0, this, [this]() { restoreOnTopAfterContextMenu(); });
    });
    // 菜单打开期间持有低优先级预热让路闸门（旧版 _context_menu_open）。
    m_contextMenuOpen = true;
    mediacache::beginInteraction();
    menu.exec(transitionStart);
    mediacache::endInteraction();
    m_contextMenuOpen = false;
}

void PetWindow::armDockReactivateRestore() {
    m_dockReactivateGate.armed = true;
}

void PetWindow::onApplicationStateChanged(Qt::ApplicationState state) {
    if (m_dockReactivateGate.onApplicationState(state == Qt::ApplicationActive)) {
        if (!isVisible())
            show();
    }
    QTimer::singleShot(0, this, [this]() { restoreOnTopAfterContextMenu(); });
}

void PetWindow::restoreOnTopAfterContextMenu() {
    if (!m_cfg.onTop)
        return;
    macwindow::prepareToolWindow(this);
    macwindow::scheduleNativeWindowHints(this, true);
}

void PetWindow::showEvent(QShowEvent *event) {
    QWidget::showEvent(event);
    m_prewarmHidden = false;
    const bool wasPaused = m_prewarmControl && m_prewarmControl->paused.load();
        if (!m_started) {
            m_started = true;
            if (!m_library.isValid()) {
                QString error;
                m_library.load(m_assetsDir, m_cfg.character, &error, m_userDataDir);
            }
        if (m_library.isValid())
            playIdle();
        else
            qWarning() << "没有可播放的角色素材，显示占位";
    } else {
        // 从托盘恢复：继续待机（同一素材续播只重开掷骰计时）。
        playIdle();
    }
    if (m_bubble != nullptr && m_bubble->isVisible()) {
        m_bubble->setAnchorRect(visibleContentRect());
        m_bubble->moveAnchor(bubbleAnchorGlobal(), false);
    }
    if (m_cfg.hideFromCapture)
        applyCaptureExclusion();  // 原生句柄重建后重放（M4-T27）
    // macOS 原生窗口层级 / 失活不隐藏 / 全 Spaces：原生窗重建后重放（M4-T73/R65
    // 延迟 0/40/160ms 再重放，覆盖 Qt/Cocoa 重建与排序）。
    macwindow::scheduleNativeWindowHints(
        this, (windowFlags() & Qt::WindowStaysOnTopHint) != Qt::WindowFlags{});
    if (m_cfg.edgeProbeEnabled && m_probeTimer != nullptr && !m_probeTimer->isActive())
        m_probeTimer->start();  // 边缘探头（M4-T28）
    if (m_idleLowFpsEnabled && !m_lowFpsTimer->isActive())
        m_lowFpsTimer->start();  // 闲置省电降帧（M4-T49）
    if (wasPaused)
        resumePrewarm();  // 隐藏/挂起恢复：补跑后台预热（旧版 resume_warm）
    scheduleSelfTalk(false);
}

void PetWindow::hideEvent(QHideEvent *event) {
    clearDragMove();
    m_positionSyncPending = false;
    m_positionSyncTimer->stop();
    m_prewarmHidden = true;
    pausePrewarm();
    m_idleTimer->stop();
    m_lowFpsTimer->stop();
    m_selfTalkTimer->stop();
    if (m_probeTimer != nullptr)
        m_probeTimer->stop();
    if (m_edgeProbe.active() || m_probeWindowActive) {
        // 隐藏即退出探头（旧版 pause 语义的简化：不冻结在探头姿态）。
        m_edgeProbe.reset();
        applyProbePose();
    }
    if (m_physicsTimer->isActive()) {
        m_physicsTimer->stop();
        if (m_mode == Mode::Thrown) {
            m_mode = Mode::Idle;
            emit flightChanged(false);
        }
    }
    m_dragging = false;
    m_dragMoved = false;
    m_movePlan.active = false;
    if (m_bubble != nullptr)
        m_bubble->dismiss();
    QWidget::hideEvent(event);
}

void PetWindow::moveEvent(QMoveEvent *event) {
    QWidget::moveEvent(event);
    schedulePositionSync();  // 同帧多次移动只同步最后一次（R68 D2）
}

void PetWindow::closeEvent(QCloseEvent *event) {
    shutdown();
    QWidget::closeEvent(event);
}

}  // namespace pet
