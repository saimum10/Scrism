#include "CameraLister.h"

#include "CameraPrerequisites.h"
#include "ScrcpyEnvironment.h"
#include "ScrcpyErrors.h"
#include "adb/DeviceManager.h"
#include "core/Logger.h"

#include <QProcess>
#include <QStringList>
#include <QTimer>

namespace scrism {

namespace {
constexpr auto kCategory = "camera";
// scrcpy copies its helper to the phone and starts it first; a slow phone needs time.
constexpr int kTimeoutMs = 20000;
} // namespace

CameraLister::CameraLister(ScrcpyEnvironment& environment, DeviceManager& devices,
                           QObject* parent)
    : QObject(parent), m_env(environment), m_devices(devices) {}

CameraLister::~CameraLister() {
    if (m_process) {
        m_process->disconnect();
        m_process->kill();
        m_process->waitForFinished(500);
    }
}

const CameraInfo* CameraLister::find(const QString& id) const {
    for (const CameraInfo& camera : m_cameras) {
        if (camera.id == id) {
            return &camera;
        }
    }
    return nullptr;
}

const CameraInfo* CameraLister::firstFacing(const QString& facing) const {
    for (const CameraInfo& camera : m_cameras) {
        if (camera.facing == facing) {
            return &camera;
        }
    }
    return nullptr;
}

std::optional<Guidance> CameraLister::blocker() const {
    if (busy()) {
        return Guidance{tr("The cameras are already being listed."), QString(), QString()};
    }
    if (const std::optional<Guidance> problem = cameraBlocker(m_env, m_devices)) {
        return problem;
    }
    if (m_env.capabilities().firstSupported(
            {QStringLiteral("--list-camera-sizes"), QStringLiteral("--list-cameras")})
            .isEmpty()) {
        return Guidance{tr("This scrcpy cannot list the cameras."),
                        tr("Neither --list-camera-sizes nor --list-cameras is in its help."),
                        tr("Start the camera with the automatic settings, or install a current "
                           "scrcpy.")};
    }
    return std::nullopt;
}

void CameraLister::setState(State state) {
    m_state = state;
    emit changed();
}

void CameraLister::failWith(const Guidance& guidance) {
    m_problem = guidance;
    m_cameras.clear();
    logWarn(kCategory, tr("Listing the cameras failed: %1").arg(guidance.what));
    setState(State::Failed);
}

void CameraLister::release(QProcess* process) {
    if (m_process == process) {
        m_process = nullptr;
    }
    process->disconnect();
    process->deleteLater();
}

void CameraLister::clear() {
    ++m_generation; // an answer that is still on its way is ignored
    if (m_process) {
        QProcess* process = m_process;
        m_process = nullptr;
        process->disconnect();
        process->kill();
        process->deleteLater();
    }
    if (m_state == State::Idle && m_cameras.isEmpty() && m_serial.isEmpty()) {
        return;
    }
    m_cameras.clear();
    m_serial.clear();
    m_problem = {};
    setState(State::Idle);
}

bool CameraLister::refresh() {
    if (busy()) {
        return false;
    }
    if (const std::optional<Guidance> problem = blocker()) {
        m_serial = m_devices.selectedSerial();
        failWith(*problem);
        return false;
    }

    const QString flag = m_env.capabilities().firstSupported(
        {QStringLiteral("--list-camera-sizes"), QStringLiteral("--list-cameras")});
    const QString serial = m_devices.selectedSerial();
    const QStringList args = {QStringLiteral("--serial=%1").arg(serial), flag};
    const int generation = ++m_generation;

    m_serial = serial;
    m_cameras.clear();
    m_problem = {};
    logInfo(kCategory, tr("Asking %1 for its cameras: %2 %3")
                           .arg(serial, m_env.path(), args.join(QLatin1Char(' '))));

    auto* process = new QProcess(this);
    m_process = process;
    process->setProcessEnvironment(m_env.processEnvironment());
    process->setProcessChannelMode(QProcess::MergedChannels);
    process->setStandardInputFile(QProcess::nullDevice());
    auto* timer = new QTimer(process);
    timer->setSingleShot(true);

    connect(process, &QProcess::errorOccurred, process,
            [this, process, generation](QProcess::ProcessError error) {
                if (error != QProcess::FailedToStart || generation != m_generation ||
                    m_process != process) {
                    return;
                }
                const QString reason = process->errorString();
                release(process);
                failWith({tr("scrcpy could not be started."),
                          tr("%1. The file may be missing, not executable or built for another "
                             "system.")
                              .arg(reason),
                          tr("Choose a working scrcpy under Settings.")});
            });
    connect(process, &QProcess::finished, process,
            [this, process, generation](int exitCode, QProcess::ExitStatus status) {
                if (generation != m_generation || m_process != process) {
                    return;
                }
                const QString text = QString::fromUtf8(process->readAll());
                release(process);
                handleOutput(text, exitCode, status != QProcess::NormalExit);
            });
    connect(timer, &QTimer::timeout, process, [this, process, generation] {
        if (generation != m_generation || m_process != process) {
            return;
        }
        process->disconnect();
        process->kill();
        release(process);
        failWith({tr("The phone did not answer in time."),
                  tr("Listing the cameras took longer than %1 seconds.").arg(kTimeoutMs / 1000),
                  tr("Unlock the phone, check the connection and try again.")});
    });

    process->start(m_env.path(), args);
    timer->start(kTimeoutMs);
    setState(State::Listing);
    return true;
}

void CameraLister::handleOutput(const QString& text, int exitCode, bool crashed) {
    const QList<CameraInfo> cameras = parseCameraList(text);
    if (!crashed && exitCode == 0 && !cameras.isEmpty()) {
        m_cameras = cameras;
        m_problem = {};
        logInfo(kCategory, tr("%1 has %n camera(s)", nullptr, static_cast<int>(cameras.size()))
                               .arg(m_serial));
        setState(State::Done);
        return;
    }

    QStringList lines;
    for (const QString& line : text.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
        lines << line.trimmed();
    }
    if (!crashed && exitCode == 0) {
        failWith({tr("The phone reported no cameras."),
                  tr("It has no camera that Android offers to scrcpy, or the camera is switched "
                     "off by a policy."),
                  tr("Try starting the camera with the automatic settings. If that fails too, "
                     "this phone does not offer its camera to scrcpy.")});
        return;
    }
    failWith(diagnoseCameraFailure(lines, exitCode, crashed).guidance);
}

} // namespace scrism
