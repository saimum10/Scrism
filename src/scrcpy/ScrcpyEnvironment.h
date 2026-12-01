#pragma once

#include "ScrcpyCapabilities.h"
#include "adb/AdbClient.h"
#include "adb/DeviceInfo.h"

#include <QObject>
#include <QProcessEnvironment>
#include <QString>
#include <functional>

class QProcess;

namespace scrism {

// Finds the scrcpy program, asks it what it supports (--version, --help) and
// builds the environment scrcpy runs in. The probe is asynchronous; the UI never
// waits for it. Screen and, later, camera sessions share one instance.
class ScrcpyEnvironment : public QObject {
    Q_OBJECT
public:
    enum class State {
        Unknown, // configure() was not called yet
        NotFound,
        Probing,
        Ready,
        Failed, // found, but cannot be used
    };

    // The adb client gives the adb program and the adb server port, so scrcpy
    // talks to the same adb server as Scrism.
    explicit ScrcpyEnvironment(const AdbClient& adb, QObject* parent = nullptr);
    ~ScrcpyEnvironment() override;

    // Looks for scrcpy in this order: the path from the settings, next to the
    // executable, <app folder>/../tools/ (the portable layout), then PATH.
    static QString findScrcpy(const QString& appDirPath, const QString& customPath);
    // scrcpy-server next to the program or in ../share/scrcpy. Empty if not found
    // there; scrcpy then uses its own built-in location.
    static QString findServer(const QString& scrcpyPath);

    // Resolves the program and probes it. Does nothing if the resolved program is
    // the same one that is already probing or ready.
    void configure(const QString& appDirPath, const QString& customPath);
    // Probes again (for example after the user installed scrcpy).
    void refresh();

    State state() const { return m_state; }
    bool ready() const { return m_state == State::Ready; }
    QString path() const { return m_path; }
    QString serverPath() const { return m_serverPath; }
    const ScrcpyCapabilities& capabilities() const { return m_caps; }
    // Three lines while the state is NotFound or Failed.
    Guidance problem() const { return m_problem; }

    // Environment for scrcpy: the adb settings plus ADB (the adb program) and,
    // when found, SCRCPY_SERVER_PATH.
    QProcessEnvironment processEnvironment() const;

signals:
    void changed();

private:
    using StepDone = std::function<void(bool ok, const QString& text)>;

    void setState(State state);
    void fail(const Guidance& guidance, const QString& logText);
    void runStep(const QStringList& args, int generation, StepDone done);

    const AdbClient& m_adb;
    QString m_appDir;
    QString m_custom;
    QString m_path;
    QString m_serverPath;
    State m_state = State::Unknown;
    Guidance m_problem;
    ScrcpyCapabilities m_caps;
    int m_generation = 0;
    QProcess* m_step = nullptr;
};

} // namespace scrism
