#include "ScreenshotService.h"

#include "adb/AdbClient.h"
#include "core/Logger.h"

#include <QByteArray>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QSaveFile>
#include <QTimer>

namespace scrism {

namespace {
constexpr auto kCategory = "screen";
constexpr int kTimeoutMs = 20000;
} // namespace

ScreenshotService::ScreenshotService(const AdbClient& adb, QObject* parent)
    : QObject(parent), m_adb(adb) {}

ScreenshotService::~ScreenshotService() {
    if (m_process) {
        m_process->disconnect();
        m_process->kill();
        m_process->waitForFinished(500);
    }
}

bool ScreenshotService::looksLikePng(const QByteArray& data) {
    static const QByteArray signature("\x89PNG\r\n\x1a\n", 8);
    return data.size() > 64 && data.startsWith(signature);
}

QString ScreenshotService::uniquePath(const QString& directory) {
    const QString stem = QStringLiteral("scrism-%1")
                             .arg(QDateTime::currentDateTime().toString(
                                 QStringLiteral("yyyyMMdd-HHmmss")));
    QString path = QDir(directory).filePath(stem + QStringLiteral(".png"));
    for (int n = 1; QFileInfo::exists(path) && n < 1000; ++n) {
        path = QDir(directory).filePath(QStringLiteral("%1-%2.png").arg(stem).arg(n));
    }
    return path;
}

void ScreenshotService::finish(const QString& path, const Guidance& error) {
    if (m_process) {
        m_process->disconnect();
        m_process->deleteLater();
        m_process = nullptr;
    }
    if (path.isEmpty()) {
        logError(kCategory, tr("Screenshot failed: %1").arg(error.what));
    } else {
        logInfo(kCategory, tr("Screenshot saved to %1").arg(path));
    }
    emit finished(path, error);
}

bool ScreenshotService::capture(const QString& serial, const QString& directory) {
    if (m_process) {
        return false;
    }
    auto failLater = [this](const Guidance& g) {
        // Report asynchronously so the caller sees the same order as for a real capture.
        QTimer::singleShot(0, this, [this, g] { emit finished(QString(), g); });
        logError(kCategory, tr("Screenshot failed: %1").arg(g.what));
        return true;
    };

    if (directory.isEmpty()) {
        return failLater({tr("The screenshot cannot be saved."),
                          tr("There is no writable data folder."),
                          tr("Start Scrism from a folder that can be written to, or use "
                             "--data-dir.")});
    }
    if (!m_adb.available()) {
        return failLater({tr("adb was not found."), tr("Screenshots are taken through adb."),
                          tr("Choose the adb program under Settings.")});
    }
    if (serial.isEmpty()) {
        return failLater({tr("No device is selected."), tr("There is no phone to take a "
                                                            "screenshot of."),
                          tr("Select a phone on the Dashboard.")});
    }
    if (!QDir().mkpath(directory)) {
        return failLater({tr("The screenshot folder cannot be created."),
                          tr("%1 is not writable.").arg(QDir::toNativeSeparators(directory)),
                          tr("Check the permissions of the data folder.")});
    }

    auto* process = new QProcess(this);
    m_process = process;
    process->setProcessEnvironment(m_adb.environment());
    process->setProcessChannelMode(QProcess::SeparateChannels);
    process->setStandardInputFile(QProcess::nullDevice());
    auto* timer = new QTimer(process);
    timer->setSingleShot(true);

    // exec-out keeps the PNG bytes intact (shell would turn LF into CRLF).
    const QStringList args = {QStringLiteral("-s"), serial, QStringLiteral("exec-out"),
                              QStringLiteral("screencap"), QStringLiteral("-p")};
    logInfo(kCategory, tr("Taking a screenshot of %1").arg(serial));

    connect(process, &QProcess::errorOccurred, process,
            [this, process](QProcess::ProcessError error) {
                if (error == QProcess::FailedToStart && m_process == process) {
                    finish(QString(), {tr("adb could not be started."),
                                       process->errorString(),
                                       tr("Choose a working adb program under Settings.")});
                }
            });
    connect(process, &QProcess::finished, process,
            [this, process, directory](int exitCode, QProcess::ExitStatus status) {
                if (m_process != process) {
                    return;
                }
                const QByteArray image = process->readAllStandardOutput();
                const QString err = QString::fromUtf8(process->readAllStandardError()).trimmed();
                if (status != QProcess::NormalExit || exitCode != 0 || !looksLikePng(image)) {
                    finish(QString(),
                           {tr("The phone did not return a screenshot."),
                            err.isEmpty()
                                ? tr("adb returned no image (exit code %1).").arg(exitCode)
                                : err,
                            tr("Check that the phone is connected and unlocked, then try "
                               "again.")});
                    return;
                }
                const QString path = uniquePath(directory);
                QSaveFile file(path);
                if (!file.open(QIODevice::WriteOnly) || file.write(image) != image.size() ||
                    !file.commit()) {
                    finish(QString(), {tr("The screenshot could not be saved."),
                                       file.errorString(),
                                       tr("Check the permissions and free space of %1.")
                                           .arg(QDir::toNativeSeparators(directory))});
                    return;
                }
                finish(path, {});
            });
    connect(timer, &QTimer::timeout, process, [this, process] {
        if (m_process != process) {
            return;
        }
        process->kill();
        finish(QString(), {tr("The phone did not answer in time."),
                           tr("The screenshot took longer than %1 seconds.").arg(kTimeoutMs / 1000),
                           tr("Unlock the phone, check the connection and try again.")});
    });

    process->start(m_adb.config().adbPath, args);
    timer->start(kTimeoutMs);
    return true;
}

} // namespace scrism
