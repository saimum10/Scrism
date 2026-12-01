#pragma once

#include "CameraInfo.h"
#include "adb/DeviceInfo.h"

#include <QList>
#include <QObject>
#include <QString>
#include <optional>

class QProcess;

namespace scrism {

class DeviceManager;
class ScrcpyEnvironment;

// Asks the phone which cameras it has and which sizes and frame rates each one
// offers, with "scrcpy --list-camera-sizes". scrcpy starts its helper on the
// phone for this, which takes a few seconds, so it runs in the background and
// the result arrives as changed(). Nothing is asked until refresh() is called.
class CameraLister : public QObject {
    Q_OBJECT
public:
    enum class State {
        Idle,    // not asked yet, or cleared
        Listing, // scrcpy is running
        Done,    // cameras() is filled
        Failed,  // problem() says why
    };

    CameraLister(ScrcpyEnvironment& environment, DeviceManager& devices,
                 QObject* parent = nullptr);
    ~CameraLister() override;

    State state() const { return m_state; }
    bool busy() const { return m_state == State::Listing; }
    // The phone the list belongs to.
    QString serial() const { return m_serial; }
    const QList<CameraInfo>& cameras() const { return m_cameras; }
    // The camera with this id, or nullptr.
    const CameraInfo* find(const QString& id) const;
    // The first camera that looks this way (front, back, external), or nullptr.
    // This is the one scrcpy takes for --camera-facing.
    const CameraInfo* firstFacing(const QString& facing) const;
    // Three lines while the state is Failed.
    Guidance problem() const { return m_problem; }

    // Empty when the cameras can be listed now; otherwise what is in the way.
    std::optional<Guidance> blocker() const;

    // Lists the cameras of the selected device. Returns false (and does not start)
    // when something is in the way; the state is Failed with the reason then.
    bool refresh();
    // Forgets the list (for example when another phone is selected) and stops a
    // running query.
    void clear();

signals:
    void changed();

private:
    void setState(State state);
    void release(QProcess* process);
    void handleOutput(const QString& text, int exitCode, bool crashed);
    void failWith(const Guidance& guidance);

    ScrcpyEnvironment& m_env;
    DeviceManager& m_devices;
    State m_state = State::Idle;
    QString m_serial;
    QList<CameraInfo> m_cameras;
    Guidance m_problem;
    QProcess* m_process = nullptr;
    int m_generation = 0; // bumped by clear() and refresh(); older answers are ignored
};

} // namespace scrism
