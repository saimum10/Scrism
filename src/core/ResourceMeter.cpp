#include "ResourceMeter.h"

#include "ChildRegistry.h"
#include "ProcFs.h"

#include <QCoreApplication>
#include <QString>

namespace scrism {

ResourceMeter::ResourceMeter() {
    m_clock.start();
}

ResourceMeter::Snapshot ResourceMeter::sample(const QString& procRoot) {
    Snapshot snap;
    const qint64 self = QCoreApplication::applicationPid();
    snap.appBytes = readResidentBytes(self, procRoot);

    const ProcStat stat = readProcStat(self, procRoot);
    if (stat.ok) {
        const double perSecond = static_cast<double>(clockTicksPerSecond());
        snap.cpuSeconds = static_cast<double>(stat.cpuTicks()) / perSecond;
        const qint64 nowMs = m_clock.elapsed();
        if (m_lastTicks >= 0 && nowMs - m_lastMs >= 500) {
            const double cpu = static_cast<double>(stat.cpuTicks() - m_lastTicks) / perSecond;
            snap.cpuPercent = 100.0 * cpu / (static_cast<double>(nowMs - m_lastMs) / 1000.0);
        }
        if (m_lastTicks < 0 || nowMs - m_lastMs >= 500) {
            m_lastTicks = stat.cpuTicks();
            m_lastMs = nowMs;
        }
    }

    qint64 total = 0;
    int counted = 0;
    for (const qint64 pid : ChildRegistry::pids()) {
        const qint64 bytes = readResidentBytes(pid, procRoot);
        if (bytes >= 0) {
            total += bytes;
            ++counted;
        }
    }
    snap.childCount = counted;
    snap.childBytes = counted > 0 ? total : -1;
    return snap;
}

} // namespace scrism
