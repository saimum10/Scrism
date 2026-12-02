#pragma once

#include "core/AppPaths.h"
#include "core/Settings.h"

#include <QObject>
#include <QProcessEnvironment>
#include <QString>
#include <functional>

namespace scrism {

enum class AdbSource { None, Custom, Bundled, System };

struct AdbConfig {
    QString adbPath;
    AdbSource source = AdbSource::None;
    bool useSystemServer = false;
    int serverPort = limits::kAdbPortDefault;
    QString androidHome; // value for ANDROID_USER_HOME; empty = adb's own default (~/.android)

    bool operator==(const AdbConfig&) const = default;

    // Builds the configuration from the settings and the portable folder layout.
    static AdbConfig fromSettings(const AppSettings& settings, const AppPaths& paths,
                                  const QString& appDirPath);
};

struct AdbResult {
    bool started = false; // the process could be started at all
    bool timedOut = false;
    int exitCode = -1;
    QString out;
    QString err;

    bool ok() const { return started && !timedOut && exitCode == 0; }
    // Short text for logs and messages; never empty for a failed result.
    QString failureText() const;
};

// Runs the adb program. Every call is asynchronous (QProcess with a timeout),
// so the UI thread never waits for adb.
class AdbClient : public QObject {
    Q_OBJECT
public:
    using Callback = std::function<void(const AdbResult&)>;

    enum class KeyStore { Unknown, DataFolder, HomeFolder };

    explicit AdbClient(QObject* parent = nullptr);
    ~AdbClient() override;

    // Looks for adb in this order: the path from the settings, next to the
    // executable, <app folder>/../tools/ (the portable layout), then PATH.
    static QString findAdb(const QString& appDirPath, const QString& customPath,
                           AdbSource* source = nullptr);

    void setConfig(const AdbConfig& config);
    const AdbConfig& config() const { return m_config; }
    bool available() const { return !m_config.adbPath.isEmpty(); }

    // Port of the adb server this client talks to.
    int effectivePort() const;
    // Environment for adb and, later, for scrcpy (ANDROID_ADB_SERVER_PORT, ANDROID_USER_HOME).
    QProcessEnvironment environment() const;

    // Runs adb with these arguments. The callback is called once on the UI thread and
    // is dropped if the context object has been destroyed by then. logText, when it is
    // not empty, is written to the debug log instead of the arguments (for secrets such
    // as a pairing code).
    void run(const QStringList& args, int timeoutMs, const QObject* context, Callback callback,
             const QString& logText = QString());

    // Remember that this client started the server, so stop can kill it again.
    void noteServerStarted() { m_startedByUs = !m_config.useSystemServer; }
    // Stops the isolated server this client started. Never touches a system server.
    // Blocks for at most a few seconds; meant for shutdown.
    void killOwnServer();

    // Looks for the adb key after the server started and records where it is.
    void probeKeyStore();
    KeyStore keyStore() const { return m_keyStore; }
    QString keyDirectory() const { return m_keyDir; }

private:
    AdbConfig m_config;
    bool m_startedByUs = false;
    KeyStore m_keyStore = KeyStore::Unknown;
    QString m_keyDir;
};

} // namespace scrism
