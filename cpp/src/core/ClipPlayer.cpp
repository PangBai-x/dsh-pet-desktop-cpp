#include "core/ClipPlayer.h"

#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QImageReader>
#include <QTimer>

#include <QList>
#include <QPair>
#include <QStringList>

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <optional>
#include <memory>
#include <mutex>

#include "core/FrameSeqClip.h"
#include "core/MediaCache.h"
#include "core/MemDebug.h"
#include "core/PerfStats.h"

namespace pet {

namespace {
constexpr int kMaxQueuedFrames = 6;

/// 统一解码后端（M4-T45：webm 文件 / 无损 webp 帧序列目录同接口）。
class ClipDecoder {
public:
    virtual ~ClipDecoder() = default;
    virtual bool open(const QString &path, QString *error) = 0;
    virtual void close() = 0;
    virtual bool decodeNext(QImage *out) = 0;
    virtual bool rewind() = 0;
    virtual const media::ClipInfo &info() const = 0;
    /// 刚解出的那一帧应停留的毫秒数；0 = 使用素材固定 fps（非 GIF 解码器）。
    virtual int currentFrameDelayMs() const { return 0; }
};

class WebmDecoder : public ClipDecoder {
public:
    bool open(const QString &path, QString *error) override { return m_clip.open(path, error); }
    void close() override { m_clip.close(); }
    bool decodeNext(QImage *out) override { return m_clip.decodeNext(out); }
    bool rewind() override { return m_clip.rewind(); }
    const media::ClipInfo &info() const override { return m_clip.info(); }
private:
    media::WebmClip m_clip;
};

class FrameSeqDecoder : public ClipDecoder {
public:
    bool open(const QString &path, QString *error) override { return m_clip.open(path, error); }
    void close() override { m_clip.close(); }
    bool decodeNext(QImage *out) override { return m_clip.decodeNext(out); }
    bool rewind() override { return m_clip.rewind(); }
    const media::ClipInfo &info() const override { return m_clip.info(); }
private:
    media::FrameSeqClip m_clip;
};

/// GIF 动画解码器（旧版 `pet/library.py::GifClip` 的 QMovie 路线）：
/// 用 QImageReader 同步逐帧读，不依赖线程事件循环，因此可直接跑在 ClipPlayer
/// 的 worker 线程上；保留透明通道与每帧延迟（delay<=0 回退 10fps）。
class GifDecoder : public ClipDecoder {
public:
    bool open(const QString &path, QString *error) override {
        m_path = path;
        m_reader.reset(new QImageReader(path));
        if (!m_reader->canRead()
            || m_reader->format().compare(QByteArrayLiteral("gif"), Qt::CaseInsensitive) != 0) {
            m_reader.reset();
            if (error != nullptr)
                *error = QStringLiteral("不是可读取的 GIF 动画：%1").arg(path);
            return false;
        }
        m_first = m_reader->read();
        if (m_first.isNull()) {
            m_reader.reset();
            if (error != nullptr)
                *error = QStringLiteral("GIF 没有可解码的帧：%1").arg(path);
            return false;
        }
        m_firstPending = true;
        m_firstDelayMs = normalizeDelay(m_reader->nextImageDelay());
        m_lastDelayMs = m_firstDelayMs;
        m_info = media::ClipInfo{};
        m_info.width = m_first.width();
        m_info.height = m_first.height();
        m_info.fps = 1000.0 / m_firstDelayMs;
        m_info.hasAlpha = m_first.hasAlphaChannel();
        m_info.codec = QStringLiteral("gif");
        const int count = m_reader->imageCount();
        m_info.frameCount = count > 0 ? count : 0;
        m_info.durationSeconds = count > 0 ? count / m_info.fps : 0.0;
        return true;
    }
    void close() override {
        m_reader.reset();
        m_first = QImage();
        m_firstPending = false;
        m_lastDelayMs = 0;
    }
    bool decodeNext(QImage *out) override {
        if (m_firstPending) {
            *out = m_first;
            m_firstPending = false;
            m_lastDelayMs = m_firstDelayMs;
            return true;
        }
        if (m_reader == nullptr)
            return false;
        // Qt 6 QImageReader::read() 对多帧格式连续调用即逐帧前进。
        const QImage frame = m_reader->read();
        if (frame.isNull())
            return false;
        *out = frame;
        m_lastDelayMs = normalizeDelay(m_reader->nextImageDelay());
        return true;
    }
    bool rewind() override {
        m_reader.reset(new QImageReader(m_path));
        m_first = m_reader->read();
        m_firstPending = !m_first.isNull();
        if (m_firstPending) {
            m_firstDelayMs = normalizeDelay(m_reader->nextImageDelay());
            m_lastDelayMs = m_firstDelayMs;
        }
        return m_firstPending;
    }
    int currentFrameDelayMs() const override { return m_lastDelayMs; }
    const media::ClipInfo &info() const override { return m_info; }

private:
    static int normalizeDelay(int delay) { return delay > 0 ? delay : 100; }

    QString m_path;
    std::unique_ptr<QImageReader> m_reader;
    QImage m_first;
    bool m_firstPending = false;
    int m_firstDelayMs = 100;
    int m_lastDelayMs = 0;
    media::ClipInfo m_info;
};

std::unique_ptr<ClipDecoder> makeDecoder(const QString &path) {
    if (QFileInfo(path).suffix().compare(QLatin1String("gif"), Qt::CaseInsensitive) == 0)
        return std::make_unique<GifDecoder>();
    return QFileInfo(path).isDir() ? std::unique_ptr<ClipDecoder>(new FrameSeqDecoder())
                                   : std::unique_ptr<ClipDecoder>(new WebmDecoder());
}
}  // namespace

struct QueuedFrame {
    QImage image;
    int delayMs = 0;  ///< 0 = 用素材固定 fps；GIF 逐帧延迟写这里
};

struct ClipPlayer::Shared {
    std::mutex mutex;
    std::condition_variable cv;
    std::deque<QueuedFrame> queue;
    bool abort = false;
    bool eof = false;
    bool failed = false;
    bool loop = false;
    int frameLimit = 0;
    std::atomic<bool> workerAlive{false};
    QString error;
    QString path;
};

namespace {

struct ClipRegistry {
    std::mutex mutex;
    QList<std::weak_ptr<ClipPlayer::Shared>> states;
};

ClipRegistry &clipRegistry() {
    static ClipRegistry *registry = new ClipRegistry();
    return *registry;
}

std::atomic<qint64> g_clipGeneration{0};

void trackActiveClip(const std::shared_ptr<ClipPlayer::Shared> &state) {
    ClipRegistry &registry = clipRegistry();
    std::lock_guard<std::mutex> lock(registry.mutex);
    registry.states.erase(
        std::remove_if(registry.states.begin(), registry.states.end(),
                       [](const std::weak_ptr<ClipPlayer::Shared> &weak) {
                           return weak.expired();
                       }),
        registry.states.end());
    registry.states.append(state);
}

}  // namespace

ClipPlayer::ClipPlayer(QObject *parent) : QObject(parent), m_timer(new QTimer(this)) {
    m_timer->setTimerType(Qt::PreciseTimer);
    connect(m_timer, &QTimer::timeout, this, &ClipPlayer::onTick);
}

ClipPlayer::~ClipPlayer() {
    stop();
}

bool ClipPlayer::isPlaying() const {
    return m_worker.joinable();
}

void ClipPlayer::finishWorker() {
    m_timer->stop();
    if (m_worker.joinable()) {
        if (m_state != nullptr) {
            {
                std::lock_guard<std::mutex> lock(m_state->mutex);
                m_state->abort = true;
            }
            m_state->cv.notify_all();
        }
        m_worker.join();
    }
    m_state.reset();
}

void ClipPlayer::stop() {
    finishWorker();
    m_path.clear();
    m_frameCount = 0;
    m_frameIndex = 0;
    m_lastFrameIndex = -1;
}

bool ClipPlayer::probe(const QString &path, media::ClipInfo *info, QImage *firstFrame,
                       QString *error) {
    const bool perfOn = perfstats::enabled() && firstFrame != nullptr;
    const double firstStart = perfOn ? perfstats::clock() : 0.0;
    auto clip = makeDecoder(path);
    QString err;
    if (!clip->open(path, &err)) {
        if (error != nullptr)
            *error = err;
        return false;
    }
    if (info != nullptr)
        *info = clip->info();
    if (firstFrame != nullptr) {
        QImage frame;
        if (!clip->decodeNext(&frame)) {
            if (error != nullptr)
                *error = QStringLiteral("视频没有可解码的帧：%1").arg(path);
            return false;
        }
        if (info != nullptr)
            *info = clip->info();  // 首帧解码后 hasAlpha 才是权威值
        *firstFrame = frame;
    }
    if (perfOn)
        perfstats::time(QStringLiteral("webm.first_frame"), perfstats::clock() - firstStart);
    return true;
}

QVariantMap ClipPlayer::memDebugSnapshot() {
    QVariantMap out;
    int clips = 0;
    int readers = 0;
    ClipRegistry &registry = clipRegistry();
    QList<std::weak_ptr<Shared>> states;
    {
        std::lock_guard<std::mutex> lock(registry.mutex);
        states = registry.states;
    }
    for (const std::weak_ptr<Shared> &weak : states) {
        auto state = weak.lock();
        if (!state)
            continue;
        ++clips;
        if (state->workerAlive.load())
            ++readers;
    }
    const QList<memdebug::ReaderSample> samples = memdebug::liveReaders();
    qint64 qFrames = 0;
    qint64 qBytes = 0;
    QStringList detail;
    for (const memdebug::ReaderSample &sample : samples) {
        qFrames += sample.frames;
        qBytes += sample.bytes;
        detail << QStringLiteral("%1:%2f/%3K")
                      .arg(sample.label)
                      .arg(sample.frames)
                      .arg(sample.bytes / 1024);
    }
    out.insert(QStringLiteral("clips"), clips);
    out.insert(QStringLiteral("readers"), samples.size());
    out.insert(QStringLiteral("q_frames"), qFrames);
    out.insert(QStringLiteral("q_bytes"), qBytes);
    out.insert(QStringLiteral("reader_q"),
               detail.isEmpty() ? QStringLiteral("-") : detail.join(QLatin1Char(',')));
    out.insert(QStringLiteral("reader_alive"), readers);
    return out;
}

void ClipPlayer::registerMemDebugCollector() {
    memdebug::registerCollector(memDebugSnapshot);
}

bool ClipPlayer::playFile(const QString &path, bool loop, int frameLimit, QString *error) {
    stop();
    if (path.isEmpty()) {
        if (error != nullptr)
            *error = QStringLiteral("片段路径为空");
        return false;
    }

    // 先在 GUI 线程同步取元信息；共享解码开启时顺便命中/填充首帧缓存并直接起播，
    // 关掉时只探容器（首帧解码留给 worker，minimal 档零额外主线程解码）。
    media::ClipInfo info;
    QString probeError;
    QImage cachedFirst;
    if (mediacache::sharedDecodeEnabled()) {
        cachedFirst = mediacache::firstFrame(path, &info, &probeError);
    } else if (!probe(path, &info, nullptr, &probeError)) {
        cachedFirst = QImage();
    }
    if (!probeError.isEmpty()) {
        if (error != nullptr)
            *error = probeError;
        return false;
    }

    m_path = path;
    m_info = info;
    m_loop = loop;
    m_fps = info.fps > 1.0 && info.fps < 240.0 ? info.fps : 24.0;
    m_lastFrameDelayMs = 0;
    m_frameCount = info.frameCount;
    if (m_frameCount <= 0 && info.durationSeconds > 0.0)
        m_frameCount = qMax(1, qRound(info.durationSeconds * m_fps));
    m_frameIndex = 0;
    m_lastFrameIndex = -1;

    auto state = std::make_shared<Shared>();
    state->path = path;
    state->loop = loop;
    state->frameLimit = frameLimit;
    state->workerAlive.store(true);
    const bool seeded = !cachedFirst.isNull();
    if (seeded) {
        int seededDelay = 0;
        if (QFileInfo(path).suffix().compare(QLatin1String("gif"), Qt::CaseInsensitive) == 0
            && m_fps > 1.0)
            seededDelay = qMax(1, qRound(1000.0 / m_fps));
        state->queue.push_back(QueuedFrame{cachedFirst, seededDelay});
    }
    m_state = state;

    if (memdebug::enabled()) {
        const QString label = QStringLiteral("%1#%2")
                                  .arg(QFileInfo(path).fileName())
                                  .arg(++g_clipGeneration);
        std::weak_ptr<Shared> weak = state;
        memdebug::noteReader(
            label, [weak]() -> std::optional<QPair<qint64, qint64>> {
                auto locked = weak.lock();
                if (!locked || !locked->workerAlive.load())
                    return std::nullopt;
                std::lock_guard<std::mutex> lock(locked->mutex);
                qint64 frames = 0;
                qint64 bytes = 0;
                for (const QueuedFrame &queued : locked->queue) {
                    if (queued.image.isNull())
                        continue;
                    ++frames;
                    bytes += queued.image.sizeInBytes();
                }
                return QPair<qint64, qint64>(frames, bytes);
            });
        trackActiveClip(state);
    }

    m_worker = std::thread([state, seeded]() {
        struct AliveGuard {
            std::shared_ptr<Shared> state;
            ~AliveGuard() { state->workerAlive.store(false); }
        } alive{state};
        auto clip = makeDecoder(state->path);
        QString openError;
        bool opened = clip->open(state->path, &openError);
        if (!opened) {
            std::lock_guard<std::mutex> lock(state->mutex);
            state->failed = true;
            state->error = openError;
            state->cv.notify_all();
            return;
        }
        int produced = seeded ? 1 : 0;
        if (seeded) {
            QImage skipped;
            if (!clip->decodeNext(&skipped)) {
                if (state->loop) {
                    if (!clip->rewind()) {
                        clip->close();
                        QString reopenError;
                        if (!clip->open(state->path, &reopenError)) {
                            std::lock_guard<std::mutex> lock(state->mutex);
                            state->failed = true;
                            state->error = reopenError;
                            state->cv.notify_all();
                            return;
                        }
                    }
                } else {
                    // 单帧素材：首帧已由缓存起播，worker 无需再产出。
                    std::lock_guard<std::mutex> lock(state->mutex);
                    state->eof = true;
                    state->cv.notify_all();
                    return;
                }
            }
        }
        for (;;) {
            {
                std::lock_guard<std::mutex> lock(state->mutex);
                if (state->abort)
                    break;
            }
            QImage frame;
            const bool perfOn = perfstats::enabled();
            const double decodeStart = perfOn ? perfstats::clock() : 0.0;
            const bool decoded = clip->decodeNext(&frame);
            if (!decoded) {
                bool aborted = false;
                {
                    std::lock_guard<std::mutex> lock(state->mutex);
                    aborted = state->abort;
                }
                if (aborted)
                    break;
                if (state->loop) {
                    if (!clip->rewind()) {
                        // seek 失败就重开容器（极少数容器）：重新来一轮。
                        clip->close();
                        QString reopenError;
                        if (!clip->open(state->path, &reopenError)) {
                            std::lock_guard<std::mutex> lock(state->mutex);
                            state->failed = true;
                            state->error = reopenError;
                            state->cv.notify_all();
                            break;
                        }
                    }
                    continue;
                }
                {
                    std::lock_guard<std::mutex> lock(state->mutex);
                    state->eof = true;
                }
                state->cv.notify_all();
                break;
            }
            if (perfOn)
                perfstats::time(QStringLiteral("webm.decode"),
                                perfstats::clock() - decodeStart);
            memdebug::bump(QStringLiteral("frames_dec"));
            const double queueStart = perfOn ? perfstats::clock() : 0.0;
            bool pushed = false;
            {
                std::unique_lock<std::mutex> lock(state->mutex);
                state->cv.wait(lock, [&state]() {
                    return state->abort || state->queue.size() < kMaxQueuedFrames;
                });
                if (state->abort)
                    break;
                state->queue.push_back(QueuedFrame{frame, clip->currentFrameDelayMs()});
                ++produced;
                pushed = true;
                if (state->frameLimit > 0 && produced >= state->frameLimit)
                    state->eof = true;
            }
            if (perfOn && pushed)
                perfstats::time(QStringLiteral("webm.queue_wait"),
                                perfstats::clock() - queueStart);
            state->cv.notify_all();
            if (state->frameLimit > 0 && produced >= state->frameLimit)
                break;
        }
    });

    m_timer->start(intervalMs());
    return true;
}

void ClipPlayer::setSpeed(double speed) {
    if (!qIsFinite(speed) || speed <= 0.0)
        speed = 1.0;
    m_speed = qBound(0.1, speed, 8.0);
    if (m_timer != nullptr && m_timer->isActive())
        m_timer->setInterval(nextIntervalFor(m_lastFrameDelayMs));
}

int ClipPlayer::intervalMs() const {
    // 帧间隔 = 素材基准间隔 / 播放速率；至少 1ms。
    const double effectiveFps = qMax(0.1, m_fps * qMax(0.1, m_speed));
    return qMax(1, static_cast<int>(1000.0 / effectiveFps + 0.5));
}

int ClipPlayer::nextIntervalFor(int frameDelayMs) const {
    if (frameDelayMs > 0)
        return qMax(1, static_cast<int>(frameDelayMs / qMax(0.1, m_speed) + 0.5));
    return intervalMs();
}

void ClipPlayer::onTick() {
    if (m_state == nullptr)
        return;
    const bool perfOn = perfstats::enabled();
    auto state = m_state;
    QueuedFrame queued;
    bool hasFrame = false;
    bool hasFailed = false;
    bool finished = false;
    QString error;
    {
        std::lock_guard<std::mutex> lock(state->mutex);
        hasFailed = state->failed;
        error = state->error;
        if (!hasFailed) {
            if (!state->queue.empty()) {
                queued = state->queue.front();
                state->queue.pop_front();
                hasFrame = true;
            }
            finished = state->eof && state->queue.empty();
        }
    }
    state->cv.notify_all();
    if (perfOn && !hasFrame && !hasFailed && !finished)
        perfstats::note(QStringLiteral("webm.poll_empty"));

    if (hasFrame && !queued.image.isNull()) {
        m_lastFrameDelayMs = queued.delayMs;
        m_lastFrameIndex = m_frameIndex;
        if (m_frameCount > 0 && m_loop)
            m_frameIndex = (m_frameIndex + 1) % m_frameCount;
        else
            ++m_frameIndex;
        memdebug::bump(QStringLiteral("frames_cons"));
        const double consumeStart = perfOn ? perfstats::clock() : 0.0;
        emit frameReady(queued.image);
        if (perfOn)
            perfstats::time(QStringLiteral("webm.consume"),
                            perfstats::clock() - consumeStart);
    }
    if (hasFailed) {
        finishWorker();
        emit failed(error);
        return;
    }
    if (finished) {
        finishWorker();
        emit clipFinished();
        return;
    }
    if (hasFrame)
        m_timer->setInterval(nextIntervalFor(queued.delayMs));
}

}  // namespace pet
