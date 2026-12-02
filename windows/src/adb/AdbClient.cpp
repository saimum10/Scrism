#include "AdbClient.h"

#include "core/Logger.h"

#include <QDir>
#include <QFileInfo>
#include <QPointer>
#include <QProcess>
#include <QStandardPaths>
#include <QTimer>
#include <memory>

namespace scrism {

namespace {
constexpr auto kCategory = "adb";

bool isExecutableFile(const QString& path) {
    const QFileInfo info(path);
    return info.isFile() && info.isExecutable();
}

QString sourceName(AdbSource source) {
    switch (source) {
        case AdbSource::Custom:
            return QStringLiteral("settings");
        case AdbSource::Bundled:
            return QStringLiteral("bundled");
        case AdbSource::System:
            return QStringLiteral("PATH");
        case AdbSource::None:
            break;
    }
    return QStringLiteral("none");
}
} // namespace

AdbConfig AdbConfig::fromSettings(const AppSettings& settings, const AppPaths& paths,
                                  const QString& appDirPath) {
    AdbConfig c;
    c.adbPath = AdbClient::findAdb(appDirPath, settings.adbPath, &c.source);
    c.useSystemServer = settings.adbUseSystemServer;
    c.serverPort = settings.adbServerPort;
    if (!c.useSystemServer && paths.usable()) {
        c.androidHome = paths.dataDir + QStringLiteral("/android");
    }
    return c;
}

QString AdbResult::failureText() const {
    if (!started) {
        return err.isEmpty() ? QObject::tr("adb could not be started") : err.trimmed();
    }
    if (timedOut) {
        return QObject::tr("adb did not answer in time");
    }
    const QString text = err.trimmed().isEmpty() ? out.trimmed() : err.trimmed();
    if (!text.isEmpty()) {
        return text;
    }
    return QObject::tr("adb failed (exit code %1)").arg(exitCode);
}

AdbClient::AdbClient(QObject* parent) : QObject(parent) {}

AdbClient::~AdbClient() = default;

QString AdbClient::findAdb(const QString& appDirPath, const QString& customPath,
                           AdbSource* source) {
    auto result = [&](const QString& path, AdbSource kind) {
        if (source) {
            *source = kind;
        }
        return path;
    };
    const QString custom = customPath.trimmed();
    if (!custom.isEmpty()) {
        if (isExecutableFile(custom)) {
            return result(QFileInfo(custom).absoluteFilePath(), AdbSource::Custom);
        }
        logWarn(kCategory, QObject::tr("The adb path from the settings is not usable: %1")
                               .arg(custom));
    }
    const QStringList bundled = {appDirPath + QStringLiteral("/adb.exe"),
                                 appDirPath + QStringLiteral("/../tools/adb.exe")};
    for (const QString& candidate : bundled) {
        if (isExecutableFile(candidate)) {
            return result(QFileInfo(candidate).absoluteFilePath(), AdbSource::Bundled);
        }
    }
    const QString onPath = QStandardPaths::findExecutable(QStringLiteral("adb"));
    if (!onPath.isEmpty()) {
        return result(onPath, AdbSource::System);
    }
    return result(QString(), AdbSource::None);
}

void AdbClient::setConfig(const AdbConfig& config) {
    m_config = config;
    m_keyStore = KeyStore::Unknown;
    m_keyDir.clear();
    if (!m_config.androidHome.isEmpty() && !QDir().mkpath(m_config.androidHome)) {
        logWarn(kCategory, tr("Cannot create the adb key folder %1, adb will use its default")
                               .arg(m_config.androidHome));
    }
    if (m_config.adbPath.isEmpty()) {
        logWarn(kCategory, tr("adb was not found"));
    } else {
        logInfo(kCategory, tr("Using adb %1 (%2), %3, port %4")
                               .arg(m_config.adbPath, sourceName(m_config.source),
                                    m_config.useSystemServer ? tr("system server")
                                                             : tr("own server"))
                               .arg(effectivePort()));
    }
}

int AdbClient::effectivePort() const {
    if (!m_config.useSystemServer) {
        return m_config.serverPort;
    }
    bool ok = false;
    const int env = qEnvironmentVariableIntValue("ANDROID_ADB_SERVER_PORT", &ok);
    return (ok && env > 0 && env < 65536) ? env : 5037;
}

QProcessEnvironment AdbClient::environment() const {
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    if (!m_config.useSystemServer) {
        env.insert(QStringLiteral("ANDROID_ADB_SERVER_PORT"), QString::number(m_config.serverPort));
        if (!m_config.androidHome.isEmpty() && QDir(m_config.androidHome).exists()) {
            env.insert(QStringLiteral("ANDROID_USER_HOME"), m_config.androidHome);
        }
    }
    return env;
}

void AdbClient::run(const QStringList& args, int timeoutMs, const QObject* context,
                    Callback callback, const QString& logText) {
    // Calls the callback only while the context object is alive.
    QPointer<const QObject> guard(context);
    Callback guarded = [guard, callback](const AdbResult& r) {
        if (guard) {
            callback(r);
        }
    };
    callback = guarded;
    if (m_config.adbPath.isEmpty()) {
        AdbResult r;
        r.err = tr("adb was not found");
        QTimer::singleShot(0, this, [callback, r] { callback(r); });
        return;
    }

    logDebug(kCategory, QStringLiteral("adb %1")
                            .arg(logText.isEmpty() ? args.join(QLatin1Char(' ')) : logText));

    auto* process = new QProcess(this);
    process->setProcessEnvironment(environment());
    process->setProcessChannelMode(QProcess::SeparateChannels);
    process->setStandardInputFile(QProcess::nullDevice());
    auto* timer = new QTimer(process);
    timer->setSingleShot(true);
    auto done = std::make_shared<bool>(false);

    auto finish = [process, done, callback](AdbResult result) {
        if (*done) {
            return;
        }
        *done = true;
        result.out = QString::fromUtf8(process->readAllStandardOutput());
        result.err = QString::fromUtf8(process->readAllStandardError());
        process->deleteLater();
        callback(result);
    };

    connect(process, &QProcess::errorOccurred, process, [finish](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            AdbResult r;
            r.started = false;
            r.exitCode = -1;
            finish(r);
        }
    });
    connect(process, &QProcess::finished, process,
            [finish](int exitCode, QProcess::ExitStatus status) {
                AdbResult r;
                r.started = true;
                r.exitCode = status == QProcess::NormalExit ? exitCode : -1;
                finish(r);
            });
    connect(timer, &QTimer::timeout, process, [process, finish] {
        AdbResult r;
        r.started = true;
        r.timedOut = true;
        process->kill();
        finish(r);
    });

    process->start(m_config.adbPath, args);
    timer->start(timeoutMs);
}

void AdbClient::killOwnServer() {
    if (!m_startedByUs || m_config.useSystemServer || m_config.adbPath.isEmpty()) {
        return;
    }
    m_startedByUs = false;
    QProcess p;
    p.setProcessEnvironment(environment());
    p.setStandardInputFile(QProcess::nullDevice());
    p.start(m_config.adbPath, {QStringLiteral("kill-server")});
    if (!p.waitForFinished(3000)) {
        p.kill();
        p.waitForFinished(500);
        logWarn(kCategory, tr("adb kill-server did not finish in time"));
        return;
    }
    logInfo(kCategory, tr("Stopped the adb server on port %1").arg(m_config.serverPort));
}

void AdbClient::probeKeyStore() {
    m_keyStore = KeyStore::Unknown;
    m_keyDir.clear();

    if (!m_config.androidHome.isEmpty()) {
        // adb stores the key either in $ANDROID_USER_HOME or in $ANDROID_USER_HOME/.android,
        // depending on its version, so both places are checked.
        for (const QString& sub : {QString(), QStringLiteral("/.android")}) {
            const QString dir = m_config.androidHome + sub;
            if (QFileInfo::exists(dir + QStringLiteral("/adbkey"))) {
                m_keyStore = KeyStore::DataFolder;
                m_keyDir = dir;
                logInfo(kCategory, tr("The adb key is stored in %1").arg(dir));
                return;
            }
        }
    }
    const QString home = QDir::homePath() + QStringLiteral("/.android");
    if (QFileInfo::exists(home + QStringLiteral("/adbkey"))) {
        m_keyStore = KeyStore::HomeFolder;
        m_keyDir = home;
        if (!m_config.androidHome.isEmpty()) {
            logWarn(kCategory, tr("This adb ignores ANDROID_USER_HOME, so the adb key is in %1")
                                   .arg(home));
        } else {
            logInfo(kCategory, tr("The adb key is stored in %1").arg(home));
        }
    }
}

} // namespace scrism
