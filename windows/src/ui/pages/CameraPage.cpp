#include "CameraPage.h"

#include "adb/DeviceManager.h"
#include "core/SettingsStore.h"
#include "scrcpy/CameraInfo.h"
#include "scrcpy/CameraLister.h"
#include "scrcpy/ScrcpyEnvironment.h"
#include "ui/widgets/Card.h"
#include "ui/widgets/FormHelpers.h"
#include "ui/widgets/StatusBadge.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSignalBlocker>

namespace scrism {

namespace {

constexpr QLatin1String kMaxPrefix("max:"); // data of the "Up to N px" items

// Frame rates offered before the phone was asked which ones its camera has.
constexpr int kFallbackFps[] = {15, 24, 30, 60};
// "Up to N px" limits offered before the phone was asked for its sizes.
constexpr int kFallbackLimits[] = {1920, 1280, 800};

QString facingKey(CameraFacing facing) {
    return facing == CameraFacing::Front ? QStringLiteral("front") : QStringLiteral("back");
}

} // namespace

CameraPage::CameraPage(CameraSession& session, CameraLister& lister,
                       ScrcpyEnvironment& environment, DeviceManager& devices,
                       SettingsStore& store, QWidget* parent)
    : SectionPage(tr("Camera"),
                  tr("Show the camera of the Android phone on this computer. The live picture "
                     "opens in its own window. Needs Android 12 or newer."),
                  parent),
      m_session(session),
      m_lister(lister),
      m_env(environment),
      m_devices(devices),
      m_store(store),
      m_applied(store.settings()) {
    // Status
    auto* status = new Card(tr("Status"));
    auto* statusForm = form::makeForm(this);
    m_deviceLabel = new QLabel();
    m_deviceLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_scrcpyBadge = new StatusBadge();
    m_androidBadge = new StatusBadge();
    m_sessionBadge = new StatusBadge();
    m_camerasLabel = new QLabel();
    m_camerasLabel->setWordWrap(true);
    form::addRow(statusForm, tr("Device"), m_deviceLabel);
    form::addRow(statusForm, tr("scrcpy"), m_scrcpyBadge);
    form::addRow(statusForm, tr("Android version"), m_androidBadge);
    form::addRow(statusForm, tr("Camera mirroring"), m_sessionBadge);
    form::addRow(statusForm, tr("Cameras on the phone"), m_camerasLabel);
    status->body()->addLayout(statusForm);
    content()->addWidget(status);

    // Camera
    auto* source = new Card(tr("Camera"));
    auto* sourceForm = form::makeForm(this);
    m_facing = new QComboBox();
    m_lens = new QComboBox();
    form::addRow(sourceForm, tr("Direction"), m_facing);
    form::addRow(sourceForm, tr("Camera device"), m_lens);
    source->body()->addLayout(sourceForm);
    m_detectButton = new QPushButton(tr("Detect cameras"));
    m_detectButton->setObjectName(QStringLiteral("CameraDetect"));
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
    m_microphone = new QCheckBox(tr("Also play the phone's microphone"));
    video->body()->addWidget(m_microphone);
    content()->addWidget(video);

    // Window
    auto* window = new Card(tr("Window"));
    m_fullscreen = new QCheckBox(tr("Start in fullscreen"));
    m_onTop = new QCheckBox(tr("Keep window on top"));
    m_borderless = new QCheckBox(tr("Hide window border"));
    window->body()->addWidget(m_fullscreen);
    window->body()->addWidget(m_onTop);
    window->body()->addWidget(m_borderless);
    content()->addWidget(window);

    // Buttons
    m_startButton = new QPushButton(tr("Start camera"));
    m_startButton->setProperty("primary", true); // the main action of the page
    m_startButton->setObjectName(QStringLiteral("CameraStart"));
    m_stopButton = new QPushButton(tr("Stop"));
    m_stopButton->setObjectName(QStringLiteral("CameraStop"));
    m_restartButton = new QPushButton(tr("Restart"));
    m_restartButton->setObjectName(QStringLiteral("CameraRestart"));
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

    connect(m_startButton, &QPushButton::clicked, this, &CameraPage::start);
    connect(m_stopButton, &QPushButton::clicked, &m_session, &CameraSession::stop);
    connect(m_restartButton, &QPushButton::clicked, this, &CameraPage::restart);
    connect(m_detectButton, &QPushButton::clicked, this, &CameraPage::detect);
    connect(m_facing, &QComboBox::currentIndexChanged, this, &CameraPage::onFacingChanged);
    connect(m_lens, &QComboBox::currentIndexChanged, this, &CameraPage::onLensChanged);

    connect(&m_session, &CameraSession::stateChanged, this, &CameraPage::updateUi);
    connect(&m_session, &CameraSession::ended, this, &CameraPage::updateUi);
    connect(&m_lister, &CameraLister::changed, this, &CameraPage::onListerChanged);
    connect(&m_env, &ScrcpyEnvironment::changed, this, &CameraPage::updateUi);
    connect(&m_devices, &DeviceManager::devicesChanged, this, &CameraPage::updateUi);
    // The list of cameras belongs to one phone.
    connect(&m_devices, &DeviceManager::selectionChanged, this, [this] {
        if (m_lister.serial() != m_devices.selectedSerial()) {
            m_lister.clear();
        }
        updateUi();
    });
    // New defaults saved on the Settings page become the values shown here, but
    // only the ones that changed, so a save does not undo choices made on this page.
    connect(&m_store, &SettingsStore::changed, this,
            [this](const AppSettings& s) { applyDefaults(s); });

    updateUi();
}

void CameraPage::applyDefaults(const AppSettings& s) {
    // Only what changed in the settings is applied (everything the first time), so
    // saving the Settings page does not undo choices made on this page.
    if (!m_defaultsDone || m_applied.camera != s.camera) {
        const int index = m_facing->findData(facingKey(s.camera));
        if (index >= 0) {
            m_facing->setCurrentIndex(index);
        }
    }
    if (!m_defaultsDone || m_applied.bitrateMbps != s.bitrateMbps) {
        form::selectValue(m_bitrate, s.bitrateMbps, tr("%1 Mbps").arg(s.bitrateMbps));
    }
    if (!m_defaultsDone || m_applied.previewFullscreen != s.previewFullscreen) {
        m_fullscreen->setChecked(s.previewFullscreen);
    }
    if (!m_defaultsDone || m_applied.previewAlwaysOnTop != s.previewAlwaysOnTop) {
        m_onTop->setChecked(s.previewAlwaysOnTop);
    }
    if (!m_defaultsDone || m_applied.previewBorderless != s.previewBorderless) {
        m_borderless->setChecked(s.previewBorderless);
    }
    m_applied = s;
    m_defaultsDone = true;
}

bool CameraPage::listIsCurrent() const {
    return m_lister.state() == CameraLister::State::Done &&
           m_lister.serial() == m_devices.selectedSerial();
}

const CameraInfo* CameraPage::chosenCamera() const {
    if (!listIsCurrent()) {
        return nullptr;
    }
    const QString id = m_lens->currentData().toString();
    if (!id.isEmpty()) {
        return m_lister.find(id);
    }
    return m_lister.firstFacing(m_facing->currentData().toString());
}

void CameraPage::rebuildFacing() {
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

void CameraPage::rebuildLens() {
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

void CameraPage::rebuildChoices() {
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

CameraOptions CameraPage::currentOptions() const {
    CameraOptions o;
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
    o.microphone = m_microphone->isChecked();
    o.fullscreen = m_fullscreen->isChecked();
    o.alwaysOnTop = m_onTop->isChecked();
    o.borderless = m_borderless->isChecked();
    return o;
}

void CameraPage::onFacingChanged() {
    rebuildLens();
}

void CameraPage::onLensChanged() {
    rebuildChoices();
}

void CameraPage::onListerChanged() {
    rebuildFacing();
    rebuildLens();
    updateUi();
}

void CameraPage::start() {
    Guidance why;
    if (m_session.start(currentOptions(), &why)) {
        m_refusal = {};
    } else {
        m_refusal = why;
    }
    updateUi();
}

void CameraPage::restart() {
    m_refusal = {};
    m_session.restart(currentOptions());
    updateUi();
}

void CameraPage::detect() {
    m_refusal = {};
    m_lister.refresh();
    updateUi();
}

void CameraPage::updateUi() {
    // scrcpy
    switch (m_env.state()) {
        case ScrcpyEnvironment::State::Ready:
            if (m_env.capabilities().supportsCamera()) {
                m_scrcpyBadge->setStatus(tr("Ready (%1)").arg(m_env.capabilities().version),
                                         StatusBadge::Kind::Ok);
            } else {
                m_scrcpyBadge->setStatus(tr("Too old for camera (%1)")
                                             .arg(m_env.capabilities().version),
                                         StatusBadge::Kind::Warning);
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

    // Session
    const CameraSession::State state = m_session.state();
    switch (state) {
        case CameraSession::State::Starting:
            m_sessionBadge->setStatus(tr("Starting"), StatusBadge::Kind::Neutral);
            break;
        case CameraSession::State::Running:
            m_sessionBadge->setStatus(tr("Running"), StatusBadge::Kind::Ok);
            break;
        case CameraSession::State::Stopping:
            m_sessionBadge->setStatus(tr("Stopping"), StatusBadge::Kind::Neutral);
            break;
        case CameraSession::State::Idle:
            switch (m_session.lastEnd().kind) {
                case CameraSession::End::DeviceLost:
                    m_sessionBadge->setStatus(tr("Phone disconnected"), StatusBadge::Kind::Error);
                    break;
                case CameraSession::End::Failed:
                    m_sessionBadge->setStatus(tr("Failed"), StatusBadge::Kind::Error);
                    break;
                case CameraSession::End::Closed:
                    m_sessionBadge->setStatus(tr("Window closed"), StatusBadge::Kind::Neutral);
                    break;
                case CameraSession::End::Stopped:
                case CameraSession::End::None:
                    m_sessionBadge->setStatus(tr("Stopped"), StatusBadge::Kind::Neutral);
                    break;
            }
            break;
    }

    // The cameras the phone reported
    switch (m_lister.state()) {
        case CameraLister::State::Idle:
            m_camerasLabel->setText(tr("Not asked yet. Detect cameras lists what the phone offers."));
            break;
        case CameraLister::State::Listing:
            m_camerasLabel->setText(tr("Asking the phone..."));
            break;
        case CameraLister::State::Done: {
            QStringList parts;
            for (const CameraInfo& camera : m_lister.cameras()) {
                parts << tr("%1 (%2)").arg(camera.id, camera.facing);
            }
            m_camerasLabel->setText(tr("%n camera(s): %1", nullptr,
                                       static_cast<int>(m_lister.cameras().size()))
                                        .arg(parts.join(QStringLiteral(", "))));
            break;
        }
        case CameraLister::State::Failed:
            m_camerasLabel->setText(tr("Not detected: %1").arg(m_lister.problem().what));
            break;
    }

    // Buttons
    const std::optional<Guidance> blocker = m_session.blocker();
    const bool active = state == CameraSession::State::Starting ||
                        state == CameraSession::State::Running;
    m_startButton->setEnabled(!blocker.has_value());
    m_stopButton->setEnabled(active);
    m_restartButton->setEnabled(active);
    m_detectButton->setEnabled(!m_lister.blocker().has_value());

    // Why Start is not available, when it is about the phone or scrcpy's age (a
    // missing or broken scrcpy is shown in the banner).
    QString hint;
    if (blocker.has_value() && state == CameraSession::State::Idle && m_env.ready()) {
        hint = blocker->what;
        if (!blocker->action.isEmpty()) {
            hint += QLatin1Char(' ') + blocker->action;
        }
    }
    m_hint->setText(hint);
    m_hint->setVisible(!hint.isEmpty());

    refreshNotice();
    refreshDetails();
}

void CameraPage::refreshNotice() {
    const CameraSession::State state = m_session.state();
    const CameraSession::Ended& end = m_session.lastEnd();

    if (!m_refusal.isEmpty() && state == CameraSession::State::Idle) {
        setNotice(m_refusal.text(), NoticeKind::Warning);
    } else if (state == CameraSession::State::Idle && end.isProblem()) {
        setNotice(end.guidance.text(), NoticeKind::Error);
    } else if (m_env.state() == ScrcpyEnvironment::State::NotFound ||
               m_env.state() == ScrcpyEnvironment::State::Failed) {
        setNotice(m_env.problem().text(), NoticeKind::Warning);
    } else if (m_lister.state() == CameraLister::State::Failed &&
               !m_lister.problem().isEmpty()) {
        setNotice(m_lister.problem().text(), NoticeKind::Warning);
    } else if (!m_session.skippedOptions().isEmpty() && state != CameraSession::State::Idle) {
        setNotice(tr("This scrcpy does not support these options, so they were not used: %1")
                      .arg(m_session.skippedOptions().join(QStringLiteral(", "))),
                  NoticeKind::Warning);
    } else {
        clearNotice();
    }
}

void CameraPage::refreshDetails() {
    const CameraSession::Ended& end = m_session.lastEnd();
    const bool show = m_session.state() == CameraSession::State::Idle && end.isProblem() &&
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
