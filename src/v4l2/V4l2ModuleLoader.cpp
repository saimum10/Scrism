#include "V4l2ModuleLoader.h"

#include "core/Logger.h"

#include <QStandardPaths>

namespace scrism {

namespace {
constexpr auto kCategory = "v4l2";

QString findPkexec() {
    QString found = QStandardPaths::findExecutable(QStringLiteral("pkexec"));
    if (found.isEmpty()) {
        found = QStandardPaths::findExecutable(QStringLiteral("pkexec"),
                                               {QStringLiteral("/usr/bin"), QStringLiteral("/bin")});
    }
    return found;
}
} // namespace

V4l2ModuleLoader::V4l2ModuleLoader(QObject* parent) : QObject(parent), m_program(findPkexec()) {
    qRegisterMetaType<V4l2ModuleLoader::Result>();
}

V4l2ModuleLoader::~V4l2ModuleLoader() {
    if (m_process) {
        m_process->disconnect(this);
        m_process->kill();
        m_process->waitForFinished(1000);
        delete m_process;
    }
}

bool V4l2ModuleLoader::start(int videoNumber, bool secureBoot, Guidance* why) {
    auto refuse = [&](const Guidance& g) {
        if (why) {
            *why = g;
        }
        logWarn(kCategory, tr("Cannot load the module: %1").arg(g.what));
        return false;
    };
    if (m_process) {
        return refuse({tr("The module is already being loaded."), QString(),
                       tr("Wait for the password dialog and the result.")});
    }
    if (!available()) {
        return refuse({tr("pkexec was not found."),
                       tr("Scrism asks the system's own password dialog (polkit) to load the "
                          "module, and that program is not installed."),
                       tr("Run the command shown on the page in a terminal instead.")});
    }
    if (videoNumber < 0 || videoNumber > 9999) {
        return refuse({tr("The video number %1 is not valid.").arg(videoNumber), QString(),
                       tr("Press Refresh and try again.")});
    }

    m_secureBoot = secureBoot;
    m_failedToStart = false;
    m_process = new QProcess(this);
    m_process->setProcessChannelMode(QProcess::MergedChannels);
    connect(m_process, &QProcess::finished, this, &V4l2ModuleLoader::onFinished);
    connect(m_process, &QProcess::errorOccurred, this, &V4l2ModuleLoader::onError);

    const QStringList args = loadModuleArguments(videoNumber);
    logInfo(kCategory, tr("Loading the module: %1").arg(loadModuleCommandText(videoNumber)));
    m_process->start(m_program, args);
    return true;
}

void V4l2ModuleLoader::onError(QProcess::ProcessError error) {
    if (error != QProcess::FailedToStart) {
        return;
    }
    m_failedToStart = true;
    Result r;
    r.guidance = {tr("pkexec could not be started."), m_process ? m_process->errorString()
                                                                : QString(),
                  tr("Run the command shown on the page in a terminal instead.")};
    complete(r);
}

void V4l2ModuleLoader::onFinished(int exitCode, QProcess::ExitStatus status) {
    if (m_failedToStart || !m_process) {
        return;
    }
    Result r;
    r.output = QString::fromLocal8Bit(m_process->readAll()).trimmed();
    if (status == QProcess::NormalExit && exitCode == 0) {
        r.ok = true;
    } else {
        r.cancelled = exitCode == 126 || exitCode == 127;
        r.guidance = explainModprobeFailure(exitCode, r.output, m_secureBoot);
    }
    complete(r);
}

void V4l2ModuleLoader::complete(const Result& result) {
    if (m_process) {
        m_process->disconnect(this);
        m_process->deleteLater();
        m_process = nullptr;
    }
    if (result.ok) {
        logInfo(kCategory, tr("The virtual webcam module was loaded"));
    } else if (result.cancelled) {
        logInfo(kCategory, tr("Loading the module was cancelled"));
    } else {
        logWarn(kCategory, tr("Loading the module failed: %1").arg(result.guidance.what));
        if (!result.output.isEmpty()) {
            logWarn(kCategory, result.output);
        }
    }
    emit finished(result);
}

} // namespace scrism
