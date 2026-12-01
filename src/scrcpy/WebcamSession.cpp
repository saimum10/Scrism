#include "WebcamSession.h"

#include "ScrcpyEnvironment.h"
#include "ScrcpyErrors.h"
#include "WebcamPrerequisites.h"
#include "adb/DeviceManager.h"
#include "core/Logger.h"
#include "v4l2/V4l2Monitor.h"

namespace scrism {

namespace {

constexpr auto kCategory = "webcam";

// Lines scrcpy prints once the phone is connected and the video device is open. The first
// is scrcpy's own message for the v4l2 sink; the others appear when it also shows a
// preview. If none appears the session counts as running after a short time anyway.
const QStringList kReadyMarkers = {QStringLiteral("v4l2 sink started"),
                                   QStringLiteral("INFO: Texture:"),
                                   QStringLiteral("INFO: Renderer:")};

} // namespace

WebcamSession::WebcamSession(ScrcpyEnvironment& environment, DeviceManager& devices,
                             V4l2Monitor& monitor, QObject* parent)
    : QObject(parent),
      m_env(environment),
      m_devices(devices),
      m_monitor(monitor),
      m_runner(this) {
    qRegisterMetaType<WebcamSession::Ended>();
    connect(&m_runner, &ProcessRunner::stateChanged, this, &WebcamSession::onRunnerState);
    connect(&m_runner, &ProcessRunner::finished, this, &WebcamSession::onFinished);
    connect(&m_devices, &DeviceManager::devicesChanged, this, &WebcamSession::onDevicesChanged);
}

WebcamSession::~WebcamSession() = default; // ~ProcessRunner stops scrcpy

std::optional<Guidance> WebcamSession::blocker() const {
    if (m_state != State::Idle) {
        return Guidance{tr("The virtual webcam is already running."), QString(), QString()};
    }
    return webcamBlocker(m_env, m_devices, m_monitor);
}

bool WebcamSession::start(WebcamOptions options, Guidance* why) {
    auto refuse = [&](const Guidance& g) {
        if (why) {
            *why = g;
        }
        logWarn(kCategory, tr("Cannot start: %1").arg(g.what));
        return false;
    };

    if (const std::optional<Guidance> problem = blocker()) {
        return refuse(*problem);
    }
    if (options.serial.isEmpty()) {
        options.serial = m_devices.selectedSerial();
    }
    const AdbDevice* device = m_devices.find(options.serial);
    if (!device || !device->isOnline()) {
        return refuse({tr("That phone is not connected."),
                       tr("It is not in the device list, or adb does not report it as online."),
                       tr("Check the cable and the Dashboard.")});
    }

    // The video device must be one the probe knows as a writable virtual camera.
    const VideoDevice* video = m_monitor.snapshot().find(options.videoDevice);
    if (options.videoDevice.isEmpty()) {
        return refuse({tr("No virtual camera is chosen."),
                       tr("The list of virtual cameras is empty or nothing was selected."),
                       tr("Choose a virtual camera on the Virtual Webcam page.")});
    }
    if (!video) {
        return refuse({tr("The video device %1 does not exist.").arg(options.videoDevice),
                       tr("It was removed after the list was made."),
                       tr("Press Refresh and choose a device from the list.")});
    }
    if (!video->loopback) {
        return refuse({tr("%1 is not a virtual camera.").arg(video->label()),
                       video->identified
                           ? tr("It belongs to the driver \"%1\", a real camera or another "
                                "device. Scrism writes only into v4l2loopback devices.")
                                 .arg(video->driver)
                           : tr("Its driver could not be read, so it cannot be told from a real "
                                "camera."),
                       tr("Choose a v4l2loopback device from the list.")});
    }
    if (!video->writable) {
        return refuse({tr("This user may not write to %1.").arg(video->label()),
                       tr("The device file belongs to a group (usually \"video\") that this user "
                          "is not in."),
                       tr("Add yourself to that group (sudo usermod -aG video $USER), log out "
                          "and in again, then press Refresh.")});
    }

    if (options.windowTitle.isEmpty()) {
        options.windowTitle = tr("Scrism Webcam - %1").arg(device->displayName());
    }

    const BuiltArgs built = buildWebcamArgs(options, m_env.capabilities());
    if (!built.ok()) {
        return refuse({tr("The webcam settings are not valid."), built.error,
                       tr("Correct the value and start again.")});
    }
    for (const QString& s : built.skipped) {
        logWarn(kCategory, tr("Not supported by this scrcpy, so not used: %1").arg(s));
    }

    ProcessRunner::Config config;
    config.program = m_env.path();
    config.arguments = built.args;
    config.environment = m_env.processEnvironment();
    config.logCategory = QStringLiteral("scrcpy-webcam");
    config.readyMarkers = kReadyMarkers;
    // A scrcpy without a preview prints nothing that says it is up; a failure to open the
    // device comes within a second or two, so a short wait is enough.
    config.readyFallbackMs = 4000;

    logInfo(kCategory, tr("Starting the virtual webcam: %1")
                           .arg(commandLineText(config.program, config.arguments)));

    m_serial = options.serial;
    m_videoDevice = options.videoDevice;
    m_skipped = built.skipped;
    m_deviceLost = false;
    m_pendingRestart.reset();
    m_state = State::Starting;
    emit stateChanged();
    // A start that fails at once arrives through onFinished, possibly before start()
    // returns.
    m_runner.start(config);
    return true;
}

void WebcamSession::stop() {
    m_pendingRestart.reset();
    m_runner.stop();
}

void WebcamSession::restart(const WebcamOptions& options) {
    if (m_state == State::Idle) {
        start(options);
        return;
    }
    m_pendingRestart = options;
    m_runner.stop();
}

void WebcamSession::shutdown() {
    m_pendingRestart.reset();
    m_runner.stopAndWait(3000);
}

void WebcamSession::onRunnerState(ProcessRunner::State state) {
    State next = m_state;
    switch (state) {
        case ProcessRunner::State::Starting:
            next = State::Starting;
            break;
        case ProcessRunner::State::Running:
            next = State::Running;
            break;
        case ProcessRunner::State::Stopping:
            next = State::Stopping;
            break;
        case ProcessRunner::State::Idle:
            return; // handled in onFinished, which knows why
    }
    if (next != m_state) {
        m_state = next;
        emit stateChanged();
    }
}

bool WebcamSession::deviceGone() const {
    const AdbDevice* device = m_devices.find(m_serial);
    if (!device) {
        return true;
    }
    switch (device->state) {
        case DeviceState::Online:
        case DeviceState::Connecting:
            return false;
        default:
            return true;
    }
}

void WebcamSession::onDevicesChanged() {
    if (m_state != State::Starting && m_state != State::Running) {
        return;
    }
    if (deviceGone()) {
        m_deviceLost = true;
        logWarn(kCategory, tr("The device %1 is gone, stopping the virtual webcam").arg(m_serial));
        m_runner.stop();
    }
}

void WebcamSession::onFinished(const ProcessRunner::Result& result) {
    Ended summary;
    summary.exitCode = result.exitCode;
    summary.lastLines = result.lastLines;

    switch (result.outcome) {
        case ProcessRunner::Outcome::StoppedByUser:
            summary.kind = End::Stopped;
            break;
        case ProcessRunner::Outcome::ExitedNormally:
            summary.kind = End::Closed;
            break;
        case ProcessRunner::Outcome::StartFailed:
            summary.kind = End::Failed;
            summary.guidance = {tr("scrcpy could not be started."),
                                tr("%1. The file may be missing, not executable or built for "
                                   "another system.")
                                    .arg(result.errorString),
                                tr("Choose a working scrcpy under Settings.")};
            break;
        case ProcessRunner::Outcome::Failed:
        case ProcessRunner::Outcome::Crashed: {
            const ScrcpyDiagnosis diagnosis = diagnoseWebcamFailure(
                result.lastLines, result.exitCode,
                result.outcome == ProcessRunner::Outcome::Crashed);
            summary.kind =
                diagnosis.kind == ScrcpyFailure::DeviceLost ? End::DeviceLost : End::Failed;
            summary.guidance = diagnosis.guidance;
            break;
        }
    }

    // The device list is the second witness: if the phone vanished, that is the reason,
    // whatever scrcpy said about it.
    if (m_deviceLost && summary.kind != End::DeviceLost) {
        summary.kind = End::DeviceLost;
        summary.guidance = {tr("The phone was disconnected."),
                            tr("The cable was unplugged, the Wi-Fi link dropped or the phone went "
                               "to sleep."),
                            tr("Connect the phone again and start the virtual webcam.")};
    }

    m_lastEnd = summary;
    m_state = State::Idle;
    m_deviceLost = false;
    emit stateChanged();
    emit this->ended(summary);

    if (m_pendingRestart) {
        const WebcamOptions options = *m_pendingRestart;
        m_pendingRestart.reset();
        Guidance why;
        if (!start(options, &why)) {
            Ended refused;
            refused.kind = End::Failed;
            refused.guidance = why;
            m_lastEnd = refused;
            emit this->ended(refused);
        }
    }
}

} // namespace scrism
