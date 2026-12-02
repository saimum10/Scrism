#include "DeviceManager.h"

#include "AdbParser.h"
#include "core/Logger.h"

#include <algorithm>

namespace scrism {

namespace {

constexpr auto kCategory = "device";
constexpr int kMaxRetries = 5;

int retryDelayMs(int failures) {
    return std::min(8000, 1000 << std::min(failures, 3)); // 1, 2, 4, 8, 8 seconds
}

} // namespace

DeviceManager::DeviceManager(AdbClient& client, QObject* parent)
    : QObject(parent), m_client(client), m_tracker(this), m_retryTimer(this) {
    qRegisterMetaType<QList<scrism::AdbDevice>>();
    qRegisterMetaType<scrism::DeviceManager::Operation>();

    m_retryTimer.setSingleShot(true);
    connect(&m_retryTimer, &QTimer::timeout, this, [this] { startServer(m_generation); });

    connect(&m_tracker, &DeviceTracker::tracking, this, [this] {
        m_failures = 0;
        m_serverGuidance = {};
        setServerState(ServerState::Running);
        logInfo(kCategory, tr("Tracking devices on the adb server (port %1)")
                               .arg(m_client.effectivePort()));
    });
    connect(&m_tracker, &DeviceTracker::devicesChanged, this,
            [this](const QList<AdbDevice>& list) { applyList(list); });
    connect(&m_tracker, &DeviceTracker::failed, this, &DeviceManager::onTrackerFailed);
}

DeviceManager::~DeviceManager() {
    stop();
}

void DeviceManager::setConfig(const AdbConfig& config) {
    if (config == m_client.config()) {
        return;
    }
    const bool wasActive = m_serverState != ServerState::Stopped;
    if (wasActive) {
        stop();
    }
    m_client.setConfig(config);
    if (wasActive) {
        start();
    }
}

void DeviceManager::start() {
    if (m_serverState == ServerState::Starting || m_serverState == ServerState::Running) {
        return;
    }
    m_failures = 0;
    beginStart(true);
}

void DeviceManager::beginStart(bool checkVersion) {
    setServerState(ServerState::Starting);
    ++m_generation;
    m_infoPending.clear();
    const int generation = m_generation;

    if (!m_client.available()) {
        fail({tr("adb was not found."),
              tr("There is no adb program next to Scrism and none in PATH."),
              tr("Put adb in the \"tools\" folder next to \"bin\", or choose it under Settings "
                 "> ADB.")},
             tr("adb was not found"));
        return;
    }
    if (!checkVersion) {
        startServer(generation);
        return;
    }
    m_client.run({QStringLiteral("version")}, 8000, this, [this, generation](const AdbResult& r) {
        if (generation != m_generation) {
            return;
        }
        if (!r.ok()) {
            fail({tr("adb cannot be run."), r.failureText(),
                  tr("Check that the adb file is executable and made for this system, or choose "
                     "another one under Settings > ADB.")},
                 tr("adb cannot be run: %1").arg(r.failureText()));
            return;
        }
        m_adbVersion = adbparse::parseVersion(r.out);
        logInfo(kCategory, tr("adb version %1").arg(m_adbVersion));
        startServer(generation);
    });
}

void DeviceManager::startServer(int generation) {
    if (generation != m_generation) {
        return;
    }
    m_client.run({QStringLiteral("start-server")}, 15000, this, [this, generation](const AdbResult& r) {
        if (generation != m_generation) {
            return;
        }
        if (!r.ok()) {
            ++m_failures;
            const QString detail = r.failureText();
            const bool own = !m_client.config().useSystemServer;
            if (m_failures <= kMaxRetries) {
                logWarn(kCategory, tr("The adb server did not start (%1), retrying").arg(detail));
                m_retryTimer.start(retryDelayMs(m_failures - 1));
                return;
            }
            fail({tr("The adb server could not be started."),
                  own ? tr("Another program may be using port %1, or adb is damaged: %2")
                            .arg(m_client.effectivePort())
                            .arg(detail)
                      : tr("The system adb server did not start: %1").arg(detail),
                  own ? tr("Choose another port under Settings > ADB, or close the program "
                           "that uses this port.")
                      : tr("Run \"adb start-server\" in a Command Prompt to see the error.")},
                 tr("The adb server could not be started: %1").arg(detail));
            return;
        }
        m_client.noteServerStarted();
        m_client.probeKeyStore();
        m_tracker.start(static_cast<quint16>(m_client.effectivePort()));
    });
}

void DeviceManager::stop() {
    ++m_generation;
    m_retryTimer.stop();
    m_tracker.stop();
    m_infoPending.clear();
    const bool hadServer = m_serverState != ServerState::Stopped;
    m_serverGuidance = {};
    if (hadServer) {
        applyList({});
        m_client.killOwnServer();
        setServerState(ServerState::Stopped);
    }
}

void DeviceManager::refresh() {
    if (m_serverState == ServerState::Starting) {
        return;
    }
    if (m_serverState != ServerState::Running) {
        m_failures = 0;
        beginStart(true);
        return;
    }
    const int generation = m_generation;
    m_client.run({QStringLiteral("devices"), QStringLiteral("-l")}, 8000, this,
                 [this, generation](const AdbResult& r) {
                     if (generation != m_generation) {
                         return;
                     }
                     if (!r.ok()) {
                         emit operationFinished(Operation::Refresh, QString(), false,
                                                r.failureText());
                         return;
                     }
                     applyList(adbparse::parseDeviceList(r.out));
                     fetchMissingInfo();
                     emit operationFinished(Operation::Refresh, QString(), true,
                                            tr("Device list refreshed"));
                 });
}

void DeviceManager::fail(const Guidance& guidance, const QString& logText) {
    m_serverGuidance = guidance;
    logError(kCategory, logText);
    applyList({});
    setServerState(ServerState::Failed);
}

void DeviceManager::setServerState(ServerState state) {
    if (m_serverState == state) {
        // The guidance may have changed even if the state did not.
        emit serverStateChanged();
        return;
    }
    m_serverState = state;
    emit serverStateChanged();
}

void DeviceManager::onTrackerFailed(const QString& reason) {
    if (m_serverState == ServerState::Stopped) {
        return;
    }
    ++m_failures;
    logWarn(kCategory, tr("Lost the adb server: %1").arg(reason));
    applyList({}); // nothing is known about the devices without the server
    if (m_failures > kMaxRetries) {
        fail({tr("The connection to the adb server keeps breaking."),
              tr("Another adb may be stopping this server: %1").arg(reason),
              tr("Close other tools that use adb, or choose \"Use the system ADB server\" under "
                 "Settings > ADB, then press Refresh.")},
             tr("Giving up after repeated adb server failures"));
        return;
    }
    setServerState(ServerState::Starting);
    ++m_generation;
    m_infoPending.clear();
    m_retryTimer.start(retryDelayMs(m_failures - 1));
}

const AdbDevice* DeviceManager::find(const QString& serial) const {
    for (const AdbDevice& d : m_devices) {
        if (d.serial == serial) {
            return &d;
        }
    }
    return nullptr;
}

AdbDevice* DeviceManager::findMutable(const QString& serial) {
    for (AdbDevice& d : m_devices) {
        if (d.serial == serial) {
            return &d;
        }
    }
    return nullptr;
}

AdbDevice DeviceManager::selectedDevice() const {
    if (m_selected.isEmpty()) {
        return {};
    }
    if (const AdbDevice* d = find(m_selected)) {
        return *d;
    }
    AdbDevice gone = m_selectedSnapshot;
    gone.serial = m_selected;
    gone.state = DeviceState::Disconnected;
    return gone;
}

bool DeviceManager::select(const QString& serial) {
    if (serial == m_selected) {
        return true;
    }
    if (!find(serial)) {
        return false;
    }
    m_selected = serial;
    m_selectedSnapshot = *find(serial);
    logInfo(kCategory, tr("Selected device %1").arg(serial));
    emit selectionChanged();
    return true;
}

void DeviceManager::clearSelection() {
    if (m_selected.isEmpty()) {
        return;
    }
    m_selected.clear();
    m_selectedSnapshot = {};
    emit selectionChanged();
}

Guidance DeviceManager::attention() const {
    if (m_serverState == ServerState::Failed) {
        return m_serverGuidance;
    }
    if (hasSelection()) {
        const AdbDevice d = selectedDevice();
        const Guidance g = guidanceFor(d.state, d.rawState);
        if (!g.isEmpty()) {
            return g;
        }
    }
    for (const AdbDevice& d : m_devices) {
        Guidance g = guidanceFor(d.state, d.rawState);
        if (!g.isEmpty()) {
            // Not the selected device, so say which one this is about.
            g.what = tr("%1: %2").arg(d.serial, g.what);
            return g;
        }
    }
    return {};
}

void DeviceManager::applyList(QList<AdbDevice> incoming) {
    // Keep what was already learned about a device that is still there.
    for (AdbDevice& d : incoming) {
        if (const AdbDevice* old = find(d.serial)) {
            d.manufacturer = old->manufacturer;
            d.androidRelease = old->androidRelease;
            d.sdk = old->sdk;
            d.infoLoaded = old->infoLoaded;
            if (d.model.isEmpty()) {
                d.model = old->model;
            }
        }
    }
    if (incoming == m_devices) {
        return;
    }

    for (const AdbDevice& d : incoming) {
        const AdbDevice* old = find(d.serial);
        if (!old) {
            logInfo(kCategory, tr("Device added: %1 (%2), %3, %4")
                                   .arg(d.serial, d.displayName(), transportText(d.transport()),
                                        stateText(d.state)));
        } else if (old->state != d.state) {
            logInfo(kCategory, tr("Device %1 is now %2").arg(d.serial, stateText(d.state)));
        }
    }
    for (const AdbDevice& d : std::as_const(m_devices)) {
        const bool stillThere = std::any_of(incoming.begin(), incoming.end(),
                                            [&](const AdbDevice& n) { return n.serial == d.serial; });
        if (!stillThere) {
            logInfo(kCategory, tr("Device removed: %1 (%2)").arg(d.serial, d.displayName()));
            m_infoPending.remove(d.serial);
        }
    }

    m_devices = std::move(incoming);
    emit devicesChanged();
    updateSelection();
    fetchMissingInfo();
}

void DeviceManager::updateSelection() {
    const AdbDevice before = selectedDevice();
    const QString beforeSerial = m_selected;

    if (!m_selected.isEmpty()) {
        if (const AdbDevice* d = find(m_selected)) {
            m_selectedSnapshot = *d;
        }
    }
    const bool selectionGone = !m_selected.isEmpty() && !find(m_selected);
    // With exactly one device there is nothing to choose; a vanished selection
    // gives way to a single new device.
    if ((m_selected.isEmpty() || selectionGone) && m_devices.size() == 1) {
        m_selected = m_devices.first().serial;
        m_selectedSnapshot = m_devices.first();
        logInfo(kCategory, tr("Selected device %1").arg(m_selected));
    }

    if (m_selected != beforeSerial || selectedDevice() != before) {
        emit selectionChanged();
    }
}

void DeviceManager::fetchMissingInfo() {
    for (const AdbDevice& d : std::as_const(m_devices)) {
        if (d.isOnline() && !d.infoLoaded) {
            fetchInfo(d.serial);
        }
    }
}

void DeviceManager::fetchInfo(const QString& serial) {
    if (m_infoPending.contains(serial)) {
        return;
    }
    m_infoPending.insert(serial);
    const int generation = m_generation;
    m_client.run({QStringLiteral("-s"), serial, QStringLiteral("shell"), QStringLiteral("getprop")},
                 10000, this, [this, serial, generation](const AdbResult& r) {
                     if (generation != m_generation) {
                         return;
                     }
                     m_infoPending.remove(serial);
                     AdbDevice* d = findMutable(serial);
                     if (!d) {
                         return;
                     }
                     if (!r.ok()) {
                         logWarn(kCategory, tr("Cannot read the info of %1: %2")
                                                .arg(serial, r.failureText()));
                         return;
                     }
                     adbparse::applyProps(*d, adbparse::parseGetprop(r.out));
                     logInfo(kCategory, tr("%1: %2 %3, Android %4 (API %5)")
                                            .arg(serial, d->manufacturer, d->model,
                                                 d->androidRelease)
                                            .arg(d->sdk));
                     emit devicesChanged();
                     updateSelection();
                 });
}

void DeviceManager::reconnectDevice(const QString& serial) {
    const int generation = m_generation;
    logInfo(kCategory, tr("Reconnecting %1").arg(serial));
    m_client.run({QStringLiteral("-s"), serial, QStringLiteral("reconnect")}, 10000, this,
                 [this, serial, generation](const AdbResult& r) {
                     if (generation != m_generation) {
                         return;
                     }
                     const QString message =
                         r.ok() ? tr("Reconnect requested for %1").arg(serial)
                                : tr("Reconnect failed: %1").arg(r.failureText());
                     if (!r.ok()) {
                         logWarn(kCategory, message);
                     }
                     emit operationFinished(Operation::Reconnect, serial, r.ok(), message);
                 });
}

void DeviceManager::disconnectDevice(const QString& serial) {
    const AdbDevice* d = find(serial);
    if (!d || d->transport() != TransportType::Network) {
        emit operationFinished(
            Operation::Disconnect, serial, false,
            tr("Only Wi-Fi devices can be disconnected here. Unplug a USB cable to disconnect "
               "a USB device."));
        return;
    }
    const int generation = m_generation;
    logInfo(kCategory, tr("Disconnecting %1").arg(serial));
    m_client.run({QStringLiteral("disconnect"), serial}, 10000, this,
                 [this, serial, generation](const AdbResult& r) {
                     if (generation != m_generation) {
                         return;
                     }
                     const QString message =
                         r.ok() ? tr("Disconnected %1").arg(serial)
                                : tr("Disconnect failed: %1").arg(r.failureText());
                     if (!r.ok()) {
                         logWarn(kCategory, message);
                     }
                     emit operationFinished(Operation::Disconnect, serial, r.ok(), message);
                 });
}

} // namespace scrism
