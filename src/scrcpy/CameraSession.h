#pragma once

#include "ProcessRunner.h"
#include "ScrcpyArgsBuilder.h"
#include "adb/DeviceInfo.h"

#include <QObject>
#include <QString>
#include <QStringList>
#include <optional>

namespace scrism {

class DeviceManager;
class ScrcpyEnvironment;

// One camera mirroring session: builds the scrcpy arguments, runs scrcpy with
// --video-source=camera, follows the selected device and explains what went wrong.
// scrcpy draws the live camera picture in its own window. It is a separate process
// from the screen mirroring session, so each can be started and stopped on its own.
class CameraSession : public QObject {
    Q_OBJECT
public:
    enum class State { Idle, Starting, Running, Stopping };

    // Why the last session ended.
    enum class End {
        None,       // nothing ran yet
        Stopped,    // the user pressed Stop
        Closed,     // the user closed scrcpy's window
        DeviceLost, // the phone disappeared
        Failed,     // scrcpy failed or crashed
    };

    struct Ended {
        End kind = End::None;
        Guidance guidance; // empty for Stopped and Closed
        QStringList lastLines;
        int exitCode = 0;

        bool isProblem() const { return kind == End::Failed || kind == End::DeviceLost; }
    };

    CameraSession(ScrcpyEnvironment& environment, DeviceManager& devices,
                  QObject* parent = nullptr);
    ~CameraSession() override;

    State state() const { return m_state; }
    bool active() const { return m_state != State::Idle; }
    // adb serial of the running session, or of the last one.
    QString serial() const { return m_serial; }
    const Ended& lastEnd() const { return m_lastEnd; }
    // Options the last start left out because this scrcpy does not support them.
    QStringList skippedOptions() const { return m_skipped; }

    // Empty when a session can start now; otherwise what is in the way.
    std::optional<Guidance> blocker() const;

    // Starts mirroring the camera of the selected device (or options.serial).
    // Returns false and fills why when it cannot start. Results come as signals.
    bool start(CameraOptions options, Guidance* why = nullptr);
    void stop();
    // Stops the running session (if any) and starts a new one with these options.
    void restart(const CameraOptions& options);
    // Stops and waits for scrcpy to be gone, a few seconds at most. For shutdown.
    void shutdown();

signals:
    void stateChanged();
    void ended(const scrism::CameraSession::Ended& ended);

private:
    void onRunnerState(ProcessRunner::State state);
    void onFinished(const ProcessRunner::Result& result);
    void onDevicesChanged();
    bool deviceGone() const;

    ScrcpyEnvironment& m_env;
    DeviceManager& m_devices;
    ProcessRunner m_runner;
    State m_state = State::Idle;
    QString m_serial;
    QStringList m_skipped;
    Ended m_lastEnd;
    bool m_deviceLost = false;
    std::optional<CameraOptions> m_pendingRestart;
};

} // namespace scrism

Q_DECLARE_METATYPE(scrism::CameraSession::Ended)
