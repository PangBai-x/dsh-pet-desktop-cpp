#include "core/FrameSeqClip.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <cmath>
#include <limits>

namespace pet::media {

namespace {

/// 读 meta.json；缺失 / 损坏 / 非对象按空对象处理（旧版 FrameSeqClip：缺 meta
/// 走默认 24fps + 目录 glob 兜底，绝不因元数据缺失拒绝旧产物或转换中断目录）。
QJsonObject readMetaSoft(const QString &dir) {
    QFile file(QDir(dir).filePath(QStringLiteral("meta.json")));
    if (!file.open(QIODevice::ReadOnly))
        return {};
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    return doc.isObject() ? doc.object() : QJsonObject();
}

}  // namespace

bool FrameSeqClip::open(const QString &clipDir, QString *error) {
    close();
    if (clipDir.isEmpty() || !QDir(clipDir).exists()) {
        if (error)
            *error = QStringLiteral("帧序列目录不存在：%1").arg(clipDir);
        return false;
    }
    const QJsonObject meta = readMetaSoft(clipDir);
    // fps：meta.fps 必须为正有限数，否则回退默认 24fps（旧版 DEFAULT_FPS）。
    double fps = 24.0;
    const QJsonValue fpsVal = meta.value(QStringLiteral("fps"));
    if (fpsVal.isDouble() && std::isfinite(fpsVal.toDouble()) && fpsVal.toDouble() > 0.0)
        fps = fpsVal.toDouble();
    // 帧数：meta.frames 必须是正整数才当权威（与旧版 `type(frames) is int and > 0`
    // 同口径）；缺失/非法（旧产物、转换中断）才 glob `f_*.webp` 一次兜底。
    m_framePaths.clear();
    const QJsonValue framesVal = meta.value(QStringLiteral("frames"));
    const double framesDouble = framesVal.isDouble() ? framesVal.toDouble() : 0.0;
    if (framesVal.isDouble() && std::isfinite(framesDouble) && framesDouble >= 1.0
        && std::floor(framesDouble) == framesDouble
        && framesDouble <= static_cast<double>(std::numeric_limits<int>::max())) {
        const int declared = static_cast<int>(framesDouble);
        m_framePaths.reserve(declared);
        // 逐帧按编号现推并核对文件存在（连续帧闸门；缺失即失败关闭）。
        for (int i = 1; i <= declared; ++i) {
            const QString path = QDir(clipDir).filePath(
                QStringLiteral("f_%1.webp").arg(i, 4, 10, QLatin1Char('0')));
            if (!QFileInfo::exists(path)) {
                if (error)
                    *error = QStringLiteral("帧序列缺帧：%1").arg(path);
                close();
                return false;
            }
            m_framePaths.append(path);
        }
    } else {
        const QFileInfoList infos = QDir(clipDir).entryInfoList(
            QStringList{QStringLiteral("f_*.webp")}, QDir::Files, QDir::Name);
        for (const QFileInfo &info : infos)
            m_framePaths.append(info.absoluteFilePath());
        if (m_framePaths.isEmpty()) {
            if (error)
                *error = QStringLiteral("帧序列为空：%1").arg(clipDir);
            close();
            return false;
        }
    }
    const int declared = m_framePaths.size();
    m_dir = clipDir;
    m_frameCount = declared;
    m_index = 0;
    m_info = ClipInfo();
    m_info.fps = fps;
    m_info.durationSeconds = declared / m_info.fps;
    m_info.frameCount = declared;
    m_info.hasAlpha = true;
    m_info.codec = QStringLiteral("lossless-webp");
    // 画布优先取 meta.canvas；缺失时从首帧读。
    const QJsonValue canvas = meta.value(QStringLiteral("canvas"));
    if (canvas.isArray() && canvas.toArray().size() == 2) {
        m_info.width = canvas.toArray().at(0).toInt();
        m_info.height = canvas.toArray().at(1).toInt();
    }
    QImage first;
    if (decodeNext(&first)) {
        m_info.width = first.width();
        m_info.height = first.height();
        m_info.hasAlpha = first.hasAlphaChannel();
    }
    m_index = 0;
    return true;
}

void FrameSeqClip::close() {
    m_dir.clear();
    m_framePaths.clear();
    m_frameCount = 0;
    m_index = 0;
    m_info = ClipInfo();
}

bool FrameSeqClip::decodeNext(QImage *out) {
    if (out == nullptr || m_index >= m_frameCount)
        return false;
    QImageReader reader(m_framePaths.at(m_index));
    reader.setAutoTransform(false);
    QImage frame = reader.read();
    if (frame.isNull())
        return false;
    if (frame.format() != QImage::Format_RGBA8888)
        frame = frame.convertToFormat(QImage::Format_RGBA8888);
    ++m_index;
    *out = frame;
    return true;
}

bool FrameSeqClip::rewind() {
    if (m_frameCount <= 0)
        return false;
    m_index = 0;
    return true;
}

}  // namespace pet::media
