#include "CameraSession.h"

#include "CameraPrerequisites.h"
#include "ScrcpyEnvironment.h"
#include "ScrcpyErrors.h"
#include "adb/DeviceManager.h"
#include "core/Logger.h"

namespace scrism {

namespace {

constexpr auto kCategory = "camera";

// Lines scrcpy prints once it is connected to the phone and shows the window.
const QStringList kReadyMarkers = {QStringLiteral("INFO: Texture:"),
                                   QStringLiteral("INFO: Renderer:"),
                                   QStringLiteral("[server] INFO: Device:")};

} // namespace

CameraSession::CameraSession(ScrcpyEnvironment& environment, DeviceManager& devices,
                             QObject* parent)
    : QObject(parent), m_env(environment), m_devices(devices), m_runner(this) {
    qRegisterMetaType<CameraSession::Ended>();
    connect(&m_runner, &ProcessRunner::stateChanged, this, &CameraSession::onRunnerState);
    connect(&m_runner, &ProcessRunner::finished, this, &CameraSession::onFinished);
    connect(&m_devices, &DeviceManager::devicesChanged, this, &CameraSession::onDevicesChanged);
}

CameraSession::~CameraSession() = default; // ~ProcessRunner stops scrcpy

std::optional<Guidance> CameraSession::blocker() const {
    if (m_state != State::Idle) {
        return Guidance{tr("Camera mirroring is already running."), QString(), QString()};
    }
    return cameraBlocker(m_env, m_devices);
}

bool CameraSession::start(CameraOptions options, Guidance* why) {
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
    if (options.windowTitle.isEmpty()) {
        options.windowTitle = tr("Scrism Camera - %1").arg(device->displayName());
    }

    const BuiltArgs built = buildCameraArgs(options, m_env.capabilities());
    if (!built.ok()) {
        return refuse({tr("The camera settings are not valid."), built.error,
                       tr("Correct the value and start again.")});
    }
    for (const QString& s : built.skipped) {
        logWarn(kCategory, tr("Not supported by this scrcpy, so not used: %1").arg(s));
    }

    ProcessRunner::Config config;
    config.program = m_env.path();
    config.arguments = built.args;
    config.environment = m_env.processEnvironment();
    config.logCategory = QStringLiteral("scrcpy-camera");
    config.readyMarkers = kReadyMarkers;

    logInfo(kCategory, tr("Starting camera mirroring: %1")
                           .arg(commandLineText(config.program, config.arguments)));

    m_serial = options.serial;
    m_skipped = built.skipped;
    m_deviceLost = false;
    m_pendingRestart.reset();
    m_state = State::Starting;
    emit stateChanged();
    // A start that fails at once arrives through onFinished, possibly before
    // start() returns.
    m_runner.start(config);
    return true;
}

void CameraSession::stop() {
    m_pendingRestart.reset();
    m_runner.stop();
}

void CameraSession::restart(const CameraOptions& options) {
    if (m_state == State::Idle) {
        start(options);
        return;
    }
    m_pendingRestart = options;
    m_runner.stop();
}

void CameraSession::shutdown() {
    m_pendingRestart.reset();
    m_runner.stopAndWait(3000);
}

void CameraSession::onRunnerState(ProcessRunner::State state) {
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

bool CameraSession::deviceGone() const {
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

void CameraSession::onDevicesChanged() {
    if (m_state != State::Starting && m_state != State::Running) {
        return;
    }
    if (deviceGone()) {
        m_deviceLost = true;
        logWarn(kCategory, tr("The device %1 is gone, stopping camera mirroring").arg(m_serial));
        m_runner.stop();
    }
}

void CameraSession::onFinished(const ProcessRunner::Result& result) {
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
            const ScrcpyDiagnosis diagnosis = diagnoseCameraFailure(
                result.lastLines, result.exitCode,
                result.outcome == ProcessRunner::Outcome::Crashed);
            summary.kind =
                diagnosis.kind == ScrcpyFailure::DeviceLost ? End::DeviceLost : End::Failed;
            summary.guidance = diagnosis.guidance;
            break;
        }
    }

    // The device list is the second witness: if the phone vanished, that is the
    // reason, whatever scrcpy said about it.
    if (m_deviceLost && summary.kind != End::DeviceLost) {
        summary.kind = End::DeviceLost;
        summary.guidance = {tr("The phone was disconnected."),
                            tr("The cable was unplugged, the Wi-Fi link dropped or the phone went "
                               "to sleep."),
                            tr("Connect the phone again and start the camera.")};
    }

    m_lastEnd = summary;
    m_state = State::Idle;
    m_deviceLost = false;
    emit stateChanged();
    emit this->ended(summary);

    if (m_pendingRestart) {
        const CameraOptions options = *m_pendingRestart;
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
