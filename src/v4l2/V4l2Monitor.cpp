#include "V4l2Monitor.h"

#include "core/Logger.h"

#include <QThread>

namespace scrism {

namespace {
constexpr auto kCategory = "v4l2";

QString stateName(V4l2State state) {
    switch (state) {
        case V4l2State::Unknown:
            return QStringLiteral("unknown");
        case V4l2State::Unsupported:
            return QStringLiteral("unsupported");
        case V4l2State::ModuleMissing:
            return QStringLiteral("module missing");
        case V4l2State::ModuleNotLoaded:
            return QStringLiteral("module not loaded");
        case V4l2State::NoFreeDevice:
            return QStringLiteral("no free device");
        case V4l2State::PermissionDenied:
            return QStringLiteral("permission denied");
        case V4l2State::Ready:
            return QStringLiteral("ready");
    }
    return {};
}
} // namespace

V4l2Monitor::V4l2Monitor(QObject* parent)
    : V4l2Monitor(systemV4l2Paths(), systemV4l2Query(), parent) {}

V4l2Monitor::V4l2Monitor(V4l2Paths paths, V4l2QueryFn query, QObject* parent)
    : QObject(parent), m_paths(std::move(paths)), m_query(std::move(query)) {}

V4l2Monitor::~V4l2Monitor() {
    if (m_thread) {
        m_thread->disconnect(this);
        // A scan takes milliseconds; a device that hangs must not hang the exit.
        if (!m_thread->wait(3000)) {
            m_thread->terminate();
            m_thread->wait(500);
        }
        delete m_thread;
        m_thread = nullptr;
    }
}

void V4l2Monitor::refresh() {
    if (m_thread) {
        m_again = true;
        return;
    }
    m_thread = QThread::create([this] { m_result = probeV4l2(m_paths, m_query); });
    connect(m_thread, &QThread::finished, this, &V4l2Monitor::onScanFinished);
    m_thread->start();
}

void V4l2Monitor::onScanFinished() {
    QThread* thread = m_thread;
    m_thread = nullptr;
    if (thread) {
        thread->deleteLater();
    }
    const V4l2Snapshot previous = m_snapshot;
    m_snapshot = m_result;
    m_probed = true;

    const bool stateChanged = previous.state != m_snapshot.state;
    QStringList paths;
    for (const VideoDevice& d : m_snapshot.devices) {
        paths << d.path;
    }
    if (stateChanged || previous.devices.size() != m_snapshot.devices.size()) {
        logInfo(kCategory, tr("Virtual webcam: %1, %2 video device(s) %3")
                               .arg(stateName(m_snapshot.state))
                               .arg(m_snapshot.devices.size())
                               .arg(paths.join(QStringLiteral(" "))));
    }
    emit changed();
    if (m_again) {
        m_again = false;
        refresh();
    }
}

} // namespace scrism
