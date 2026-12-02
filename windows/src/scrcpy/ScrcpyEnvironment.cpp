#include "ScrcpyEnvironment.h"

#include "core/Logger.h"

#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QStandardPaths>
#include <QTimer>
#include <memory>

namespace scrism {

namespace {

constexpr auto kCategory = "scrcpy";
constexpr int kProbeTimeoutMs = 8000;

bool isExecutableFile(const QString& path) {
    const QFileInfo info(path);
    return info.isFile() && info.isExecutable();
}

} // namespace

ScrcpyEnvironment::ScrcpyEnvironment(const AdbClient& adb, QObject* parent)
    : QObject(parent), m_adb(adb) {}

ScrcpyEnvironment::~ScrcpyEnvironment() {
    if (m_step) {
        m_step->disconnect();
        m_step->kill();
        m_step->waitForFinished(500);
    }
}

QString ScrcpyEnvironment::findScrcpy(const QString& appDirPath, const QString& customPath) {
    const QString custom = customPath.trimmed();
    if (!custom.isEmpty()) {
        if (isExecutableFile(custom)) {
            return QFileInfo(custom).absoluteFilePath();
        }
        logWarn(kCategory, QObject::tr("The scrcpy path from the settings is not usable: %1")
                               .arg(custom));
    }
    const QStringList bundled = {appDirPath + QStringLiteral("/scrcpy.exe"),
                                 appDirPath + QStringLiteral("/../tools/scrcpy.exe")};
    for (const QString& candidate : bundled) {
        if (isExecutableFile(candidate)) {
            return QFileInfo(candidate).absoluteFilePath();
        }
    }
    return QStandardPaths::findExecutable(QStringLiteral("scrcpy"));
}

QString ScrcpyEnvironment::findServer(const QString& scrcpyPath) {
    if (scrcpyPath.isEmpty()) {
        return {};
    }
    const QString dir = QFileInfo(scrcpyPath).absolutePath();
    const QStringList candidates = {dir + QStringLiteral("/scrcpy-server"),
                                    dir + QStringLiteral("/../share/scrcpy/scrcpy-server")};
    for (const QString& candidate : candidates) {
        if (QFileInfo(candidate).isFile()) {
            return QFileInfo(candidate).absoluteFilePath();
        }
    }
    return {};
}

void ScrcpyEnvironment::setState(State state) {
    m_state = state;
    emit changed();
}

void ScrcpyEnvironment::fail(const Guidance& guidance, const QString& logText) {
    m_problem = guidance;
    logError(kCategory, logText);
    setState(State::Failed);
}

void ScrcpyEnvironment::configure(const QString& appDirPath, const QString& customPath) {
    m_appDir = appDirPath;
    m_custom = customPath;
    const QString found = findScrcpy(appDirPath, customPath);
    if (!found.isEmpty() && found == m_path &&
        (m_state == State::Probing || m_state == State::Ready)) {
        return;
    }
    m_path = found;
    refresh();
}

void ScrcpyEnvironment::refresh() {
    ++m_generation; // answers of an earlier probe are ignored from now on
    if (m_step) {
        m_step->disconnect();
        m_step->kill();
        m_step->deleteLater();
        m_step = nullptr;
    }
    m_caps = {};
    m_serverPath.clear();
    m_problem = {};

    if (m_path.isEmpty()) {
        m_problem = {tr("scrcpy was not found."),
                     tr("scrcpy.exe is not next to Scrism.exe, not in the tools folder and not "
                        "on PATH."),
                     tr("Extract the whole Scrism zip file again (scrcpy.exe belongs in the same "
                        "folder as Scrism.exe), or choose the program under Settings.")};
        logWarn(kCategory, tr("scrcpy was not found"));
        setState(State::NotFound);
        return;
    }

    m_serverPath = findServer(m_path);
    logInfo(kCategory, tr("Using scrcpy %1%2").arg(m_path, m_serverPath.isEmpty()
                                                              ? QString()
                                                              : tr(", server file %1").arg(m_serverPath)));
    setState(State::Probing);

    const int generation = m_generation;
    runStep({QStringLiteral("--version")}, generation, [this, generation](bool ok, const QString& text) {
        const QString version = parseScrcpyVersion(text);
        if (!ok || version.isEmpty()) {
            fail({tr("The scrcpy program does not work."),
                  tr("It could not be started, or it is not scrcpy."),
                  tr("Choose a working scrcpy under Settings, or reinstall it.")},
                 tr("\"%1 --version\" failed: %2").arg(m_path, text.trimmed().left(300)));
            return;
        }
        m_caps.version = version;
        runStep({QStringLiteral("--help")}, generation, [this, version](bool helpOk, const QString& help) {
            const QSet<QString> flags = parseScrcpyFlags(help);
            if (!helpOk || !flags.contains(QStringLiteral("--serial"))) {
                fail({tr("scrcpy %1 gave an unexpected help text.").arg(version),
                      tr("This scrcpy is too old or too different for Scrism to drive it safely."),
                      tr("Install a current scrcpy from https://github.com/Genymobile/scrcpy.")},
                     tr("\"%1 --help\" gave no usable option list (%2 options found)")
                         .arg(m_path)
                         .arg(flags.size()));
                return;
            }
            m_caps.flags = flags;
            logInfo(kCategory, tr("scrcpy %1 is ready (%2 options known)")
                                   .arg(version)
                                   .arg(flags.size()));
            setState(State::Ready);
        });
    });
}

QProcessEnvironment ScrcpyEnvironment::processEnvironment() const {
    QProcessEnvironment env = m_adb.environment();
    const QString adb = m_adb.config().adbPath;
    if (!adb.isEmpty()) {
        env.insert(QStringLiteral("ADB"), adb);
    }
    if (!m_serverPath.isEmpty()) {
        env.insert(QStringLiteral("SCRCPY_SERVER_PATH"), m_serverPath);
    }
    return env;
}

void ScrcpyEnvironment::runStep(const QStringList& args, int generation, StepDone done) {
    auto* process = new QProcess(this);
    m_step = process;
    process->setProcessEnvironment(processEnvironment());
    process->setProcessChannelMode(QProcess::MergedChannels);
    process->setStandardInputFile(QProcess::nullDevice());
    auto* timer = new QTimer(process);
    timer->setSingleShot(true);
    auto finished = std::make_shared<bool>(false);

    auto finish = [this, process, generation, finished, done](bool ok) {
        if (*finished) {
            return;
        }
        *finished = true;
        const QString text = QString::fromUtf8(process->readAll());
        if (m_step == process) {
            m_step = nullptr;
        }
        process->deleteLater();
        if (generation == m_generation) {
            done(ok, text);
        }
    };

    connect(process, &QProcess::errorOccurred, process, [finish](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            finish(false);
        }
    });
    connect(process, &QProcess::finished, process,
            [finish](int exitCode, QProcess::ExitStatus status) {
                finish(status == QProcess::NormalExit && exitCode == 0);
            });
    connect(timer, &QTimer::timeout, process, [process, finish] {
        process->kill();
        finish(false);
    });

    process->start(m_path, args);
    timer->start(kProbeTimeoutMs);
}

} // namespace scrism
