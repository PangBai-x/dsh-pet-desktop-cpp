#pragma once

/// 统一 Agent 事件载荷有界裁剪（M4-T139，逐项移植旧版
/// `pet/agent_event_protocol.py` 的 `bounded_data` / `bounded_record` 口径）。
///
/// 为什么需要：上游桥接/自定义 Agent 的事件记录里可能带超大正文（工具输出、
/// 附件文本等），直接整条进入 UI/告警/模型可用性追踪会放大内存与渲染开销。
/// 旧版把「统一语义层」的 data 压进 16KB：只裁内容侧，语义键（判决/错误码/
/// 错误消息/身份 ID/工具枚举）永不截断、永不删除；语义字段自身超预算则
/// 明确拒收（返回 nullopt），绝不输出被剪坏的语义值。
#include <QJsonObject>
#include <QJsonValue>
#include <QString>

#include <optional>

namespace pet::agentevent {

inline constexpr int kMaxDataBytes = 16 * 1024;
inline constexpr int kMaxStringChars = 2000;
inline constexpr int kMinContentStringChars = 64;
inline constexpr int kMinContentItems = 8;
inline constexpr int kDefaultItemLimit = 128;
inline constexpr int kMaxContentDepth = 5;
inline constexpr int kMaxSemanticDepth = 12;
inline constexpr int kMaxContentKeyChars = 120;

/// 语义键（大小写不敏感）：值承载控制流 / 错误语义 / 身份，不参与内容裁切。
bool isSemanticKey(const QString &key);

/// 把任意事件负载压进 kMaxDataBytes（按 UTF-8 JSON 字节），只裁内容不动语义。
/// 返回 nullopt = 语义字段本身超过预算（调用方应拒收该语义负载）。
std::optional<QJsonObject> boundedData(const QJsonObject &value);

/// 记录边界裁剪：信封字段（schema/ts/source/agent*/project*/session*/turn/
/// step/event/type/callId/requestId）原样保留，其余字段作为 payload 走
/// `boundedData`，再把裁剪后的字段平铺回记录（结构不变）。语义超预算返回
/// nullopt（调用方跳过语义消费，状态机仍按原始记录推进）。
std::optional<QJsonObject> boundedRecord(const QJsonObject &record);

}  // namespace pet::agentevent
