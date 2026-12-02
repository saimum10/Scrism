#include "WebcamPage.h"

#include "adb/DeviceManager.h"
#include "core/SettingsStore.h"
#include "scrcpy/CameraInfo.h"
#include "scrcpy/CameraLister.h"
#include "scrcpy/ScrcpyEnvironment.h"
#include "ui/widgets/Card.h"
#include "ui/widgets/FormHelpers.h"
#include "ui/widgets/NoticeBox.h"
#include "ui/widgets/StatusBadge.h"
#include "v4l2/V4l2Monitor.h"

#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QFormLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QShowEvent>
#include <QSignalBlocker>
#include <QStandardItemModel>

namespace scrism {

namespace {

constexpr QLatin1String kMaxPrefix("max:"); // data of the "Up to N px" items

// Offered before the phone was asked which sizes and frame rates its camera has.
constexpr int kFallbackFps[] = {15, 24, 30, 60};
constexpr int kFallbackLimits[] = {1920, 1280, 800};

QString facingKey(CameraFacing facing) {
    return facing == CameraFacing::Front ? QStringLiteral("front") : QStringLiteral("back");
}

QString moduleStateText(V4l2State state) {
    switch (state) {
        case V4l2State::Unknown:
            return QObject::tr("Checking");
        case V4l2State::Unsupported:
            return QObject::tr("Not supported here");
        case V4l2State::ModuleMissing:
            return QObject::tr("Not installed");
        case V4l2State::ModuleNotLoaded:
            return QObject::tr("Not loaded");
        case V4l2State::NoFreeDevice:
            return QObject::tr("Loaded, no camera");
        case V4l2State::PermissionDenied:
            return QObject::tr("No permission");
        case V4l2State::Ready:
            return QObject::tr("Ready");
    }
    return {};
}

} // namespace

WebcamPage::WebcamPage(WebcamSession& session, CameraSession& camera, CameraLister& lister,
                       V4l2Monitor& monitor, V4l2ModuleLoader& loader,
                       ScrcpyEnvironment& environment, DeviceManager& devices,
                       SettingsStore& store, QWidget* parent)
    : SectionPage(tr("Virtual Webcam"),
                  tr("Use the Android camera as a webcam in other programs (video calls, "
                     "recording, streaming). Needs Android 12 or newer and the v4l2loopback "
                     "kernel module."),
                  parent),
      m_session(session),
      m_camera(camera),
      m_lister(lister),
      m_monitor(monitor),
      m_loader(loader),
      m_env(environment),
      m_devices(devices),
      m_store(store),
      m_applied(store.settings()) {
    m_confirm = [this](const QString& command) {
        const QMessageBox::StandardButton answer = QMessageBox::question(
            this, tr("Load the virtual webcam module"),
            tr("Scrism will ask the system to run this command as administrator:\n\n%1\n\nThe "
               "system asks for your password in its own dialog; Scrism never sees it. "
               "Continue?")
                .arg(command),
            QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel);
        return answer == QMessageBox::Yes;
    };

    // Status
    auto* status = new Card(tr("Status"));
    auto* statusForm = form::makeForm(this);
    m_deviceLabel = new QLabel();
    m_deviceLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_scrcpyBadge = new StatusBadge();
    m_androidBadge = new StatusBadge();
    m_moduleBadge = new StatusBadge();
    m_sessionBadge = new StatusBadge();
    m_outputLabel = new QLabel();
    m_outputLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    form::addRow(statusForm, tr("Device"), m_deviceLabel);
    form::addRow(statusForm, tr("scrcpy"), m_scrcpyBadge);
    form::addRow(statusForm, tr("Android version"), m_androidBadge);
    form::addRow(statusForm, tr("v4l2loopback"), m_moduleBadge);
    form::addRow(statusForm, tr("Stream status"), m_sessionBadge);
    form::addRow(statusForm, tr("Sending to"), m_outputLabel);
    status->body()->addLayout(statusForm);
    content()->addWidget(status);

    // Virtual camera
    auto* device = new Card(tr("Virtual camera"));
    auto* deviceForm = form::makeForm(this);
    m_video = new QComboBox();
    m_video->setObjectName(QStringLiteral("WebcamDevice"));
    m_video->setToolTip(tr("Only v4l2loopback devices can receive the phone camera. Real "
                           "cameras are listed but never used."));
    form::addRow(deviceForm, tr("Video device"), m_video);
    device->body()->addLayout(deviceForm);

    m_moduleBox = new NoticeBox();
    m_moduleBox->setObjectName(QStringLiteral("WebcamModuleBox"));
    device->body()->addWidget(m_moduleBox);

    m_commandTitle = new QLabel();
    m_commandTitle->setObjectName(QStringLiteral("Muted"));
    device->body()->addWidget(m_commandTitle);
    m_command = new QLineEdit();
    m_command->setObjectName(QStringLiteral("WebcamCommand"));
    m_command->setReadOnly(true);
    m_copyButton = new QPushButton(tr("Copy"));
    m_copyButton->setObjectName(QStringLiteral("WebcamCopy"));
    auto* commandRow = new QHBoxLayout();
    commandRow->addWidget(m_command, 1);
    commandRow->addWidget(m_copyButton);
    device->body()->addLayout(commandRow);
    m_adviceNote = new QLabel();
    m_adviceNote->setObjectName(QStringLiteral("Muted"));
    m_adviceNote->setWordWrap(true);
    device->body()->addWidget(m_adviceNote);

    m_loadButton = new QPushButton(tr("Load module"));
    m_loadButton->setObjectName(QStringLiteral("WebcamLoad"));
    m_loadButton->setToolTip(
        tr("Load v4l2loopback with one virtual camera. The system asks for your password."));
    m_refreshButton = new QPushButton(tr("Refresh"));
    m_refreshButton->setObjectName(QStringLiteral("WebcamRefresh"));
    m_refreshButton->setToolTip(tr("Look for video devices again"));
    auto* moduleButtons = new QHBoxLayout();
    moduleButtons->addWidget(m_loadButton);
    moduleButtons->addWidget(m_refreshButton);
    moduleButtons->addStretch(1);
    device->body()->addLayout(moduleButtons);
    content()->addWidget(device);

    // Camera
    auto* source = new Card(tr("Phone camera"));
    auto* sourceForm = form::makeForm(this);
    m_facing = new QComboBox();
    m_lens = new QComboBox();
    form::addRow(sourceForm, tr("Direction"), m_facing);
    form::addRow(sourceForm, tr("Camera device"), m_lens);
    source->body()->addLayout(sourceForm);
    m_detectButton = new QPushButton(tr("Detect cameras"));
    m_detectButton->setObjectName(QStringLiteral("WebcamDetect"));
    m_detectButton->setToolTip(
        tr("Ask the phone which cameras, sizes and frame rates it offers. Optional."));
    auto* detectRow = new QHBoxLayout();
    detectRow->addWidget(m_detectButton);
    detectRow->addStretch(1);
    source->body()->addLayout(detectRow);
    content()->addWidget(source);

    // Video
    auto* video = new Card(tr("Video"));
    auto* videoForm = form::makeForm(this);
    m_size = new QComboBox();
    m_fps = new QComboBox();
    m_bitrate = new QComboBox();
    form::fillBitrate(m_bitrate);
    m_orientation = new QComboBox();
    m_orientation->setToolTip(tr("Turns the picture that other programs receive"));
    m_orientation->addItem(tr("Automatic"), QString());
    for (int degrees : {0, 90, 180, 270}) {
        m_orientation->addItem(tr("%1\u00b0").arg(degrees), QString::number(degrees));
    }
    m_orientation->addItem(tr("Mirrored"), QStringLiteral("flip0"));
    for (int degrees : {90, 180, 270}) {
        m_orientation->addItem(tr("Mirrored, %1\u00b0").arg(degrees),
                               QStringLiteral("flip%1").arg(degrees));
    }
    form::addRow(videoForm, tr("Resolution"), m_size);
    form::addRow(videoForm, tr("Frame rate"), m_fps);
    form::addRow(videoForm, tr("Bitrate"), m_bitrate);
    form::addRow(videoForm, tr("Orientation"), m_orientation);
    video->body()->addLayout(videoForm);
    m_preview = new QCheckBox(tr("Also show a preview window"));
    m_preview->setObjectName(QStringLiteral("WebcamPreview"));
    video->body()->addWidget(m_preview);
    content()->addWidget(video);

    // Buttons
    m_startButton = new QPushButton(tr("Start virtual webcam"));
    m_startButton->setProperty("primary", true); // the main action of the page
    m_startButton->setObjectName(QStringLiteral("WebcamStart"));
    m_stopButton = new QPushButton(tr("Stop"));
    m_stopButton->setObjectName(QStringLiteral("WebcamStop"));
    m_restartButton = new QPushButton(tr("Restart"));
    m_restartButton->setObjectName(QStringLiteral("WebcamRestart"));
    m_restartButton->setToolTip(tr("Stop and start again with the values shown above"));
    auto* buttons = new QHBoxLayout();
    buttons->addWidget(m_startButton);
    buttons->addWidget(m_stopButton);
    buttons->addWidget(m_restartButton);
    buttons->addStretch(1);
    content()->addLayout(buttons);

    m_hint = new QLabel();
    m_hint->setObjectName(QStringLiteral("Muted"));
    m_hint->setWordWrap(true);
    content()->addWidget(m_hint);

    // What scrcpy printed before it failed.
    m_detailsCard = new Card(tr("Last output of scrcpy"));
    m_details = new QPlainTextEdit();
    m_details->setObjectName(QStringLiteral("LogView"));
    m_details->setReadOnly(true);
    m_details->setLineWrapMode(QPlainTextEdit::NoWrap);
    m_details->setMaximumHeight(170);
    m_detailsCard->body()->addWidget(m_details);
    m_detailsCard->hide();
    content()->addWidget(m_detailsCard);
    content()->addStretch(1);

    rebuildFacing();
    applyDefaults(m_store.settings());
    rebuildLens();
    rebuildVideoDevices();

    connect(m_startButton, &QPushButton::clicked, this, &WebcamPage::start);
    connect(m_stopButton, &QPushButton::clicked, &m_session, &WebcamSession::stop);
    connect(m_restartButton, &QPushButton::clicked, this, &WebcamPage::restart);
    connect(m_detectButton, &QPushButton::clicked, this, &WebcamPage::detect);
    connect(m_loadButton, &QPushButton::clicked, this, &WebcamPage::loadModule);
    connect(m_copyButton, &QPushButton::clicked, this, &WebcamPage::copyCommand);
    connect(m_refreshButton, &QPushButton::clicked, &m_monitor, &V4l2Monitor::refresh);
    connect(m_facing, &QComboBox::currentIndexChanged, this, &WebcamPage::onFacingChanged);
    connect(m_lens, &QComboBox::currentIndexChanged, this, &WebcamPage::onLensChanged);
    connect(m_video, &QComboBox::currentIndexChanged, this, &WebcamPage::updateUi);

    connect(&m_session, &WebcamSession::stateChanged, this, &WebcamPage::updateUi);
    connect(&m_session, &WebcamSession::ended, this, &WebcamPage::updateUi);
    connect(&m_camera, &CameraSession::stateChanged, this, &WebcamPage::updateUi);
    connect(&m_monitor, &V4l2Monitor::changed, this, &WebcamPage::onMonitorChanged);
    connect(&m_loader, &V4l2ModuleLoader::finished, this, &WebcamPage::onModuleLoaded);
    connect(&m_lister, &CameraLister::changed, this, &WebcamPage::onListerChanged);
    connect(&m_env, &ScrcpyEnvironment::changed, this, &WebcamPage::updateUi);
    connect(&m_devices, &DeviceManager::devicesChanged, this, &WebcamPage::updateUi);
    // The list of cameras belongs to one phone.
    connect(&m_devices, &DeviceManager::selectionChanged, this, [this] {
        if (m_lister.serial() != m_devices.selectedSerial()) {
            m_lister.clear();
        }
        updateUi();
    });
    // New defaults saved on the Settings page become the values shown here, but only the
    // ones that changed, so a save does not undo choices made on this page.
    connect(&m_store, &SettingsStore::changed, this,
            [this](const AppSettings& s) { applyDefaults(s); });

    updateUi();
}

void WebcamPage::setConfirmHandler(std::function<bool(const QString&)> handler) {
    m_confirm = std::move(handler);
}

void WebcamPage::showEvent(QShowEvent* event) {
    SectionPage::showEvent(event);
    // The video devices are read when the page is looked at, not in the background.
    m_monitor.refresh();
}

void WebcamPage::applyDefaults(const AppSettings& s) {
    if (!m_defaultsDone || m_applied.camera != s.camera) {
        const int index = m_facing->findData(facingKey(s.camera));
        if (index >= 0) {
            m_facing->setCurrentIndex(index);
        }
    }
    if (!m_defaultsDone || m_applied.bitrateMbps != s.bitrateMbps) {
        form::selectValue(m_bitrate, s.bitrateMbps, tr("%1 Mbps").arg(s.bitrateMbps));
    }
    m_applied = s;
    m_defaultsDone = true;
}

bool WebcamPage::listIsCurrent() const {
    return m_lister.state() == CameraLister::State::Done &&
           m_lister.serial() == m_devices.selectedSerial();
}

const CameraInfo* WebcamPage::chosenCamera() const {
    if (!listIsCurrent()) {
        return nullptr;
    }
    const QString id = m_lens->currentData().toString();
    if (!id.isEmpty()) {
        return m_lister.find(id);
    }
    return m_lister.firstFacing(m_facing->currentData().toString());
}

void WebcamPage::rebuildVideoDevices() {
    const QString previous = m_video->currentData().toString();
    const V4l2Snapshot& snap = m_monitor.snapshot();
    const QSignalBlocker blocker(m_video);
    m_video->clear();

    auto* model = qobject_cast<QStandardItemModel*>(m_video->model());
    for (const VideoDevice& d : snap.devices) {
        QString text = d.label();
        if (!d.loopback) {
            text = d.identified ? tr("%1 - not a virtual camera").arg(text)
                                : tr("%1 - cannot be checked").arg(text);
        } else if (!d.writable) {
            text = tr("%1 - no permission").arg(text);
        }
        m_video->addItem(text, d.path);
        if (!d.usable() && model) {
            model->item(m_video->count() - 1)->setEnabled(false);
        }
    }
    if (m_video->count() == 0) {
        m_video->addItem(tr("No video device"), QString());
        if (model) {
            model->item(0)->setEnabled(false);
        }
        return;
    }

    // The earlier choice, else the one used last time, else the first usable device.
    int index = m_video->findData(previous);
    if (index < 0 || !snap.find(previous) || !snap.find(previous)->usable()) {
        index = m_video->findData(m_store.lastWebcamDevice());
    }
    if (index < 0 || !snap.find(m_video->itemData(index).toString()) ||
        !snap.find(m_video->itemData(index).toString())->usable()) {
        index = -1;
        for (int i = 0; i < m_video->count(); ++i) {
            const VideoDevice* d = snap.find(m_video->itemData(i).toString());
            if (d && d->usable()) {
                index = i;
                break;
            }
        }
    }
    m_video->setCurrentIndex(index >= 0 ? index : 0);
}

void WebcamPage::rebuildFacing() {
    const QString previous = m_facing->currentData().toString();
    const QSignalBlocker blocker(m_facing);
    m_facing->clear();
    m_facing->addItem(facingText(QStringLiteral("back")), QStringLiteral("back"));
    m_facing->addItem(facingText(QStringLiteral("front")), QStringLiteral("front"));
    if (listIsCurrent() && m_lister.firstFacing(QStringLiteral("external")) != nullptr) {
        m_facing->addItem(facingText(QStringLiteral("external")), QStringLiteral("external"));
    }
    const int index = m_facing->findData(previous);
    m_facing->setCurrentIndex(index >= 0 ? index : 0);
}

void WebcamPage::rebuildLens() {
    const QString previous = m_lens->currentData().toString();
    const QString facing = m_facing->currentData().toString();
    {
        const QSignalBlocker blocker(m_lens);
        m_lens->clear();
        m_lens->addItem(tr("Automatic"), QString());
        if (listIsCurrent()) {
            for (const CameraInfo& camera : m_lister.cameras()) {
                if (camera.facing == facing) {
                    m_lens->addItem(camera.label(), camera.id);
                }
            }
        }
        const int index = m_lens->findData(previous);
        m_lens->setCurrentIndex(index >= 0 ? index : 0);
    }
    rebuildChoices();
}

void WebcamPage::rebuildChoices() {
    const CameraInfo* camera = chosenCamera();
    const QString previousSize = m_size->currentData().toString();
    const int previousFps = m_fps->count() > 0 ? form::currentValue(m_fps) : 0;

    m_size->clear();
    m_size->addItem(tr("Automatic"), QString());
    for (int limit : kFallbackLimits) {
        m_size->addItem(tr("Up to %1 px").arg(limit), QStringLiteral("max:%1").arg(limit));
    }
    if (camera && !camera->sizes.isEmpty()) {
        m_size->insertSeparator(m_size->count());
        for (const CameraSize& size : camera->sizes) {
            m_size->addItem(size.text(), size.text());
        }
    }
    const int sizeIndex = m_size->findData(previousSize);
    m_size->setCurrentIndex(sizeIndex >= 0 ? sizeIndex : 0);

    m_fps->clear();
    m_fps->addItem(tr("Automatic"), 0);
    if (camera && !camera->fps.isEmpty()) {
        for (int fps : camera->fps) {
            m_fps->addItem(tr("%1 fps").arg(fps), fps);
        }
    } else {
        for (int fps : kFallbackFps) {
            m_fps->addItem(tr("%1 fps").arg(fps), fps);
        }
    }
    const int fpsIndex = m_fps->findData(previousFps);
    m_fps->setCurrentIndex(fpsIndex >= 0 ? fpsIndex : 0);
}

WebcamOptions WebcamPage::currentOptions() const {
    WebcamOptions o;
    o.videoDevice = m_video->currentData().toString();
    o.facing = m_facing->currentData().toString();
    o.cameraId = m_lens->currentData().toString();
    const QString size = m_size->currentData().toString();
    if (size.startsWith(kMaxPrefix)) {
        o.maxSize = size.mid(kMaxPrefix.size()).toInt();
    } else {
        o.size = size;
    }
    o.fps = form::currentValue(m_fps);
    o.bitrateMbps = form::currentValue(m_bitrate);
    o.orientation = m_orientation->currentData().toString();
    o.preview = m_preview->isChecked();
    return o;
}

void WebcamPage::onFacingChanged() {
    rebuildLens();
}

void WebcamPage::onLensChanged() {
    rebuildChoices();
}

void WebcamPage::onListerChanged() {
    rebuildFacing();
    rebuildLens();
    updateUi();
}

void WebcamPage::onMonitorChanged() {
    rebuildVideoDevices();
    updateUi();
}

void WebcamPage::start() {
    Guidance why;
    const WebcamOptions options = currentOptions();
    if (m_session.start(options, &why)) {
        m_refusal = {};
        m_store.saveLastWebcamDevice(options.videoDevice);
    } else {
        m_refusal = why;
    }
    updateUi();
}

void WebcamPage::restart() {
    m_refusal = {};
    m_session.restart(currentOptions());
    updateUi();
}

void WebcamPage::detect() {
    m_refusal = {};
    m_lister.refresh();
    updateUi();
}

void WebcamPage::loadModule() {
    const V4l2Snapshot& snap = m_monitor.snapshot();
    const int number = freeVideoNumber(snap);
    if (!m_confirm(loadModuleCommandText(number))) {
        return;
    }
    Guidance why;
    m_loadMessage.clear();
    if (!m_loader.start(number, snap.secureBoot, &why)) {
        m_loadMessage = why.text();
        m_loadKind = static_cast<int>(NoticeBox::Kind::Error);
    }
    updateUi();
}

void WebcamPage::onModuleLoaded(const V4l2ModuleLoader::Result& result) {
    if (result.ok) {
        m_loadMessage.clear();
    } else if (result.cancelled) {
        m_loadMessage = result.guidance.text();
        m_loadKind = static_cast<int>(NoticeBox::Kind::Warning);
    } else {
        m_loadMessage = result.guidance.text();
        m_loadKind = static_cast<int>(NoticeBox::Kind::Error);
    }
    // Whatever happened, the system is the judge: look again.
    m_monitor.refresh();
    updateUi();
}

void WebcamPage::copyCommand() {
    if (QClipboard* clipboard = QGuiApplication::clipboard()) {
        clipboard->setText(m_command->text());
    }
}

void WebcamPage::refreshModule() {
    const V4l2Snapshot& snap = m_monitor.snapshot();
    const bool probed = m_monitor.probed();
    const V4l2State state = probed ? snap.state : V4l2State::Unknown;

    m_moduleBadge->setStatus(
        moduleStateText(state),
        state == V4l2State::Ready
            ? StatusBadge::Kind::Ok
            : (state == V4l2State::Unknown ? StatusBadge::Kind::Neutral
                                           : StatusBadge::Kind::Warning));

    // The box: what is wrong, or that the camera is ready, or the result of Load module.
    if (m_loader.busy()) {
        m_moduleBox->setNotice(tr("Waiting for the system's password dialog..."),
                               NoticeBox::Kind::Info);
    } else if (!m_loadMessage.isEmpty()) {
        m_moduleBox->setNotice(m_loadMessage, static_cast<NoticeBox::Kind>(m_loadKind));
    } else if (!probed) {
        m_moduleBox->setNotice(tr("Looking for video devices..."), NoticeBox::Kind::Info);
    } else if (state == V4l2State::Ready) {
        m_moduleBox->setNotice(
            tr("%n virtual camera(s) ready. Other programs will see it as a webcam once the "
               "stream is started.",
               nullptr, static_cast<int>(snap.usableDevices().size())),
            NoticeBox::Kind::Ok);
    } else {
        m_moduleBox->setNotice(v4l2Guidance(snap).text(), NoticeBox::Kind::Warning);
    }

    // The command to copy: how to install, or how to load, depending on the state.
    QString title;
    QString command;
    QString note;
    if (probed && state == V4l2State::ModuleMissing && snap.kernelModulesFolder) {
        const InstallAdvice advice = systemInstallAdvice();
        title = tr("Install command");
        command = advice.command;
        note = advice.note;
    } else if (probed && state == V4l2State::ModuleNotLoaded) {
        title = tr("Or run this in a terminal");
        command = loadModuleCommandText(freeVideoNumber(snap));
    }
    m_commandTitle->setText(title);
    m_commandTitle->setVisible(!title.isEmpty() && !command.isEmpty());
    m_command->setText(command);
    m_command->setVisible(!command.isEmpty());
    m_copyButton->setVisible(!command.isEmpty());
    m_adviceNote->setText(note);
    m_adviceNote->setVisible(!note.isEmpty());

    m_loadButton->setVisible(probed && state == V4l2State::ModuleNotLoaded);
    m_loadButton->setEnabled(!m_loader.busy() && m_loader.available());
    if (!m_loader.available()) {
        m_loadButton->setToolTip(tr("pkexec was not found. Run the command shown below in a "
                                    "terminal."));
    }
    m_refreshButton->setEnabled(!m_monitor.scanning());
}

void WebcamPage::updateUi() {
    // scrcpy
    switch (m_env.state()) {
        case ScrcpyEnvironment::State::Ready:
            if (!m_env.capabilities().supportsCamera()) {
                m_scrcpyBadge->setStatus(
                    tr("Too old for camera (%1)").arg(m_env.capabilities().version),
                    StatusBadge::Kind::Warning);
            } else if (!m_env.capabilities().supports(QStringLiteral("--v4l2-sink"))) {
                m_scrcpyBadge->setStatus(tr("No webcam output (%1)")
                                             .arg(m_env.capabilities().version),
                                         StatusBadge::Kind::Warning);
            } else {
                m_scrcpyBadge->setStatus(tr("Ready (%1)").arg(m_env.capabilities().version),
                                         StatusBadge::Kind::Ok);
            }
            break;
        case ScrcpyEnvironment::State::Probing:
        case ScrcpyEnvironment::State::Unknown:
            m_scrcpyBadge->setStatus(tr("Checking"), StatusBadge::Kind::Neutral);
            break;
        case ScrcpyEnvironment::State::NotFound:
            m_scrcpyBadge->setStatus(tr("Not found"), StatusBadge::Kind::Error);
            break;
        case ScrcpyEnvironment::State::Failed:
            m_scrcpyBadge->setStatus(tr("Not usable"), StatusBadge::Kind::Error);
            break;
    }

    // Device and its Android version
    const QString dash = QStringLiteral("\u2014");
    if (!m_devices.hasSelection()) {
        m_deviceLabel->setText(tr("No device selected"));
        m_androidBadge->setStatus(dash, StatusBadge::Kind::Neutral);
    } else {
        const AdbDevice d = m_devices.selectedDevice();
        m_deviceLabel->setText(
            QStringLiteral("%1  \u00b7  %2").arg(d.fullName(), stateText(d.state)));
        const QString release =
            d.androidRelease.isEmpty() ? tr("API %1").arg(d.sdk) : d.androidRelease;
        if (d.sdk <= 0) {
            m_androidBadge->setStatus(tr("Unknown"), StatusBadge::Kind::Neutral);
        } else if (d.sdk >= kCameraMinSdk) {
            m_androidBadge->setStatus(tr("Android %1, supported").arg(release),
                                      StatusBadge::Kind::Ok);
        } else {
            m_androidBadge->setStatus(tr("Android %1, too old").arg(release),
                                      StatusBadge::Kind::Error);
        }
    }

    // Stream
    const WebcamSession::State state = m_session.state();
    switch (state) {
        case WebcamSession::State::Starting:
            m_sessionBadge->setStatus(tr("Starting"), StatusBadge::Kind::Neutral);
            break;
        case WebcamSession::State::Running:
            m_sessionBadge->setStatus(tr("Streaming"), StatusBadge::Kind::Ok);
            break;
        case WebcamSession::State::Stopping:
            m_sessionBadge->setStatus(tr("Stopping"), StatusBadge::Kind::Neutral);
            break;
        case WebcamSession::State::Idle:
            switch (m_session.lastEnd().kind) {
                case WebcamSession::End::DeviceLost:
                    m_sessionBadge->setStatus(tr("Phone disconnected"), StatusBadge::Kind::Error);
                    break;
                case WebcamSession::End::Failed:
                    m_sessionBadge->setStatus(tr("Failed"), StatusBadge::Kind::Error);
                    break;
                case WebcamSession::End::Closed:
                    m_sessionBadge->setStatus(tr("Ended"), StatusBadge::Kind::Neutral);
                    break;
                case WebcamSession::End::Stopped:
                case WebcamSession::End::None:
                    m_sessionBadge->setStatus(tr("Stopped"), StatusBadge::Kind::Neutral);
                    break;
            }
            break;
    }
    const VideoDevice* sending = m_session.active()
                                     ? m_monitor.snapshot().find(m_session.videoDevice())
                                     : nullptr;
    m_outputLabel->setText(!m_session.active()
                               ? dash
                               : (sending ? sending->label() : m_session.videoDevice()));

    refreshModule();

    // Buttons
    const std::optional<Guidance> blocker = m_session.blocker();
    const bool active = state == WebcamSession::State::Starting ||
                        state == WebcamSession::State::Running;
    const bool cameraBusy = m_camera.active() && state == WebcamSession::State::Idle;
    const bool haveDevice = !m_video->currentData().toString().isEmpty();
    m_startButton->setEnabled(!blocker.has_value() && !cameraBusy && haveDevice);
    m_stopButton->setEnabled(active);
    m_restartButton->setEnabled(active);
    m_detectButton->setEnabled(!m_lister.blocker().has_value());

    // Why Start is not available, when it is not about the module (the module box says
    // that). A missing or broken scrcpy is shown in the banner.
    QString hint;
    if (state == WebcamSession::State::Idle && m_env.ready()) {
        if (cameraBusy) {
            hint = tr("Camera mirroring is using the phone camera. Stop it first; the phone "
                      "camera serves one program at a time.");
        } else if (blocker.has_value() &&
                   (!m_monitor.probed() || blocker->what != v4l2Guidance(m_monitor.snapshot()).what)) {
            hint = blocker->what;
            if (!blocker->action.isEmpty()) {
                hint += QLatin1Char(' ') + blocker->action;
            }
        } else if (!blocker.has_value() && !haveDevice) {
            hint = tr("Choose a virtual camera above.");
        }
    }
    m_hint->setText(hint);
    m_hint->setVisible(!hint.isEmpty());

    refreshNotice();
    refreshDetails();
}

void WebcamPage::refreshNotice() {
    const WebcamSession::State state = m_session.state();
    const WebcamSession::Ended& end = m_session.lastEnd();

    if (!m_refusal.isEmpty() && state == WebcamSession::State::Idle) {
        setNotice(m_refusal.text(), NoticeKind::Warning);
    } else if (state == WebcamSession::State::Idle && end.isProblem()) {
        setNotice(end.guidance.text(), NoticeKind::Error);
    } else if (m_env.state() == ScrcpyEnvironment::State::NotFound ||
               m_env.state() == ScrcpyEnvironment::State::Failed) {
        setNotice(m_env.problem().text(), NoticeKind::Warning);
    } else if (m_lister.state() == CameraLister::State::Failed && !m_lister.problem().isEmpty()) {
        setNotice(m_lister.problem().text(), NoticeKind::Warning);
    } else if (!m_session.skippedOptions().isEmpty() && state != WebcamSession::State::Idle) {
        setNotice(tr("This scrcpy does not support these options, so they were not used: %1")
                      .arg(m_session.skippedOptions().join(QStringLiteral(", "))),
                  NoticeKind::Warning);
    } else {
        clearNotice();
    }
}

void WebcamPage::refreshDetails() {
    const WebcamSession::Ended& end = m_session.lastEnd();
    const bool show = m_session.state() == WebcamSession::State::Idle && end.isProblem() &&
                      !end.lastLines.isEmpty();
    if (show) {
        const QStringList lines = end.lastLines.size() > 20
                                      ? end.lastLines.mid(end.lastLines.size() - 20)
                                      : end.lastLines;
        const QString text = lines.join(QLatin1Char('\n'));
        if (m_details->toPlainText() != text) {
            m_details->setPlainText(text);
        }
    }
    m_detailsCard->setVisible(show);
}

} // namespace scrism
