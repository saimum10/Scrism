#include "DashboardPage.h"

#include "adb/AdbClient.h"
#include "adb/DeviceManager.h"
#include "core/ProcFs.h"
#include "scrcpy/CameraSession.h"
#include "scrcpy/ScreenSession.h"
#include "scrcpy/ScrcpyEnvironment.h"
#include "scrcpy/WebcamSession.h"
#include "ui/widgets/Card.h"
#include "ui/widgets/DeviceList.h"
#include "ui/widgets/FormHelpers.h"
#include "ui/widgets/StatusBadge.h"
#include "v4l2/V4l2Monitor.h"

#include <QDir>
#include <QEvent>
#include <QFormLayout>
#include <QGridLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>

namespace scrism {

namespace {

QLabel* valueLabel(const QString& text) {
    auto* label = new QLabel(text);
    label->setTextInteractionFlags(Qt::TextSelectableByMouse);
    label->setWordWrap(true);
    return label;
}

StatusBadge* badge(const QString& text, StatusBadge::Kind kind = StatusBadge::Kind::Neutral) {
    auto* b = new StatusBadge();
    b->setStatus(text, kind);
    return b;
}

// Badge for the USB or Wi-Fi row: what is connected over that transport.
void setTransportBadge(StatusBadge* b, const DeviceManager& devices, bool wifi) {
    using State = DeviceManager::ServerState;
    if (devices.serverState() == State::Failed || devices.serverState() == State::Stopped) {
        b->setStatus(QObject::tr("Not available"), StatusBadge::Kind::Error);
        return;
    }
    int total = 0;
    int ready = 0;
    for (const AdbDevice& d : devices.devices()) {
        const TransportType t = d.transport();
        const bool isWifi = t == TransportType::Network;
        const bool isUsb = t == TransportType::Usb;
        if ((wifi && !isWifi) || (!wifi && !isUsb)) {
            continue;
        }
        ++total;
        ready += d.isOnline() ? 1 : 0;
    }
    if (total == 0) {
        b->setStatus(devices.serverState() == State::Starting ? QObject::tr("Starting")
                                                               : QObject::tr("No device"),
                     StatusBadge::Kind::Neutral);
    } else if (ready > 0) {
        b->setStatus(ready == 1 ? QObject::tr("Connected") : QObject::tr("%n connected", nullptr, ready),
                     StatusBadge::Kind::Ok);
    } else {
        b->setStatus(QObject::tr("Needs attention"), StatusBadge::Kind::Warning);
    }
}

void setServerBadge(StatusBadge* b, const DeviceManager& devices) {
    switch (devices.serverState()) {
        case DeviceManager::ServerState::Running:
            b->setStatus(QObject::tr("Running (port %1)").arg(devices.client().effectivePort()),
                         StatusBadge::Kind::Ok);
            break;
        case DeviceManager::ServerState::Starting:
            b->setStatus(QObject::tr("Starting"), StatusBadge::Kind::Neutral);
            break;
        case DeviceManager::ServerState::Failed:
            b->setStatus(QObject::tr("Failed"), StatusBadge::Kind::Error);
            break;
        case DeviceManager::ServerState::Stopped:
            b->setStatus(QObject::tr("Stopped"), StatusBadge::Kind::Neutral);
            break;
    }
}

QString keyStoreText(const AdbClient& client) {
    switch (client.keyStore()) {
        case AdbClient::KeyStore::DataFolder:
            return QDir::toNativeSeparators(client.keyDirectory());
        case AdbClient::KeyStore::HomeFolder:
            return QObject::tr("%1 (shared with other adb programs)")
                .arg(QDir::toNativeSeparators(client.keyDirectory()));
        case AdbClient::KeyStore::Unknown:
            break;
    }
    return QObject::tr("Not created yet");
}

} // namespace

DashboardPage::DashboardPage(const AppPaths& paths, const SystemInfo& info,
                             DeviceManager& devices, ScrcpyEnvironment& scrcpy,
                             ScreenSession& screen, CameraSession& camera,
                             WebcamSession& webcam, V4l2Monitor& v4l2, QWidget* parent)
    : SectionPage(tr("Dashboard"), tr("Connected devices, session status and system checks."),
                  parent),
      m_devices(devices) {
    if (!paths.usable()) {
        m_baseNotice =
            tr("No writable data folder was found, so settings and logs are not saved. %1")
                .arg(paths.problem);
        m_baseKind = NoticeKind::Error;
    } else if (paths.usingFallback) {
        m_baseNotice = tr("The application folder is not writable (%1). Settings and logs are "
                          "stored in %2 instead.")
                           .arg(paths.problem, QDir::toNativeSeparators(paths.dataDir));
        m_baseKind = NoticeKind::Warning;
    }
    updateNotice();

    m_grid = new QGridLayout();
    m_grid->setHorizontalSpacing(14);
    m_grid->setVerticalSpacing(14);
    content()->addLayout(m_grid);

    // Devices
    auto* devicesCard = new Card(tr("Devices"));
    auto* deviceList = new DeviceList(m_devices);
    devicesCard->body()->addWidget(deviceList, 1);
    auto* attention = new QLabel();
    attention->setObjectName(QStringLiteral("Muted"));
    attention->setWordWrap(true);
    attention->setTextInteractionFlags(Qt::TextSelectableByMouse);
    devicesCard->body()->addWidget(attention);
    auto* refresh = new QPushButton(tr("Refresh"));
    connect(refresh, &QPushButton::clicked, &m_devices, &DeviceManager::refresh);
    connect(refresh, &QPushButton::clicked, this, [this] { updateResources(); });
    auto* refreshRow = new QHBoxLayout();
    refreshRow->addStretch(1);
    refreshRow->addWidget(refresh);
    devicesCard->body()->addLayout(refreshRow);
    m_cards.append(devicesCard);

    // Connection status
    auto* connection = new Card(tr("Connection"));
    auto* connectionForm = form::makeForm(this);
    auto* usbBadge = badge(QString());
    auto* wifiBadge = badge(QString());
    form::addRow(connectionForm, tr("USB"), usbBadge);
    form::addRow(connectionForm, tr("Wi-Fi"), wifiBadge);
    connection->body()->addLayout(connectionForm);
    m_cards.append(connection);

    // Session status
    auto* sessions = new Card(tr("Sessions"));
    auto* sessionForm = form::makeForm(this);
    auto* screenBadge = badge(tr("Stopped"));
    form::addRow(sessionForm, tr("Screen mirroring"), screenBadge);
    auto* cameraBadge = badge(tr("Stopped"));
    form::addRow(sessionForm, tr("Camera mirroring"), cameraBadge);
    auto* webcamBadge = badge(tr("Stopped"));
    form::addRow(sessionForm, tr("Virtual webcam"), webcamBadge);
    sessions->body()->addLayout(sessionForm);
    m_cards.append(sessions);

    // Current device
    auto* device = new Card(tr("Current device"));
    auto* deviceForm = form::makeForm(this);
    const QString dash = QStringLiteral("\u2014");
    auto* modelLabel = valueLabel(dash);
    auto* androidLabel = valueLabel(dash);
    auto* connectionLabel = valueLabel(dash);
    auto* stateBadge = badge(dash);
    form::addRow(deviceForm, tr("Model"), modelLabel);
    form::addRow(deviceForm, tr("Android version"), androidLabel);
    form::addRow(deviceForm, tr("Connection type"), connectionLabel);
    form::addRow(deviceForm, tr("Device state"), stateBadge);
    form::addRow(deviceForm, tr("Application status"), valueLabel(dash));
    device->body()->addLayout(deviceForm);
    m_cards.append(device);

    // System
    auto* system = new Card(tr("System"));
    auto* systemForm = form::makeForm(this);
    form::addRow(systemForm, tr("Scrism"), valueLabel(info.appVersion));
    form::addRow(systemForm, tr("Qt"), valueLabel(info.qtVersion));
    form::addRow(systemForm, tr("Display"), valueLabel(QGuiApplication::platformName()));
    form::addRow(systemForm, tr("Kernel"), valueLabel(info.kernel));
    if (!info.glibc.isEmpty()) {
        form::addRow(systemForm, tr("glibc"), valueLabel(info.glibc));
    }
    auto* adbLabel = valueLabel(dash);
    auto* adbServerBadge = badge(QString());
    auto* adbKeyLabel = valueLabel(dash);
    form::addRow(systemForm, tr("ADB"), adbLabel);
    form::addRow(systemForm, tr("ADB server"), adbServerBadge);
    form::addRow(systemForm, tr("ADB key"), adbKeyLabel);
    auto* scrcpyLabel = valueLabel(dash);
    form::addRow(systemForm, tr("scrcpy"), scrcpyLabel);
    // What the system says at start-up, until the video devices have been scanned.
    auto* v4l2Badge = info.v4l2loopbackLoaded ? badge(tr("Loaded"), StatusBadge::Kind::Ok)
                                               : badge(tr("Not loaded"), StatusBadge::Kind::Warning);
    form::addRow(systemForm, tr("v4l2loopback"), v4l2Badge);

    m_memoryLabel = valueLabel(dash);
    m_cpuLabel = valueLabel(dash);
    form::addRow(systemForm, tr("Memory"), m_memoryLabel);
    form::addRow(systemForm, tr("CPU"), m_cpuLabel);

    StatusBadge* dataBadge = nullptr;
    if (!paths.usable()) {
        dataBadge = badge(tr("Not writable"), StatusBadge::Kind::Error);
    } else if (paths.usingFallback) {
        dataBadge = badge(tr("Fallback location"), StatusBadge::Kind::Warning);
    } else {
        dataBadge = badge(tr("Writable"), StatusBadge::Kind::Ok);
    }
    form::addRow(systemForm, tr("Data folder"), dataBadge);
    if (paths.usable()) {
        form::addRow(systemForm, QString(), valueLabel(QDir::toNativeSeparators(paths.dataDir)));
    }
    system->body()->addLayout(systemForm);
    m_cards.append(system);
    reflow(width() >= kTwoColumnsFrom ? 2 : 1);

    content()->addStretch(1);

    // Everything below follows the DeviceManager.
    auto updateDevices = [=, this] {
        setTransportBadge(usbBadge, m_devices, false);
        setTransportBadge(wifiBadge, m_devices, true);

        const AdbDevice d = m_devices.selectedDevice();
        if (!m_devices.hasSelection()) {
            modelLabel->setText(dash);
            androidLabel->setText(dash);
            connectionLabel->setText(dash);
            stateBadge->setStatus(dash, StatusBadge::Kind::Neutral);
        } else {
            modelLabel->setText(d.fullName());
            androidLabel->setText(d.androidRelease.isEmpty()
                                      ? dash
                                      : (d.sdk > 0 ? tr("%1 (API %2)").arg(d.androidRelease).arg(d.sdk)
                                                   : d.androidRelease));
            connectionLabel->setText(transportText(d.transport()));
            StatusBadge::Kind kind = StatusBadge::Kind::Neutral;
            switch (d.state) {
                case DeviceState::Online:
                    kind = StatusBadge::Kind::Ok;
                    break;
                case DeviceState::Offline:
                case DeviceState::Disconnected:
                    kind = StatusBadge::Kind::Error;
                    break;
                case DeviceState::Unauthorized:
                case DeviceState::NoPermissions:
                case DeviceState::Unknown:
                    kind = StatusBadge::Kind::Warning;
                    break;
                default:
                    break;
            }
            stateBadge->setStatus(stateText(d.state), kind);
        }

        const bool failed = m_devices.serverState() == DeviceManager::ServerState::Failed;
        attention->setText(failed ? QString() : m_devices.attention().text());
        attention->setVisible(!attention->text().isEmpty());
        refresh->setEnabled(m_devices.serverState() != DeviceManager::ServerState::Starting);
    };
    auto updateServer = [=, this] {
        setServerBadge(adbServerBadge, m_devices);
        const AdbConfig& c = m_devices.client().config();
        QString text = c.adbPath.isEmpty() ? tr("Not found") : QDir::toNativeSeparators(c.adbPath);
        if (!m_devices.adbVersion().isEmpty()) {
            text = tr("%1\n%2").arg(m_devices.adbVersion(), text);
        }
        adbLabel->setText(text);
        adbKeyLabel->setText(keyStoreText(m_devices.client()));
        updateNotice();
        updateDevices();
    };
    connect(&m_devices, &DeviceManager::devicesChanged, this, [this] { requestRefresh(); });
    connect(&m_devices, &DeviceManager::selectionChanged, this, [this] { requestRefresh(); });
    connect(&m_devices, &DeviceManager::serverStateChanged, this, [this] { requestRefresh(); });

    // scrcpy and the screen session.
    auto updateScrcpy = [=, &scrcpy] {
        switch (scrcpy.state()) {
            case ScrcpyEnvironment::State::Ready:
                scrcpyLabel->setText(tr("%1\n%2").arg(scrcpy.capabilities().version,
                                                      QDir::toNativeSeparators(scrcpy.path())));
                break;
            case ScrcpyEnvironment::State::Probing:
            case ScrcpyEnvironment::State::Unknown:
                scrcpyLabel->setText(tr("Checking..."));
                break;
            case ScrcpyEnvironment::State::NotFound:
                scrcpyLabel->setText(tr("Not found"));
                break;
            case ScrcpyEnvironment::State::Failed:
                scrcpyLabel->setText(tr("Not usable: %1").arg(scrcpy.problem().what));
                break;
        }
    };
    auto updateScreen = [=, &screen] {
        switch (screen.state()) {
            case ScreenSession::State::Starting:
                screenBadge->setStatus(tr("Starting"), StatusBadge::Kind::Neutral);
                break;
            case ScreenSession::State::Running:
                screenBadge->setStatus(tr("Running"), StatusBadge::Kind::Ok);
                break;
            case ScreenSession::State::Stopping:
                screenBadge->setStatus(tr("Stopping"), StatusBadge::Kind::Neutral);
                break;
            case ScreenSession::State::Idle:
                if (screen.lastEnd().isProblem()) {
                    screenBadge->setStatus(screen.lastEnd().kind == ScreenSession::End::DeviceLost
                                               ? tr("Phone disconnected")
                                               : tr("Failed"),
                                           StatusBadge::Kind::Error);
                } else {
                    screenBadge->setStatus(tr("Stopped"), StatusBadge::Kind::Neutral);
                }
                break;
        }
    };
    auto updateCamera = [=, &camera] {
        switch (camera.state()) {
            case CameraSession::State::Starting:
                cameraBadge->setStatus(tr("Starting"), StatusBadge::Kind::Neutral);
                break;
            case CameraSession::State::Running:
                cameraBadge->setStatus(tr("Running"), StatusBadge::Kind::Ok);
                break;
            case CameraSession::State::Stopping:
                cameraBadge->setStatus(tr("Stopping"), StatusBadge::Kind::Neutral);
                break;
            case CameraSession::State::Idle:
                if (camera.lastEnd().isProblem()) {
                    cameraBadge->setStatus(camera.lastEnd().kind == CameraSession::End::DeviceLost
                                               ? tr("Phone disconnected")
                                               : tr("Failed"),
                                           StatusBadge::Kind::Error);
                } else {
                    cameraBadge->setStatus(tr("Stopped"), StatusBadge::Kind::Neutral);
                }
                break;
        }
    };
    auto updateWebcam = [=, &webcam] {
        switch (webcam.state()) {
            case WebcamSession::State::Starting:
                webcamBadge->setStatus(tr("Starting"), StatusBadge::Kind::Neutral);
                break;
            case WebcamSession::State::Running:
                webcamBadge->setStatus(tr("Streaming"), StatusBadge::Kind::Ok);
                break;
            case WebcamSession::State::Stopping:
                webcamBadge->setStatus(tr("Stopping"), StatusBadge::Kind::Neutral);
                break;
            case WebcamSession::State::Idle:
                if (webcam.lastEnd().isProblem()) {
                    webcamBadge->setStatus(webcam.lastEnd().kind == WebcamSession::End::DeviceLost
                                               ? tr("Phone disconnected")
                                               : tr("Failed"),
                                           StatusBadge::Kind::Error);
                } else {
                    webcamBadge->setStatus(tr("Stopped"), StatusBadge::Kind::Neutral);
                }
                break;
        }
    };
    auto updateV4l2 = [=, &v4l2] {
        if (!v4l2.probed()) {
            return; // keep what the system said at start-up
        }
        switch (v4l2.snapshot().state) {
            case V4l2State::Ready:
                v4l2Badge->setStatus(tr("Ready"), StatusBadge::Kind::Ok);
                break;
            case V4l2State::PermissionDenied:
                v4l2Badge->setStatus(tr("No permission"), StatusBadge::Kind::Warning);
                break;
            case V4l2State::NoFreeDevice:
                v4l2Badge->setStatus(tr("Loaded, no camera"), StatusBadge::Kind::Warning);
                break;
            case V4l2State::ModuleNotLoaded:
                v4l2Badge->setStatus(tr("Not loaded"), StatusBadge::Kind::Warning);
                break;
            case V4l2State::ModuleMissing:
                v4l2Badge->setStatus(tr("Not installed"), StatusBadge::Kind::Warning);
                break;
            case V4l2State::Unsupported:
                v4l2Badge->setStatus(tr("Not supported here"), StatusBadge::Kind::Neutral);
                break;
            case V4l2State::Unknown:
                break;
        }
    };
    connect(&scrcpy, &ScrcpyEnvironment::changed, this, [this] { requestRefresh(); });
    connect(&screen, &ScreenSession::stateChanged, this, [this] { requestRefresh(); });
    connect(&camera, &CameraSession::stateChanged, this, [this] { requestRefresh(); });
    connect(&webcam, &WebcamSession::stateChanged, this, [this] { requestRefresh(); });
    connect(&v4l2, &V4l2Monitor::changed, this, [this] { requestRefresh(); });

    m_refreshAll = [updateServer, updateScrcpy, updateScreen, updateCamera, updateWebcam,
                    updateV4l2] {
        updateServer(); // also redraws the device rows
        updateScrcpy();
        updateScreen();
        updateCamera();
        updateWebcam();
        updateV4l2();
    };
    m_refreshAll();
}

// Every signal of the application that changes something on this page ends up here. A page
// that is not shown does not redraw (no style work for nobody); it catches up when it is
// shown again.
void DashboardPage::requestRefresh() {
    if (!m_refreshAll) {
        return;
    }
    if (isHidden()) {
        m_dirty = true;
        return;
    }
    m_dirty = false;
    m_refreshAll();
}

bool DashboardPage::event(QEvent* event) {
    const bool handled = SectionPage::event(event);
    if (event->type() == QEvent::Show || event->type() == QEvent::ShowToParent) {
        if (m_dirty && m_refreshAll) {
            m_dirty = false;
            m_refreshAll();
        }
        updateResources();
    }
    return handled;
}

void DashboardPage::resizeEvent(QResizeEvent* event) {
    SectionPage::resizeEvent(event);
    reflow(width() >= kTwoColumnsFrom ? 2 : 1);
}

// Two columns when there is room for them, one when the window is narrow.
void DashboardPage::reflow(int columns) {
    if (columns == m_columns || m_cards.size() != 5) {
        return;
    }
    m_columns = columns;
    for (Card* card : std::as_const(m_cards)) {
        m_grid->removeWidget(card);
    }
    m_grid->setColumnStretch(0, 1);
    m_grid->setColumnStretch(1, columns == 2 ? 1 : 0);
    if (columns == 2) {
        m_grid->addWidget(m_cards[0], 0, 0, 2, 1); // devices
        m_grid->addWidget(m_cards[1], 0, 1);       // connection
        m_grid->addWidget(m_cards[2], 1, 1);       // sessions
        m_grid->addWidget(m_cards[3], 2, 0);       // current device
        m_grid->addWidget(m_cards[4], 2, 1);       // system
    } else {
        for (int i = 0; i < m_cards.size(); ++i) {
            m_grid->addWidget(m_cards[i], i, 0);
        }
    }
}

// What Scrism and its scrcpy programs cost right now. Read when the page is shown or
// refreshed; there is no timer.
void DashboardPage::updateResources() {
    const ResourceMeter::Snapshot snap = m_meter.sample();
    QString memory = tr("Scrism %1").arg(formatBytes(snap.appBytes));
    if (snap.childCount > 0) {
        memory += tr("\nscrcpy %1 (%n process(es))", nullptr, snap.childCount)
                      .arg(formatBytes(snap.childBytes));
    }
    m_memoryLabel->setText(memory);
    if (snap.cpuPercent >= 0) {
        m_cpuLabel->setText(tr("%1 % since the last check").arg(snap.cpuPercent, 0, 'f', 1));
    } else if (snap.cpuSeconds >= 0) {
        m_cpuLabel->setText(tr("%1 s of CPU time since start").arg(snap.cpuSeconds, 0, 'f', 1));
    }
}

void DashboardPage::updateNotice() {
    if (m_devices.serverState() == DeviceManager::ServerState::Failed) {
        setNotice(m_devices.serverGuidance().text(), NoticeKind::Error);
    } else if (!m_baseNotice.isEmpty()) {
        setNotice(m_baseNotice, m_baseKind);
    } else {
        clearNotice();
    }
}

} // namespace scrism
