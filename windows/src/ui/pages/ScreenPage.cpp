#include "ScreenPage.h"

#include "adb/DeviceManager.h"
#include "core/SettingsStore.h"
#include "scrcpy/ScreenshotService.h"
#include "scrcpy/ScrcpyEnvironment.h"
#include "ui/widgets/Card.h"
#include "ui/widgets/FormHelpers.h"
#include "ui/widgets/StatusBadge.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>

namespace scrism {

ScreenPage::ScreenPage(ScreenSession& session, ScreenshotService& screenshots,
                       ScrcpyEnvironment& environment, DeviceManager& devices,
                       SettingsStore& store, const AppPaths& paths, QWidget* parent)
    : SectionPage(tr("Screen"),
                  tr("Mirror and control the Android screen on this computer. The live picture "
                     "opens in its own window."),
                  parent),
      m_session(session),
      m_shots(screenshots),
      m_env(environment),
      m_devices(devices),
      m_store(store),
      m_screenshotDir(paths.screenshotsDir) {
    // Status
    auto* status = new Card(tr("Status"));
    auto* statusForm = form::makeForm(this);
    m_deviceLabel = new QLabel();
    m_deviceLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_scrcpyBadge = new StatusBadge();
    m_sessionBadge = new StatusBadge();
    form::addRow(statusForm, tr("Device"), m_deviceLabel);
    form::addRow(statusForm, tr("scrcpy"), m_scrcpyBadge);
    form::addRow(statusForm, tr("Mirroring"), m_sessionBadge);
    status->body()->addLayout(statusForm);
    content()->addWidget(status);

    // Video
    auto* video = new Card(tr("Video"));
    auto* videoForm = form::makeForm(this);
    m_resolution = new QComboBox();
    form::fillMaxSize(m_resolution);
    m_fps = new QComboBox();
    form::fillFps(m_fps);
    m_bitrate = new QComboBox();
    form::fillBitrate(m_bitrate);
    form::addRow(videoForm, tr("Resolution"), m_resolution);
    form::addRow(videoForm, tr("Frame rate"), m_fps);
    form::addRow(videoForm, tr("Bitrate"), m_bitrate);
    video->body()->addLayout(videoForm);
    content()->addWidget(video);

    // Window
    auto* window = new Card(tr("Window"));
    auto* windowForm = form::makeForm(this);
    m_rotation = new QComboBox();
    m_rotation->addItem(tr("Automatic"), -1);
    for (int degrees : {0, 90, 180, 270}) {
        m_rotation->addItem(tr("%1\u00b0").arg(degrees), degrees);
    }
    form::addRow(windowForm, tr("Rotation"), m_rotation);
    window->body()->addLayout(windowForm);
    m_fullscreen = new QCheckBox(tr("Start in fullscreen"));
    m_onTop = new QCheckBox(tr("Keep window on top"));
    m_borderless = new QCheckBox(tr("Hide window border"));
    m_control = new QCheckBox(tr("Allow mouse and keyboard control"));
    m_control->setChecked(true);
    window->body()->addWidget(m_fullscreen);
    window->body()->addWidget(m_onTop);
    window->body()->addWidget(m_borderless);
    window->body()->addWidget(m_control);
    content()->addWidget(window);

    // Buttons
    m_startButton = new QPushButton(tr("Start mirroring"));
    m_startButton->setProperty("primary", true); // the main action of the page
    m_startButton->setObjectName(QStringLiteral("ScreenStart"));
    m_stopButton = new QPushButton(tr("Stop"));
    m_stopButton->setObjectName(QStringLiteral("ScreenStop"));
    m_restartButton = new QPushButton(tr("Restart"));
    m_restartButton->setObjectName(QStringLiteral("ScreenRestart"));
    m_restartButton->setToolTip(tr("Stop and start again with the values shown above"));
    m_shotButton = new QPushButton(tr("Screenshot"));
    m_shotButton->setObjectName(QStringLiteral("ScreenShot"));
    auto* buttons = new QHBoxLayout();
    buttons->addWidget(m_startButton);
    buttons->addWidget(m_stopButton);
    buttons->addWidget(m_restartButton);
    buttons->addWidget(m_shotButton);
    buttons->addStretch(1);
    content()->addLayout(buttons);

    m_hint = new QLabel();
    m_hint->setObjectName(QStringLiteral("Muted"));
    m_hint->setWordWrap(true);
    content()->addWidget(m_hint);
    m_shotLabel = new QLabel();
    m_shotLabel->setObjectName(QStringLiteral("Muted"));
    m_shotLabel->setWordWrap(true);
    m_shotLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_shotLabel->hide();
    content()->addWidget(m_shotLabel);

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

    applyDefaults(m_store.settings());

    connect(m_startButton, &QPushButton::clicked, this, &ScreenPage::start);
    connect(m_stopButton, &QPushButton::clicked, &m_session, &ScreenSession::stop);
    connect(m_restartButton, &QPushButton::clicked, this, &ScreenPage::restart);
    connect(m_shotButton, &QPushButton::clicked, this, &ScreenPage::takeScreenshot);
    connect(&m_shots, &ScreenshotService::finished, this, &ScreenPage::onScreenshotFinished);

    connect(&m_session, &ScreenSession::stateChanged, this, &ScreenPage::updateUi);
    connect(&m_session, &ScreenSession::ended, this, &ScreenPage::updateUi);
    connect(&m_env, &ScrcpyEnvironment::changed, this, &ScreenPage::updateUi);
    connect(&m_devices, &DeviceManager::devicesChanged, this, &ScreenPage::updateUi);
    connect(&m_devices, &DeviceManager::selectionChanged, this, &ScreenPage::updateUi);
    // New defaults saved on the Settings page become the values shown here.
    connect(&m_store, &SettingsStore::changed, this,
            [this](const AppSettings& s) { applyDefaults(s); });

    updateUi();
}

void ScreenPage::applyDefaults(const AppSettings& s) {
    form::selectValue(m_resolution, s.maxSize, tr("%1 px").arg(s.maxSize));
    form::selectValue(m_fps, s.fps, tr("%1 fps").arg(s.fps));
    form::selectValue(m_bitrate, s.bitrateMbps, tr("%1 Mbps").arg(s.bitrateMbps));
    m_fullscreen->setChecked(s.previewFullscreen);
    m_onTop->setChecked(s.previewAlwaysOnTop);
    m_borderless->setChecked(s.previewBorderless);
}

ScreenOptions ScreenPage::currentOptions() const {
    ScreenOptions o;
    o.maxSize = form::currentValue(m_resolution);
    o.fps = form::currentValue(m_fps);
    o.bitrateMbps = form::currentValue(m_bitrate);
    o.rotation = m_rotation->currentData().toInt();
    o.fullscreen = m_fullscreen->isChecked();
    o.alwaysOnTop = m_onTop->isChecked();
    o.borderless = m_borderless->isChecked();
    o.control = m_control->isChecked();
    return o;
}

void ScreenPage::start() {
    Guidance why;
    if (m_session.start(currentOptions(), &why)) {
        m_refusal = {};
    } else {
        m_refusal = why;
    }
    updateUi();
}

void ScreenPage::restart() {
    m_refusal = {};
    m_session.restart(currentOptions());
    updateUi();
}

void ScreenPage::takeScreenshot() {
    m_shotLabel->setText(tr("Taking a screenshot..."));
    m_shotLabel->show();
    if (!m_shots.capture(m_devices.selectedSerial(), m_screenshotDir)) {
        return; // one is already running; its result will be shown
    }
    updateUi();
}

void ScreenPage::onScreenshotFinished(const QString& path, const Guidance& error) {
    if (!path.isEmpty()) {
        m_shotLabel->setText(tr("Screenshot saved: %1").arg(QDir::toNativeSeparators(path)));
    } else {
        QString reason = error.text();
        reason.replace(QLatin1Char('\n'), QLatin1Char(' '));
        m_shotLabel->setText(tr("Screenshot failed. %1").arg(reason));
    }
    m_shotLabel->show();
    updateUi();
}

void ScreenPage::updateUi() {
    // scrcpy
    switch (m_env.state()) {
        case ScrcpyEnvironment::State::Ready:
            m_scrcpyBadge->setStatus(tr("Ready (%1)").arg(m_env.capabilities().version),
                                     StatusBadge::Kind::Ok);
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

    // Session
    const ScreenSession::State state = m_session.state();
    switch (state) {
        case ScreenSession::State::Starting:
            m_sessionBadge->setStatus(tr("Starting"), StatusBadge::Kind::Neutral);
            break;
        case ScreenSession::State::Running:
            m_sessionBadge->setStatus(tr("Running"), StatusBadge::Kind::Ok);
            break;
        case ScreenSession::State::Stopping:
            m_sessionBadge->setStatus(tr("Stopping"), StatusBadge::Kind::Neutral);
            break;
        case ScreenSession::State::Idle:
            switch (m_session.lastEnd().kind) {
                case ScreenSession::End::DeviceLost:
                    m_sessionBadge->setStatus(tr("Phone disconnected"), StatusBadge::Kind::Error);
                    break;
                case ScreenSession::End::Failed:
                    m_sessionBadge->setStatus(tr("Failed"), StatusBadge::Kind::Error);
                    break;
                case ScreenSession::End::Closed:
                    m_sessionBadge->setStatus(tr("Window closed"), StatusBadge::Kind::Neutral);
                    break;
                case ScreenSession::End::Stopped:
                case ScreenSession::End::None:
                    m_sessionBadge->setStatus(tr("Stopped"), StatusBadge::Kind::Neutral);
                    break;
            }
            break;
    }

    // Device
    if (!m_devices.hasSelection()) {
        m_deviceLabel->setText(tr("No device selected"));
    } else {
        const AdbDevice d = m_devices.selectedDevice();
        m_deviceLabel->setText(
            QStringLiteral("%1  \u00b7  %2").arg(d.fullName(), stateText(d.state)));
    }

    // Buttons
    const std::optional<Guidance> blocker = m_session.blocker();
    const bool active = state == ScreenSession::State::Starting ||
                        state == ScreenSession::State::Running;
    m_startButton->setEnabled(!blocker.has_value());
    m_stopButton->setEnabled(active);
    m_restartButton->setEnabled(active);
    const AdbDevice selected = m_devices.selectedDevice();
    m_shotButton->setEnabled(m_devices.hasSelection() && selected.isOnline() &&
                             !m_shots.busy());

    // Why Start is not available, when it is about the phone (scrcpy problems
    // are shown in the banner).
    QString hint;
    if (blocker.has_value() && state == ScreenSession::State::Idle && m_env.ready()) {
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

void ScreenPage::refreshNotice() {
    const ScreenSession::State state = m_session.state();
    const ScreenSession::Ended& end = m_session.lastEnd();

    if (!m_refusal.isEmpty() && state == ScreenSession::State::Idle) {
        setNotice(m_refusal.text(), NoticeKind::Warning);
    } else if (state == ScreenSession::State::Idle && end.isProblem()) {
        setNotice(end.guidance.text(), NoticeKind::Error);
    } else if (m_env.state() == ScrcpyEnvironment::State::NotFound ||
               m_env.state() == ScrcpyEnvironment::State::Failed) {
        setNotice(m_env.problem().text(), NoticeKind::Warning);
    } else if (!m_session.skippedOptions().isEmpty() && state != ScreenSession::State::Idle) {
        setNotice(tr("This scrcpy does not support these options, so they were not used: %1")
                      .arg(m_session.skippedOptions().join(QStringLiteral(", "))),
                  NoticeKind::Warning);
    } else {
        clearNotice();
    }
}

void ScreenPage::refreshDetails() {
    const ScreenSession::Ended& end = m_session.lastEnd();
    const bool show = m_session.state() == ScreenSession::State::Idle && end.isProblem() &&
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
