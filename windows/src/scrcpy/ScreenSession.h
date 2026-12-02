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

// One screen mirroring session: builds the scrcpy arguments, runs scrcpy,
// follows the selected device and explains what went wrong. scrcpy draws the
// live preview in its own window.
class ScreenSession : public QObject {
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

    ScreenSession(ScrcpyEnvironment& environment, DeviceManager& devices,
                  QObject* parent = nullptr);
    ~ScreenSession() override;

    State state() const { return m_state; }
    bool active() const { return m_state != State::Idle; }
    // adb serial of the running session, or of the last one.
    QString serial() const { return m_serial; }
    const Ended& lastEnd() const { return m_lastEnd; }
    // Options the last start left out because this scrcpy does not support them.
    QStringList skippedOptions() const { return m_skipped; }

    // Empty when a session can start now; otherwise what is in the way.
    std::optional<Guidance> blocker() const;

    // Starts mirroring the selected device (or options.serial). Returns false
    // and fills why when it cannot start. Results come as signals.
    bool start(ScreenOptions options, Guidance* why = nullptr);
    void stop();
    // Stops the running session (if any) and starts a new one with these options.
    void restart(const ScreenOptions& options);
    // Stops without waiting for a reply and without a restart. For shutdown:
    // blocks for a few seconds at most.
    void shutdown();

signals:
    void stateChanged();
    void ended(const scrism::ScreenSession::Ended& ended);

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
    std::optional<ScreenOptions> m_pendingRestart;
};

} // namespace scrism

Q_DECLARE_METATYPE(scrism::ScreenSession::Ended)
