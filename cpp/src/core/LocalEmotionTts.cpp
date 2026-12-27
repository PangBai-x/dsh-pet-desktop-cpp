#include "core/LocalEmotionTts.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QThread>
#include <QTimer>
#include <QUuid>
#include <QUrl>

#include "core/SelfTalkVoice.h"

namespace pet {

namespace {

constexpr int kFamilySize = 8;
constexpr int kPublishRetries = 4;
constexpr int kPublishRetryDelayMs = 30;

bool containsAny(const QString &text, const QStringList &hints) {
    for (const QString &hint : hints) {
        if (text.contains(hint))
            return true;
    }
    return false;
}

quint32 md5LastHexNibble(const QString &text) {
    const QByteArray digest =
        QCryptographicHash::hash(text.toUtf8(), QCryptographicHash::Md5).toHex();
    if (digest.isEmpty())
        return 0;
    bool ok = false;
    const quint32 value = QString::fromLatin1(digest.right(1)).toUInt(&ok, 16);
    return ok ? value : 0;
}

}  // namespace

QString LocalEmotionTts::defaultEndpoint() {
    return QStringLiteral("http://127.0.0.1:9880");
}

QString LocalEmotionTts::envEndpoint() {
    return qEnvironmentVariable("DSH_PET_TTS_URL").trimmed();
}

QString LocalEmotionTts::pickVoice(const QString &text) {
    const QString stripped = text.trimmed();
    static const QHash<QString, QString> known = {
        {QStringLiteral("好女孩……"), QStringLiteral("happy-06")},
        {QStringLiteral("好模型……"), QStringLiteral("neutral-01")},
        {QStringLiteral("欧鲸鲸……"), QStringLiteral("happy-08")},
        {QStringLiteral("今天也要认真工作呀。"), QStringLiteral("happy-01")},
        {QStringLiteral("再陪你一会儿。"), QStringLiteral("sad-03")},
    };
    if (known.contains(stripped))
        return known.value(stripped);

    static const QStringList sadHints = {
        QStringLiteral("晚安"), QStringLiteral("陪你"), QStringLiteral("想你"),
        QStringLiteral("累了"), QStringLiteral("难过"), QStringLiteral("对不起"),
        QStringLiteral("再见"),
    };
    static const QStringList angryHints = {
        QStringLiteral("哼"), QStringLiteral("讨厌"), QStringLiteral("才不"),
        QStringLiteral("生气"), QStringLiteral("喂！"), QStringLiteral("别闹"),
    };
    static const QStringList happyHints = {
        QStringLiteral("啦"), QStringLiteral("呀"), QStringLiteral("吧"),
        QStringLiteral("～"), QStringLiteral("~"), QStringLiteral("加油"),
        QStringLiteral("真棒"), QStringLiteral("好耶"),
    };

    QString family;
    if (containsAny(stripped, sadHints))
        family = QStringLiteral("sad");
    else if (containsAny(stripped, angryHints))
        family = QStringLiteral("angry");
    else if (stripped.endsWith(QStringLiteral("！")) || stripped.endsWith(QLatin1Char('!'))
             || containsAny(stripped, happyHints))
        family = QStringLiteral("happy");
    else
        family = QStringLiteral("neutral");

    const int slot = static_cast<int>(md5LastHexNibble(stripped) % kFamilySize) + 1;
    return QStringLiteral("%1-%2").arg(family, QString::number(slot).rightJustified(2, QLatin1Char('0')));
}

QByteArray LocalEmotionTts::buildTtsBody(const QString &text) {
    QJsonObject payload;
    payload.insert(QStringLiteral("text"), text);
    payload.insert(QStringLiteral("voice"), pickVoice(text));
    return QJsonDocument(payload).toJson(QJsonDocument::Compact);
}

bool LocalEmotionTts::hasPlayableAudio(const QString &path) {
    const QFileInfo info(path);
    if (!info.isFile() || info.size() <= 0)
        return false;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return false;
    const QByteArray header = file.read(12);
    if (header.size() < 12 || !header.startsWith("RIFF") || header.mid(8, 4) != "WAVE")
        return true;  // 非 wav（如 mp3）靠原子换名保证完整，只判非空
    const quint32 declared = static_cast<quint32>(header.at(4))
                             | (static_cast<quint32>(header.at(5)) << 8)
                             | (static_cast<quint32>(header.at(6)) << 16)
                             | (static_cast<quint32>(header.at(7)) << 24);
    return static_cast<qint64>(info.size()) >= static_cast<qint64>(declared) + 8;
}

bool LocalEmotionTts::publishWav(const QString &cacheDir, const QString &text,
                                 const QByteArray &audio, QString *error) {
    const QString target = selftalkvoice::classicCachePath(cacheDir, text, QStringLiteral("wav"));
    if (target.isEmpty()) {
        if (error)
            *error = QStringLiteral("缓存路径为空");
        return false;
    }
    const QFileInfo targetInfo(target);
    if (!QDir().mkpath(targetInfo.absolutePath())) {
        if (error)
            *error = QStringLiteral("无法创建语音缓存目录：") + targetInfo.absolutePath();
        return false;
    }
    const QString temp = targetInfo.absolutePath() + QLatin1String("/.tmp-")
                         + QUuid::createUuid().toString(QUuid::Id128).left(12)
                         + QLatin1String(".wav");
    QFile file(temp);
    auto discard = [&temp]() { QFile::remove(temp); };
    if (!file.open(QIODevice::WriteOnly) || file.write(audio) != audio.size()) {
        file.close();
        discard();
        if (error)
            *error = QStringLiteral("写入临时音频失败");
        return false;
    }
    file.close();
    if (!hasPlayableAudio(temp)) {
        discard();
        if (error)
            *error = QStringLiteral("合成结果为空或 wav 残片");
        return false;
    }
    for (int attempt = 1; attempt <= kPublishRetries; ++attempt) {
        if (QFile::rename(temp, target))
            return true;  // 成功：temp 已不存在
        // Windows 上目标存在或被播放器短时占用时换名会失败；只在冲突时移除旧目标再换名，
        // 剩余残片由上面的 discard 清理，不会把新写入的半截文件留在最终路径上。
        if (QFileInfo::exists(target) && QFile::remove(target)) {
            if (QFile::rename(temp, target))
                return true;
        }
        if (attempt < kPublishRetries)
            QThread::msleep(kPublishRetryDelayMs);
    }
    discard();
    if (error)
        *error = QStringLiteral("音频换名失败（目标可能被播放器占用）：") + target;
    return false;
}

LocalEmotionTts::LocalEmotionTts(QObject *parent)
    : QObject(parent),     m_nam(new QNetworkAccessManager(this)), m_timer(new QTimer(this)) {
    m_nam->setProxy(QNetworkProxy::NoProxy);  // 本机服务不走系统代理
    m_timer->setSingleShot(true);
    connect(m_timer, &QTimer::timeout, this, &LocalEmotionTts::onTimeout);
}

LocalEmotionTts::~LocalEmotionTts() {
    cancel();
}

QString LocalEmotionTts::normalizeEndpoint(const QString &endpoint) const {
    QString value = endpoint.trimmed();
    while (value.endsWith(QLatin1Char('/')))
        value.chop(1);
    return value;
}

void LocalEmotionTts::clearRequest() {
    m_timer->stop();
    if (m_reply != nullptr) {
        disconnect(m_reply, nullptr, this, nullptr);
        m_reply->abort();
        m_reply->deleteLater();
        m_reply = nullptr;
    }
    m_phase = Phase::Idle;
    m_text.clear();
    m_cacheDir.clear();
    m_healthOnly = false;
}

void LocalEmotionTts::cancel() {
    clearRequest();
}

bool LocalEmotionTts::checkEndpoint(const QString &endpoint, int timeoutMs) {
    if (isBusy())
        return false;
    QString normalized = normalizeEndpoint(endpoint);
    if (normalized.isEmpty())
        return false;
    m_endpoint = normalized;
    m_timeoutMs = qMax(100, timeoutMs);
    m_healthOnly = true;
    m_phase = Phase::Health;

    QNetworkRequest req(QUrl(normalized + QStringLiteral("/health")));
    req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    req.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
    req.setTransferTimeout(m_timeoutMs);
    m_reply = m_nam->get(req);
    connect(m_reply, &QNetworkReply::finished, this, &LocalEmotionTts::onReplyFinished);
    m_timer->start(m_timeoutMs + 500);
    return true;
}

bool LocalEmotionTts::synthesize(const QString &endpoint, const QString &text,
                                 const QString &cacheDir) {
    if (isBusy() || text.trimmed().isEmpty())
        return false;
    QString normalized = normalizeEndpoint(endpoint);
    if (normalized.isEmpty())
        return false;
    m_endpoint = normalized;
    m_text = text.trimmed();
    m_cacheDir = cacheDir;
    m_timeoutMs = 300000;  // 旧版 SYNTH_TIMEOUT = 300s（自建服务可能很慢）
    m_healthOnly = false;
    m_phase = Phase::Health;

    QNetworkRequest health(QUrl(normalized + QStringLiteral("/health")));
    health.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
    health.setTransferTimeout(1500);
    m_reply = m_nam->get(health);
    connect(m_reply, &QNetworkReply::finished, this, &LocalEmotionTts::onReplyFinished);
    m_timer->start(2000);
    return true;
}

void LocalEmotionTts::onReplyFinished() {
    if (m_reply == nullptr)
        return;
    QNetworkReply *reply = m_reply;
    const Phase phase = m_phase;
    const bool healthOnly = m_healthOnly;
    const QString endpoint = m_endpoint;
    const QString text = m_text;
    const QString cacheDir = m_cacheDir;
    const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QByteArray body = reply->error() == QNetworkReply::NoError ? reply->readAll() : QByteArray();
    const QString errorText = reply->errorString();
    clearRequest();

    if (phase == Phase::Health) {
        bool ready = false;
        if (httpStatus >= 200 && httpStatus < 300 && !body.isEmpty()) {
            const QJsonObject health = QJsonDocument::fromJson(body).object();
            ready = health.value(QStringLiteral("ok")).toBool();
        }
        emit healthChecked(ready, endpoint);
        if (!ready) {
            if (healthOnly)
                return;
            finishSynth(false, text, QString(), QStringLiteral("本地服务 /health 不可用：") + errorText);
            return;
        }
        if (healthOnly)
            return;

        m_phase = Phase::Synth;
        m_endpoint = endpoint;
        m_text = text;
        m_cacheDir = cacheDir;
        QNetworkRequest req(QUrl(endpoint + QStringLiteral("/tts")));
        req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
        req.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
        req.setTransferTimeout(m_timeoutMs);
        m_reply = m_nam->post(req, buildTtsBody(text));
        connect(m_reply, &QNetworkReply::finished, this, &LocalEmotionTts::onReplyFinished);
        m_timer->start(m_timeoutMs + 500);
        return;
    }

    if (httpStatus < 200 || httpStatus >= 300 || body.isEmpty()) {
        finishSynth(false, text, QString(),
                    QStringLiteral("本地服务 /tts 失败（HTTP %1）：%2").arg(httpStatus).arg(errorText));
        return;
    }
    QString publishError;
    if (!publishWav(cacheDir, text, body, &publishError)) {
        finishSynth(false, text, QString(), publishError);
        return;
    }
    finishSynth(true, text,
                selftalkvoice::classicCachePath(cacheDir, text, QStringLiteral("wav")), QString());
}

void LocalEmotionTts::onTimeout() {
    if (m_reply == nullptr)
        return;
    const QString text = m_text;
    const bool healthOnly = m_healthOnly;
    const QString endpoint = m_endpoint;
    clearRequest();
    if (healthOnly)
        emit healthChecked(false, endpoint);
    else
        finishSynth(false, text, QString(), QStringLiteral("本地情绪音色服务超时"));
}

void LocalEmotionTts::finishSynth(bool ok, const QString &text, const QString &audioPath,
                                  const QString &message) {
    emit result(ok, text, audioPath, message);
}

}  // namespace pet
