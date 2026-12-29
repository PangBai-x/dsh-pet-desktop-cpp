#pragma once

/// 功能模块激活层（M4-T37，移植自旧版 `pet/features.py` + `pet/feature_activation.py`）：
/// - 清单：13 个模块（8 个 pinned 恒激活，5 个可停用），硬依赖 requires；
/// - 配置块 `feature_activation: {"version": 1, "enabled": [...]}`：
///   新装默认纯核心（空集）、升级继承 MIGRATION_BASELINE、损坏保留原数据并按全基线运行；
///   快照保存**归一化后的用户选择原样**（M4-T95：不加 pinned、不替用户补齐前置）；
/// - 进程级快照 `decide_and_freeze` 启动时判定一次，保存设置/外部配置热重载时
///   经 `updateSnapshotFromConfig` 原地更新，`isActive` 立即反映新配置（无需重启），
///   未冻结时（测试/工具）恒 true；pinned 与不在清单中的 id 恒 true；
///   可停用模块 = 快照里有 ∧ 硬依赖全满足（旧版 `features.py::resolve_dependencies`
///   的 `active` 口径：缺前置进 blocked 不可用，**启用 A 不等于替用户启用 B**）。
#include <QHash>
#include <QJsonObject>
#include <QJsonValue>
#include <QList>
#include <QMap>
#include <QString>
#include <QStringList>

namespace pet::featureactivation {

struct FeatureSpec {
    QString id;
    QString name;
    QString desc;
    QString category;
    QStringList hardRequires;
    QStringList entryNames;
    QStringList searchAliases;
    bool pinned = false;
    bool needsNetwork = false;
    bool needsBrain = false;     ///< 对接 DSH 大脑（功能页徽标「对接」）
    bool needsPaid = false;      ///< 可能要花钱/凭据
    bool needsExternalProcess = false;  ///< 会拉起外部程序
};

const QList<FeatureSpec> &features();
/// 升级安装继承的基线（MIGRATION_BASELINE）。
QStringList baseline();
/// 归一化启用集合：合法返回 valid=true 并输出 unknown；损坏（非数组/含非字符串/非对象）valid=false。
struct Normalized {
    bool valid = false;
    QStringList enabled;
    QStringList unknown;
};
Normalized normalizeEnabled(const QJsonValue &raw);
/// 按硬依赖解算「可运行集合」（旧版 `features.py::resolve_dependencies` 的 `active`）：
/// requested = 归一化已知 id（保序去重）；satisfied = requested ∪ pinned；
/// 任一硬依赖不在 satisfied 里的模块进 blocked 不计入 active——**不替用户启用前置**
/// （启用 A 依赖 B ≠ 自动启用 B；A 仍不可用，直到用户自己也勾了 B）。
struct DependencyResolution {
    QStringList active;
    /// 模块 id → 缺失的**直接**硬依赖 id（功能页「依赖提示小字」用，旧版 blocked 口径）。
    QHash<QString, QStringList> blocked;
};
DependencyResolution resolveDependenciesDetailed(const QStringList &enabled);
QStringList resolveDependencies(const QStringList &enabled);

/// 启动早期判定并冻结本次运行快照（不主动写盘，随下一次自然配置保存落盘）。
/// 快照 = 用户启用集原样（新装空集 / 升级 baseline / 损坏保守 baseline）。
QStringList decideAndFreeze(const QString &dataDir, const QJsonValue &raw);
/// 本次运行冻结的启用集合；未冻结返回 false（测试/工具/独立设置进程）。
bool snapshot(QStringList *out);
/// 运行期热更新快照（保存设置 / 外部配置重载后调用）：按配置块重新解算启用集，
/// 使 `isActive` 与各运行门控立即生效，无需重启桌宠。未冻结时不做任何事返回 false。
/// 配置块缺失（null/undefined）保持当前快照；损坏值按保守基线（与启动判定一致）。
/// 返回快照是否发生变化。
bool updateSnapshotFromConfig(const QJsonValue &rawActivation);
/// 给独立设置进程透传本次冻结快照的环境变量值（逗号分隔排序）；未冻结返回 false。
/// 冻结为空集时返回 true 并写占位串 `__pure_core__`（Windows 环境变量不支持空值，
/// 与「未设置」仍可区分；解析端把未知占位当空集）。
bool snapshotEnvValue(QString *out);
/// 独立设置进程冻结（旧版 freeze_for_settings_process）：按主 cpp-config.json 的
/// 「下次启动」集合冻结快照；盘上未判定时优先读环境变量 DSH_PET_FEATURE_SNAPSHOT
/// （主进程透传），否则与本进程同一套新装/升级判定；值损坏保守按基线。
/// 只读、不写盘。
void freezeForSettingsProcess(const QString &dataDir);
/// 环境变量名（主进程拉起独立设置进程时透传）。
QString envFeatureSnapshotName();
/// 功能页「下次启动」预览（旧版 pending_enabled）：盘上合法值优先；未判定时
/// 跟随本进程冻结快照；未冻结才回落迁移基线。与 isActive 投影同源。
QStringList pendingEnabled(const QJsonValue &rawActivation);
/// 测试专用：解除冻结，恢复 isActive 恒 true 的默认态。
void resetForTests();
/// 本次运行该模块是否可用：清单外 id 恒 true；未冻结恒 true；pinned 恒 true；
/// 其余 = `resolveDependencies(snapshot).contains(id)`（快照 ∧ 硬依赖满足）。
bool isActive(const QString &featureId);

/// 运行期门控汇总（M4-T38）：模块停用后运行时零活动（旧版「未激活零活动」口径）。
/// 只读已冻结快照；未冻结（测试/工具）恒 true。
struct RuntimeGates {
    bool vision = true;         ///< 看看屏幕 / 截图提问：热键注册与回调、识屏管线入口
    bool fileInterpret = true;  ///< 拖文件解读：拖入只留吃动画与统计，不询问不解读
    bool proactive = true;      ///< 主动识屏：观察器不启动（暂停）
    bool agentLink = true;      ///< Agent 联动：监视器不启动
    bool live = true;           ///< 直播弹幕：轮询器不启动（另受 DSH 启用双闸）
};
RuntimeGates runtimeGates();
/// 过滤全局热键绑定：vision 停用丢 look_screen/screen_capture；voice_input 停用丢三个语音键。
QMap<QString, QString> filterHotkeyBindings(const QMap<QString, QString> &bindings);
/// live 轮询双闸：live 模块激活 ∧ DSH 启用（旧版 `_live_relay_wanted`）。
bool liveRelayWanted(bool dshEnabled);
/// 生成写入配置的 `feature_activation` 块（校验后整值提交）：只存归一化后的用户选择
/// （未知 id 丢弃、去重；pinned 与前置不代写，与旧版 `write_enabled` 同口径）。
QJsonObject makeActivationBlock(const QStringList &enabled);
/// 功能页保存用：同 makeActivationBlock，但把盘上已有的未知模块 ID 原样保留在
/// 启用集末尾（旧版 FeaturesPage.write_to_config；降级/再升级恢复场景）。
QJsonObject makeActivationBlockWithUnknown(const QStringList &enabled,
                                           const QStringList &unknown);

}  // namespace pet::featureactivation
