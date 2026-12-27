#pragma once

#include <QByteArray>
#include <QObject>
#include <QString>

class QNetworkAccessManager;
class QNetworkReply;
class QTimer;

namespace pet {

/// 旧版 `pet/voice/self_talk.py` 的可选自建情绪音色服务覆盖链（R42）。
/// 仅当环境变量 `DSH_PET_TTS_URL` 给出地址时启用：先 GET `/health`，再 POST `/tts`
/// `{"text": ..., "voice": pickVoice(text)}`；产物按经典文本缓存
/// `<cacheDir>/self_talk_voice/<md5前16位>.wav` 原子落盘（与外部产出脚本同路径，不浪费老缓存）。
/// 服务不在线时由 AppController 落回本地 edge 合成链（旧版 issue #305 口径：不许静默收工）。
class LocalEmotionTts : public QObject {
    Q_OBJECT

public:
    explicit LocalEmotionTts(QObject *parent = nullptr);
    ~LocalEmotionTts() override;

    static QString defaultEndpoint();
    static QString envEndpoint();
    /// 按台词口吻挑参照声线；同一句话永远同一个结果（对齐旧版 pick_voice）。
    static QString pickVoice(const QString &text);
    static QByteArray buildTtsBody(const QString &text);
    /// 非空且 wav 头部声明长度自洽（拒绝强杀留下的 0 字节 / 半截文件）。
    static bool hasPlayableAudio(const QString &path);
    /// 原子落盘到经典文本缓存路径（同目录 `.tmp-` 临时文件 + 换名；残片不上账）。
    static bool publishWav(const QString &cacheDir, const QString &text,
                           const QByteArray &audio, QString *error = nullptr);

    bool isBusy() const { return m_phase != Phase::Idle; }
    void cancel();

    /// 只探测 `/health`；结论经 healthChecked 信号回传。
    bool checkEndpoint(const QString &endpoint, int timeoutMs = 1500);
    /// 探测 + 合成一句；结论经 result 信号回传，healthChecked 也会回传探测结果。
    bool synthesize(const QString &endpoint, const QString &text, const QString &cacheDir);

signals:
    void healthChecked(bool ready, const QString &endpoint);
    void result(bool ok, const QString &text, const QString &audioPath, const QString &message);

private slots:
    void onReplyFinished();
    void onTimeout();

private:
    enum class Phase { Idle, Health, Synth };

    void clearRequest();
    void finishSynth(bool ok, const QString &text, const QString &audioPath,
                     const QString &message);
    QString normalizeEndpoint(const QString &endpoint) const;

    QNetworkAccessManager *m_nam = nullptr;
    QNetworkReply *m_reply = nullptr;
    QTimer *m_timer = nullptr;
    Phase m_phase = Phase::Idle;
    QString m_endpoint;
    QString m_text;
    QString m_cacheDir;
    bool m_healthOnly = false;
    int m_timeoutMs = 1500;
};

}  // namespace pet
