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
class V4l2Monitor;

// One virtual webcam session: runs scrcpy with --video-source=camera and --v4l2-sink, so
// the phone camera appears as a webcam in other programs. It is a process of its own, like
// the screen and camera sessions, and starts, stops and fails on its own. Scrism writes
// only into v4l2loopback devices that the probe found writable; a real webcam is never
// touched.
class WebcamSession : public QObject {
    Q_OBJECT
public:
    enum class State { Idle, Starting, Running, Stopping };

    // Why the last session ended.
    enum class End {
        None,       // nothing ran yet
        Stopped,    // the user pressed Stop
        Closed,     // scrcpy ended by itself (the preview window was closed)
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

    WebcamSession(ScrcpyEnvironment& environment, DeviceManager& devices, V4l2Monitor& monitor,
                  QObject* parent = nullptr);
    ~WebcamSession() override;

    State state() const { return m_state; }
    bool active() const { return m_state != State::Idle; }
    // adb serial and video device of the running session, or of the last one.
    QString serial() const { return m_serial; }
    QString videoDevice() const { return m_videoDevice; }
    const Ended& lastEnd() const { return m_lastEnd; }
    // Options the last start left out because this scrcpy does not support them.
    QStringList skippedOptions() const { return m_skipped; }

    // Empty when a session can start now; otherwise what is in the way.
    std::optional<Guidance> blocker() const;

    // Starts the webcam for the camera of the selected device (or options.serial) into
    // options.videoDevice. Returns false and fills why when it cannot start. Results come
    // as signals.
    bool start(WebcamOptions options, Guidance* why = nullptr);
    void stop();
    // Stops the running session (if any) and starts a new one with these options.
    void restart(const WebcamOptions& options);
    // Stops and waits for scrcpy to be gone, a few seconds at most. For shutdown.
    void shutdown();

signals:
    void stateChanged();
    void ended(const scrism::WebcamSession::Ended& ended);

private:
    void onRunnerState(ProcessRunner::State state);
    void onFinished(const ProcessRunner::Result& result);
    void onDevicesChanged();
    bool deviceGone() const;

    ScrcpyEnvironment& m_env;
    DeviceManager& m_devices;
    V4l2Monitor& m_monitor;
    ProcessRunner m_runner;
    State m_state = State::Idle;
    QString m_serial;
    QString m_videoDevice;
    QStringList m_skipped;
    Ended m_lastEnd;
    bool m_deviceLost = false;
    std::optional<WebcamOptions> m_pendingRestart;
};

} // namespace scrism

Q_DECLARE_METATYPE(scrism::WebcamSession::Ended)
