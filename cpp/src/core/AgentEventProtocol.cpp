#include "core/AgentEventProtocol.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QList>
#include <QPair>
#include <QSet>

#include <algorithm>
#include <cmath>

namespace pet::agentevent {

namespace {

/// 与旧版 `SEMANTIC_KEYS` 逐项对齐（小写比较）。
const QSet<QString> &semanticKeys()
{
    static const QSet<QString> keys = {
        // 判决 / 状态
        QStringLiteral("ok"), QStringLiteral("timeout"), QStringLiteral("retryexhausted"),
        QStringLiteral("retries"), QStringLiteral("retry"),
        QStringLiteral("consecutiveretrycount"), QStringLiteral("failuretype"),
        QStringLiteral("errorkind"), QStringLiteral("evidencestatus"), QStringLiteral("status"),
        QStringLiteral("kind"), QStringLiteral("outcome"), QStringLiteral("decision"),
        QStringLiteral("phase"), QStringLiteral("operation"), QStringLiteral("action"),
        QStringLiteral("state"),
        // 错误码 / 消息（正则消费者）
        QStringLiteral("code"), QStringLiteral("errorcode"), QStringLiteral("errormessage"),
        QStringLiteral("errortext"), QStringLiteral("message"), QStringLiteral("failure"),
        // 身份（字符串相等配对）
        QStringLiteral("sessionid"), QStringLiteral("session_id"), QStringLiteral("projectid"),
        QStringLiteral("project_id"), QStringLiteral("callid"), QStringLiteral("call_id"),
        QStringLiteral("requestid"), QStringLiteral("request_id"), QStringLiteral("rpcid"),
        QStringLiteral("rpc_id"), QStringLiteral("approvalid"), QStringLiteral("approval_id"),
        QStringLiteral("questionrpcid"), QStringLiteral("agentid"), QStringLiteral("agent_id"),
        QStringLiteral("agent_key"), QStringLiteral("sessionname"),
        QStringLiteral("projectname"),
        // 工具 / 来源枚举
        QStringLiteral("tool"), QStringLiteral("toolname"), QStringLiteral("name"),
        QStringLiteral("provider"), QStringLiteral("model"), QStringLiteral("type"),
        QStringLiteral("event"), QStringLiteral("agent"), QStringLiteral("count"),
    };
    return keys;
}

/// 记录信封字段（与旧版 `AgentEvent.from_record` 的 excluded 清单逐项对齐）。
const QSet<QString> &envelopeKeys()
{
    static const QSet<QString> keys = {
        QStringLiteral("schema"), QStringLiteral("ts"), QStringLiteral("timestamp"),
        QStringLiteral("source"), QStringLiteral("agent"), QStringLiteral("agentName"),
        QStringLiteral("agent_name"), QStringLiteral("projectId"), QStringLiteral("project_id"),
        QStringLiteral("projectName"), QStringLiteral("project_name"), QStringLiteral("sessionId"),
        QStringLiteral("session_id"), QStringLiteral("sessionName"), QStringLiteral("session_name"),
        QStringLiteral("turn"), QStringLiteral("step"), QStringLiteral("event"),
        QStringLiteral("type"), QStringLiteral("callId"), QStringLiteral("call_id"),
        QStringLiteral("requestId"), QStringLiteral("request_id"),
    };
    return keys;
}

/// 按 Unicode 码点截断（旧版 str[:n] 口径）；不把代理对切半。
QString truncateChars(const QString &text, int maxChars)
{
    if (maxChars < 0)
        return QString();
    if (text.size() <= maxChars)
        return text;
    int chars = 0;
    int index = 0;
    while (index < text.size() && chars < maxChars) {
        if (text.at(index).isHighSurrogate() && index + 1 < text.size()
            && text.at(index + 1).isLowSurrogate())
            index += 2;
        else
            index += 1;
        ++chars;
    }
    return text.left(index);
}

qsizetype encodedSize(const QJsonObject &object)
{
    return QJsonDocument(object).toJson(QJsonDocument::Compact).size();
}

qsizetype encodedValueSize(const QJsonValue &value)
{
    const QByteArray raw =
        QJsonDocument(QJsonArray{value}).toJson(QJsonDocument::Compact);
    return qMax<qsizetype>(0, raw.size() - 2);  // 去掉数组方括号
}

/// 递归收口：内容侧剪裁，语义侧原样。
struct Bounder {
    bool semanticOverflow = false;

    QJsonValue bound(const QJsonValue &value, int depth, int strCap, int itemLimit,
                     bool semantic) const
    {
        if (semantic) {
            if (!value.isObject() && !value.isArray())
                return semanticLeaf(value);
            if (depth > kMaxSemanticDepth) {
                const_cast<Bounder *>(this)->semanticOverflow = true;
                return QJsonValue();
            }
        } else if (depth > kMaxContentDepth) {
            return QStringLiteral("[truncated]");
        }

        if (value.isString()) {
            const QString text = value.toString();
            return text.size() <= strCap ? text : truncateChars(text, strCap);
        }
        if (value.isNull() || value.isBool() || value.isDouble() || value.isUndefined())
            return value;
        if (value.isObject()) {
            const QJsonObject source = value.toObject();
            QJsonObject out;
            if (semantic) {
                for (auto it = source.constBegin(); it != source.constEnd(); ++it) {
                    out.insert(it.key(),
                               bound(it.value(), depth + 1, strCap, itemLimit, true));
                    if (semanticOverflow)
                        return QJsonValue();
                }
                return out;
            }
            const int quota = qMax(kMinContentItems, itemLimit);
            int contentSeen = 0;
            for (auto it = source.constBegin(); it != source.constEnd(); ++it) {
                const bool childSemantic = isSemanticKey(it.key());
                if (!childSemantic) {
                    if (contentSeen >= quota)
                        continue;
                    ++contentSeen;
                }
                const QString key = truncateChars(it.key(), kMaxContentKeyChars);
                out.insert(key,
                           bound(it.value(), depth + 1, strCap, itemLimit, childSemantic));
                if (semanticOverflow)
                    return QJsonValue();
            }
            return out;
        }
        if (value.isArray()) {
            const QJsonArray source = value.toArray();
            QJsonArray out;
            const int limit =
                semantic ? source.size() : qMin(source.size(), qMax(kMinContentItems, itemLimit));
            for (int i = 0; i < limit; ++i) {
                out.append(bound(source.at(i), depth + 1, strCap, itemLimit, semantic));
                if (semanticOverflow)
                    return QJsonValue();
            }
            return out;
        }
        return semanticLeaf(value);
    }

    static QJsonValue semanticLeaf(const QJsonValue &value)
    {
        if (value.isNull() || value.isString() || value.isBool() || value.isDouble()
            || value.isUndefined())
            return value;
        return QJsonValue();  // JSON 值域无其它类型；防御性收敛
    }
};

}  // namespace

bool isSemanticKey(const QString &key)
{
    return semanticKeys().contains(key.trimmed().toLower());
}

std::optional<QJsonObject> boundedData(const QJsonObject &value)
{
    Bounder bounder;
    const QJsonValue initial = bounder.bound(value, 0, kMaxStringChars, kDefaultItemLimit, false);
    if (bounder.semanticOverflow || !initial.isObject())
        return std::nullopt;
    QJsonObject raw = initial.toObject();
    qsizetype size = encodedSize(raw);

    int cap = kMaxStringChars;
    while (size > kMaxDataBytes && cap > kMinContentStringChars) {
        qint64 target = static_cast<qint64>(cap) * kMaxDataBytes / qMax<qsizetype>(1, size);
        if (target >= cap)
            target = cap / 2;
        cap = qMax(kMinContentStringChars, static_cast<int>(target));
        Bounder next;
        const QJsonValue reduced = next.bound(value, 0, cap, kDefaultItemLimit, false);
        if (next.semanticOverflow || !reduced.isObject())
            return std::nullopt;
        raw = reduced.toObject();
        size = encodedSize(raw);
    }

    int limit = kDefaultItemLimit;
    while (size > kMaxDataBytes && limit > kMinContentItems) {
        limit = qMax(kMinContentItems, limit / 2);
        Bounder next;
        const QJsonValue reduced = next.bound(value, 0, cap, limit, false);
        if (next.semanticOverflow || !reduced.isObject())
            return std::nullopt;
        raw = reduced.toObject();
        size = encodedSize(raw);
    }

    if (size > kMaxDataBytes) {
        QList<QPair<qsizetype, QString>> ranked;
        ranked.reserve(raw.size());
        for (auto it = raw.constBegin(); it != raw.constEnd(); ++it)
            ranked.append({encodedValueSize(it.value()), it.key()});
        std::stable_sort(ranked.begin(), ranked.end(),
                         [](const auto &a, const auto &b) { return a.first > b.first; });
        for (const auto &entry : ranked) {
            if (size <= kMaxDataBytes)
                break;
            if (isSemanticKey(entry.second))
                continue;  // 丢语义键等于把失败变成功/身份错配，宁可拒收
            raw.remove(entry.second);
            size = encodedSize(raw);
        }
    }
    if (size > kMaxDataBytes)
        return std::nullopt;
    return raw;
}

std::optional<QJsonObject> boundedRecord(const QJsonObject &record)
{
    QJsonObject envelope;
    QJsonObject payload;
    for (auto it = record.constBegin(); it != record.constEnd(); ++it) {
        if (envelopeKeys().contains(it.key()))
            envelope.insert(it.key(), it.value());
        else
            payload.insert(it.key(), it.value());
    }
    if (payload.isEmpty())
        return record;
    const std::optional<QJsonObject> bounded = boundedData(payload);
    if (!bounded.has_value())
        return std::nullopt;
    QJsonObject out = envelope;
    for (auto it = bounded->constBegin(); it != bounded->constEnd(); ++it)
        out.insert(it.key(), it.value());
    return out;
}

}  // namespace pet::agentevent
