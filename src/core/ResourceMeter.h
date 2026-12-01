#pragma once

#include <QElapsedTimer>
#include <QString>
#include <QtGlobal>

namespace scrism {

// A snapshot of what Scrism and its scrcpy children cost. Reading it costs a few small
// /proc reads, so it is taken when the Dashboard is shown or refreshed and never by a timer.
class ResourceMeter {
public:
    struct Snapshot {
        qint64 appBytes = -1;      // resident memory of Scrism
        qint64 childBytes = -1;    // resident memory of all running children, -1 if none
        int childCount = 0;
        double cpuSeconds = -1;    // CPU time used by Scrism since it started
        double cpuPercent = -1;    // CPU use since the previous snapshot, -1 if unknown
    };

    ResourceMeter();

    // procRoot is "/proc" except in tests.
    Snapshot sample(const QString& procRoot = QStringLiteral("/proc"));

private:
    QElapsedTimer m_clock;
    qint64 m_lastTicks = -1;
    qint64 m_lastMs = 0;
};

} // namespace scrism
