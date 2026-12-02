#include "ScreenSession.h"

#include "ScrcpyEnvironment.h"
#include "ScrcpyErrors.h"
#include "adb/DeviceManager.h"
#include "core/Logger.h"

namespace scrism {

namespace {

constexpr auto kCategory = "screen";

// Lines scrcpy prints once it is connected to the phone and shows the window.
const QStringList kReadyMarkers = {QStringLiteral("INFO: Texture:"),
                                   QStringLiteral("INFO: Renderer:"),
                                   QStringLiteral("[server] INFO: Device:")};

} // namespace

ScreenSession::ScreenSession(ScrcpyEnvironment& environment, DeviceManager& devices,
                             QObject* parent)
    : QObject(parent), m_env(environment), m_devices(devices), m_runner(this) {
    qRegisterMetaType<ScreenSession::Ended>();
    connect(&m_runner, &ProcessRunner::stateChanged, this, &ScreenSession::onRunnerState);
    connect(&m_runner, &ProcessRunner::finished, this, &ScreenSession::onFinished);
    connect(&m_devices, &DeviceManager::devicesChanged, this, &ScreenSession::onDevicesChanged);
}

ScreenSession::~ScreenSession() = default; // ~ProcessRunner stops scrcpy

std::optional<Guidance> ScreenSession::blocker() const {
    if (m_state != State::Idle) {
        return Guidance{tr("Screen mirroring is already running."), QString(), QString()};
    }
    switch (m_env.state()) {
        case ScrcpyEnvironment::State::Ready:
            break;
        case ScrcpyEnvironment::State::Probing:
        case ScrcpyEnvironment::State::Unknown:
            return Guidance{tr("scrcpy is still being checked."),
                            tr("Scrism asks scrcpy what it supports when it starts."),
                            tr("Wait a moment and try again.")};
        case ScrcpyEnvironment::State::NotFound:
        case ScrcpyEnvironment::State::Failed:
            return m_env.problem();
    }
    if (!m_devices.hasSelection()) {
        return Guidance{tr("No device is selected."),
                        tr("There is no phone in the device list, or none was chosen."),
                        tr("Connect a phone and select it on the Dashboard.")};
    }
    const AdbDevice device = m_devices.selectedDevice();
    if (!device.isOnline()) {
        Guidance g = guidanceFor(device.state, device.rawState);
        if (g.isEmpty()) {
            g = {tr("The selected phone is not ready (%1).").arg(stateText(device.state)),
                 tr("adb does not report it as online."),
                 tr("Check the cable and the Dashboard.")};
        }
        return g;
    }
    return std::nullopt;
}

bool ScreenSession::start(ScreenOptions options, Guidance* why) {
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
        options.windowTitle = tr("Scrism - %1").arg(device->displayName());
    }

    const BuiltArgs built = buildScreenArgs(options, m_env.capabilities());
    if (!built.ok()) {
        return refuse({tr("The screen settings are not valid."), built.error,
                       tr("Correct the value and start again.")});
    }
    for (const QString& s : built.skipped) {
        logWarn(kCategory, tr("Not supported by this scrcpy, so not used: %1").arg(s));
    }

    ProcessRunner::Config config;
    config.program = m_env.path();
    config.arguments = built.args;
    config.environment = m_env.processEnvironment();
    config.logCategory = QStringLiteral("scrcpy");
    config.readyMarkers = kReadyMarkers;

    logInfo(kCategory, tr("Starting screen mirroring: %1")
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

void ScreenSession::stop() {
    m_pendingRestart.reset();
    m_runner.stop();
}

void ScreenSession::restart(const ScreenOptions& options) {
    if (m_state == State::Idle) {
        start(options);
        return;
    }
    m_pendingRestart = options;
    m_runner.stop();
}

void ScreenSession::shutdown() {
    m_pendingRestart.reset();
    m_runner.stopAndWait(3000);
}

void ScreenSession::onRunnerState(ProcessRunner::State state) {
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

bool ScreenSession::deviceGone() const {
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

void ScreenSession::onDevicesChanged() {
    if (m_state != State::Starting && m_state != State::Running) {
        return;
    }
    if (deviceGone()) {
        m_deviceLost = true;
        logWarn(kCategory, tr("The device %1 is gone, stopping screen mirroring").arg(m_serial));
        m_runner.stop();
    }
}

void ScreenSession::onFinished(const ProcessRunner::Result& result) {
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
            const ScrcpyDiagnosis diagnosis = diagnoseScrcpyFailure(
                result.lastLines, result.exitCode,
                result.outcome == ProcessRunner::Outcome::Crashed);
            summary.kind = diagnosis.kind == ScrcpyFailure::DeviceLost ? End::DeviceLost : End::Failed;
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
                          tr("Connect the phone again and start mirroring.")};
    }

    m_lastEnd = summary;
    m_state = State::Idle;
    m_deviceLost = false;
    emit stateChanged();
    emit this->ended(summary);

    if (m_pendingRestart) {
        const ScreenOptions options = *m_pendingRestart;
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
