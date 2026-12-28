#pragma once

#include <QList>
#include <QString>
#include <QStringList>

#include <atomic>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <thread>

class QObject;

namespace pet::guistall {

/// GUI 卡顿现场采样器（R63，移植旧版 `pet/gui_stall_sampler.py` 的观测语义）：
/// 仅在 perfstats 观测模式启用；后台线程按 ~50ms 周期把 GUI 当前活动/心跳
/// 摘要记入环形缓冲，jank 看门狗发现 >100ms 空窗时 dump 覆盖该窗口的样本。
/// C++ 不跨线程抓取 GUI 栈（不安全），改用 GUI 线程写入的活动面包屑 +
/// 后台心跳采样；冻结期间活动名保持不变，连续相同摘要仍压缩为一条。
constexpr int kSampleIntervalMs = 50;
constexpr int kRingCapacity = 240;
constexpr int kDumpThresholdMs = 150;

struct Sample {
    double timestamp = 0.0;
    QString summary;
};

double clock();

/// 设置 GUI 当前活动摘要（仅观测模式调用；线程安全）。
void setActivity(const QString &activity);
QString currentActivity();

class GuiStallSampler {
public:
    using SummaryProvider = std::function<QString()>;

    explicit GuiStallSampler(SummaryProvider provider = {}, int intervalMs = kSampleIntervalMs,
                             int capacity = kRingCapacity);
    ~GuiStallSampler();

    GuiStallSampler(const GuiStallSampler &) = delete;
    GuiStallSampler &operator=(const GuiStallSampler &) = delete;

    void start();
    void stop();
    bool running() const;

    void recordSample(double timestamp, const QString &summary);
    void recordNow();
    QList<Sample> samples() const;
    int capacity() const { return m_capacity; }
    void clear();

    /// 过滤覆盖 (now-gap-0.05s, now] 的样本并格式化为日志行（空 = 无样本）。
    QStringList dumpGapLines(double gapSeconds, double now) const;
    void dumpGap(double gapSeconds, double now) const;

private:
    void loop();

    SummaryProvider m_provider;
    int m_intervalMs;
    int m_capacity;
    mutable std::mutex m_mutex;
    QList<Sample> m_ring;
    std::thread m_thread;
    std::mutex m_waitMutex;
    std::condition_variable m_waitCv;
    std::atomic<bool> m_running{false};
    std::atomic<bool> m_stop{false};
};

/// 给窗口挂采样器（幂等）；窗口销毁或显式 detach 时停止后台线程。
void attach(QObject *window);
void detach();
bool attached();
/// 供 jank 看门狗调用：把最近一次大空窗的现场样本落日志。
void dumpGap(double gapSeconds);

}  // namespace pet::guistall
