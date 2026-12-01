#include "ProcessRunner.h"

#include "core/ChildRegistry.h"
#include "core/Logger.h"

#include <utility>

#ifdef Q_OS_UNIX
#include <csignal>
#include <sys/types.h>
#include <unistd.h>
#ifdef Q_OS_LINUX
#include <sys/prctl.h>
#endif
#endif

namespace scrism {

namespace {
constexpr int kKeepLines = 40;
constexpr qsizetype kMaxPartialLine = 64 * 1024;
} // namespace

ProcessRunner::ProcessRunner(QObject* parent) : QObject(parent) {
    m_readyTimer.setSingleShot(true);
    m_killTimer.setSingleShot(true);
    connect(&m_readyTimer, &QTimer::timeout, this, [this] {
        if (m_state == State::Starting) {
            logDebug(m_config.logCategory,
                     tr("No start-up message seen, treating the program as running"));
            setState(State::Running);
        }
    });
    connect(&m_killTimer, &QTimer::timeout, this, &ProcessRunner::forceKill);
}

ProcessRunner::~ProcessRunner() {
    if (!m_process) {
        return;
    }
    ChildRegistry::remove(m_registeredPid);
    m_registeredPid = 0;
    m_process->disconnect(this);
    if (m_process->state() != QProcess::NotRunning) {
        m_process->terminate();
        if (!m_process->waitForFinished(m_config.stopTimeoutMs)) {
            killGroup();
            m_process->waitForFinished(1500);
        }
    }
}

qint64 ProcessRunner::processId() const {
    return m_process ? m_process->processId() : 0;
}

QStringList ProcessRunner::lastLines(int count) const {
    if (count <= 0 || count >= m_lines.size()) {
        return m_lines;
    }
    return m_lines.mid(m_lines.size() - count);
}

void ProcessRunner::setState(State state) {
    if (m_state == state) {
        return;
    }
    m_state = state;
    emit stateChanged(state);
}

bool ProcessRunner::start(const Config& config) {
    if (m_state != State::Idle) {
        return false;
    }
    m_config = config;
    m_userStop = false;
    m_lines.clear();
    m_outBuf.clear();
    m_errBuf.clear();

    m_process = new QProcess(this);
    m_process->setProcessEnvironment(config.environment);
    m_process->setProcessChannelMode(QProcess::SeparateChannels);
    m_process->setStandardInputFile(QProcess::nullDevice());
#ifdef Q_OS_UNIX
    // A new session gives the program its own process group, so stop() can end
    // it together with the helper processes it starts.
    // The kernel ends the program when Scrism dies, even if Scrism is killed.
    m_process->setChildProcessModifier([] {
        ::setsid();
#ifdef Q_OS_LINUX
        ::prctl(PR_SET_PDEATHSIG, SIGTERM);
#endif
    });
#endif
    connect(m_process, &QProcess::readyReadStandardOutput, this, [this] { drain(false); });
    connect(m_process, &QProcess::readyReadStandardError, this, [this] { drain(true); });
    connect(m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            onStartFailed();
        }
    });
    connect(m_process, &QProcess::finished, this, &ProcessRunner::onFinished);
    connect(m_process, &QProcess::started, this, [this] {
        m_registeredPid = m_process ? m_process->processId() : 0;
        if (m_registeredPid > 0 && !ChildRegistry::add(m_registeredPid, m_config.program)) {
            logDebug(m_config.logCategory, tr("The program could not be entered in the child list"));
        }
    });

    setState(State::Starting);
    m_readyTimer.start(config.readyFallbackMs);
    m_process->start(config.program, config.arguments);
    return true;
}

void ProcessRunner::stop() {
    if (!m_process || m_state == State::Idle || m_state == State::Stopping) {
        return;
    }
    m_userStop = true;
    m_readyTimer.stop();
    setState(State::Stopping);
    logInfo(m_config.logCategory, tr("Stopping the program"));
    m_process->terminate();
    m_killTimer.start(m_config.stopTimeoutMs);
}

void ProcessRunner::stopAndWait(int msecs) {
    if (!m_process || m_state == State::Idle) {
        return;
    }
    if (m_state != State::Stopping) {
        stop();
    }
    QProcess* process = m_process;
    if (process && !process->waitForFinished(msecs) && m_process == process) {
        killGroup();
        process->waitForFinished(1500);
    }
}

void ProcessRunner::forceKill() {
    if (!m_process || m_process->state() == QProcess::NotRunning) {
        return;
    }
    logWarn(m_config.logCategory, tr("The program did not stop in time, killing it"));
    killGroup();
}

void ProcessRunner::killGroup() {
    if (!m_process) {
        return;
    }
#ifdef Q_OS_UNIX
    const qint64 pid = m_process->processId();
    if (pid > 0) {
        ::kill(static_cast<pid_t>(-pid), SIGKILL);
    }
#endif
    m_process->kill();
}

void ProcessRunner::drain(bool isError) {
    if (!m_process) {
        return;
    }
    consume(isError ? m_process->readAllStandardError() : m_process->readAllStandardOutput(),
            isError);
}

void ProcessRunner::consume(const QByteArray& data, bool isError) {
    QByteArray& buffer = isError ? m_errBuf : m_outBuf;
    buffer.append(data);
    buffer.replace("\r\n", "\n");
    buffer.replace('\r', '\n');

    qsizetype start = 0;
    for (;;) {
        const qsizetype newline = buffer.indexOf('\n', start);
        if (newline < 0) {
            break;
        }
        handleLine(QString::fromUtf8(buffer.mid(start, newline - start)), isError);
        start = newline + 1;
    }
    buffer.remove(0, start);
    if (buffer.size() > kMaxPartialLine) { // a program that never ends its line
        handleLine(QString::fromUtf8(buffer), isError);
        buffer.clear();
    }
}

void ProcessRunner::flushPartial(bool isError) {
    QByteArray& buffer = isError ? m_errBuf : m_outBuf;
    if (!buffer.isEmpty()) {
        handleLine(QString::fromUtf8(buffer), isError);
        buffer.clear();
    }
}

void ProcessRunner::handleLine(const QString& rawText, bool isError) {
    const QString text = rawText.trimmed();
    if (text.isEmpty()) {
        return;
    }
    m_lines.append(text);
    while (m_lines.size() > kKeepLines) {
        m_lines.removeFirst();
    }

    // scrcpy marks its messages itself: "ERROR: ...", "WARN: ...", "INFO: ...".
    LogLevel level = isError ? LogLevel::Warning : LogLevel::Info;
    const QString head = text.left(32);
    if (head.contains(QLatin1String("ERROR:"))) {
        level = LogLevel::Error;
    } else if (head.contains(QLatin1String("WARN:"))) {
        level = LogLevel::Warning;
    } else if (head.contains(QLatin1String("DEBUG:"))) {
        level = LogLevel::Debug;
    } else if (head.contains(QLatin1String("INFO:"))) {
        level = LogLevel::Info;
    }
    log(level, m_config.logCategory, text);
    emit line(text, isError);

    if (m_state == State::Starting) {
        for (const QString& marker : std::as_const(m_config.readyMarkers)) {
            if (text.contains(marker)) {
                m_readyTimer.stop();
                setState(State::Running);
                break;
            }
        }
    }
}

void ProcessRunner::onFinished(int exitCode, QProcess::ExitStatus status) {
    if (!m_process) {
        return;
    }
    m_readyTimer.stop();
    m_killTimer.stop();
    consume(m_process->readAllStandardOutput(), false);
    consume(m_process->readAllStandardError(), true);
    flushPartial(false);
    flushPartial(true);

    Result result;
    result.exitCode = exitCode;
    if (m_userStop) {
        result.outcome = Outcome::StoppedByUser;
    } else if (status == QProcess::CrashExit) {
        result.outcome = Outcome::Crashed;
        result.errorString = m_process->errorString();
    } else if (exitCode == 0) {
        result.outcome = Outcome::ExitedNormally;
    } else {
        result.outcome = Outcome::Failed;
    }
    complete(result);
}

void ProcessRunner::onStartFailed() {
    if (!m_process) {
        return;
    }
    m_readyTimer.stop();
    m_killTimer.stop();
    Result result;
    result.outcome = Outcome::StartFailed;
    result.errorString = m_process->errorString();
    complete(result);
}

void ProcessRunner::complete(Result result) {
    ChildRegistry::remove(m_registeredPid);
    m_registeredPid = 0;
    if (m_process) {
        m_process->disconnect(this);
        m_process->deleteLater();
        m_process = nullptr;
    }
    result.lastLines = lastLines();
    m_userStop = false;
    switch (result.outcome) {
        case Outcome::StartFailed:
            logError(m_config.logCategory,
                     tr("The program could not be started: %1").arg(result.errorString));
            break;
        case Outcome::Crashed:
            logError(m_config.logCategory, tr("The program crashed: %1").arg(result.errorString));
            break;
        case Outcome::Failed:
            logError(m_config.logCategory,
                     tr("The program stopped with exit code %1").arg(result.exitCode));
            break;
        case Outcome::ExitedNormally:
            logInfo(m_config.logCategory, tr("The program ended"));
            break;
        case Outcome::StoppedByUser:
            logInfo(m_config.logCategory, tr("The program was stopped"));
            break;
    }
    setState(State::Idle);
    emit finished(result);
}

} // namespace scrism
