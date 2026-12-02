#include "adb/AdbClient.h"
#include "adb/DeviceManager.h"
#include "core/AppInfo.h"
#include "core/AppPaths.h"
#include "core/ChildRegistry.h"
#include "core/CrashGuard.h"
#include "core/Diagnostics.h"
#include "core/Logger.h"
#include "core/RuntimeCheck.h"
#include "core/SettingsStore.h"
#include "scrcpy/ScrcpyEnvironment.h"
#include "ui/MainWindow.h"
#include "ui/Icons.h"
#include "ui/Theme.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QMessageBox>
#include <QStandardPaths>
#include <QStyleFactory>
#include <QTimer>
#include <cstdio>
#include <cstring>

using namespace scrism;

namespace {

// --check runs without a window, so it must be recognised before QApplication is created
// (QApplication aborts when there is no display, which is exactly what the check reports).
bool wantsCheck(int argc, char* argv[]) {
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--check") == 0) {
            return true;
        }
    }
    return false;
}

ProgramSource toSource(AdbSource source) {
    switch (source) {
        case AdbSource::Custom:
            return ProgramSource::Custom;
        case AdbSource::Bundled:
            return ProgramSource::Bundled;
        case AdbSource::System:
            return ProgramSource::System;
        case AdbSource::None:
            break;
    }
    return ProgramSource::None;
}

// Same search order as ScrcpyEnvironment::findScrcpy, so the answer matches what the
// application will really use.
ProgramSource scrcpySourceOf(const QString& found, const QString& custom, const QString& appDir) {
    if (found.isEmpty()) {
        return ProgramSource::None;
    }
    const QString customTrimmed = custom.trimmed();
    if (!customTrimmed.isEmpty() && QFileInfo(customTrimmed).absoluteFilePath() == found) {
        return ProgramSource::Custom;
    }
    const QStringList bundled = {appDir + QStringLiteral("/scrcpy"),
                                 appDir + QStringLiteral("/../tools/scrcpy")};
    for (const QString& candidate : bundled) {
        if (QFileInfo(candidate).absoluteFilePath() == found) {
            return ProgramSource::Bundled;
        }
    }
    return ProgramSource::System;
}

RuntimeFacts gatherRuntimeFacts(const QString& appDir, const AppPaths& paths,
                                const AppSettings& settings) {
    RuntimeFacts f;
    f.version = kAppVersion;

    const QDir root(paths.rootDir);
    f.packaged = root.exists(QStringLiteral("lib")) && root.exists(QStringLiteral("plugins"));
    f.qtPlatformPluginFound =
        !QDir(paths.rootDir + QStringLiteral("/plugins/platforms"))
             .entryList({QStringLiteral("libq*.so")}, QDir::Files)
             .isEmpty();

    AdbSource adbSource = AdbSource::None;
    f.adbPath = AdbClient::findAdb(appDir, settings.adbPath, &adbSource).toStdString();
    f.adbSource = toSource(adbSource);

    const QString scrcpy = ScrcpyEnvironment::findScrcpy(appDir, settings.scrcpyPath);
    f.scrcpyPath = scrcpy.toStdString();
    f.scrcpySource = scrcpySourceOf(scrcpy, settings.scrcpyPath, appDir);
    f.scrcpyServerPath = ScrcpyEnvironment::findServer(scrcpy).toStdString();

    const bool wayland = !qEnvironmentVariable("WAYLAND_DISPLAY").isEmpty();
    const bool x11 = !qEnvironmentVariable("DISPLAY").isEmpty();
    f.hasDisplay = wayland || x11;
    f.sessionType = wayland ? "wayland" : (x11 ? "x11" : "");

    if (paths.usable()) {
        f.dataDir = paths.dataDir.toStdString();
    }
    f.dataFallback = paths.usingFallback;
    f.dataProblem = paths.problem.toStdString();

    const SystemInfo info = readSystemInfo();
    f.glibc = info.glibc.toStdString();
    f.v4l2loopbackLoaded = info.v4l2loopbackLoaded;
    f.pkexecFound = !QStandardPaths::findExecutable(QStringLiteral("pkexec")).isEmpty();
    return f;
}

// scrism --check [--quiet] [--data-dir <folder>]
// Exit code 0: Scrism can start (warnings are allowed). 1: something it needs is missing.
// The launcher runs this before opening the window and shows the text when it fails.
int runRuntimeCheck(int argc, char* argv[]) {
    QCoreApplication app(argc, argv);
    QCoreApplication::setApplicationName(kAppName);
    QCoreApplication::setApplicationVersion(QString::fromLatin1(kAppVersion));

    QCommandLineParser parser;
    parser.addHelpOption();
    parser.addOption(QCommandLineOption(QStringLiteral("check")));
    parser.addOption(QCommandLineOption(QStringLiteral("quiet")));
    parser.addOption(QCommandLineOption(QStringLiteral("data-dir"), QString(),
                                        QStringLiteral("folder")));
    parser.process(app);

    QString dataOverride = parser.value(QStringLiteral("data-dir"));
    if (dataOverride.isEmpty()) {
        dataOverride = qEnvironmentVariable("SCRISM_DATA_DIR");
    }
    const QString appDir = app.applicationDirPath();
    const AppPaths paths = AppPaths::resolve(appDir, dataOverride);

    // The same settings as the window would use, so a path chosen under Settings is checked.
    AppSettings settings;
    if (paths.usable()) {
        SettingsStore store(paths.configFile);
        store.load();
        settings = store.settings();
    }

    const std::vector<CheckItem> items =
        evaluateRuntime(gatherRuntimeFacts(appDir, paths, settings));
    const std::string text =
        formatRuntimeReport(kAppVersion, items, parser.isSet(QStringLiteral("quiet")));
    std::fputs(text.c_str(), stdout);
    return hasBlockingProblem(items) ? 1 : 0;
}

} // namespace

int main(int argc, char* argv[]) {
    if (wantsCheck(argc, argv)) {
        return runRuntimeCheck(argc, argv);
    }
    QApplication app(argc, argv);
    QApplication::setApplicationName(kAppName);
    QApplication::setApplicationVersion(QString::fromLatin1(kAppVersion));
    // Wayland shells (and KDE/GNOME on X11) find the taskbar icon through the name of the
    // .desktop file. The portable launcher writes "scrism-portable.desktop", so it tells us
    // that name; an installed package uses "scrism.desktop".
    // The name is only announced when that .desktop file really exists. Announcing a name
    // that nothing matches (a portable folder started by double click has no menu entry)
    // makes some desktops look for it and show a generic icon instead of the window's own.
    {
        const QString desktopId =
            qEnvironmentVariable("SCRISM_DESKTOP_ID", QStringLiteral("scrism"));
        if (!QStandardPaths::locate(QStandardPaths::ApplicationsLocation,
                                    desktopId + QStringLiteral(".desktop"))
                 .isEmpty()) {
            QGuiApplication::setDesktopFileName(desktopId);
        }
    }
    QGuiApplication::setWindowIcon(icons::appIcon());
    QApplication::setStyle(QStyleFactory::create(QStringLiteral("Fusion")));

    QCommandLineParser parser;
    parser.setApplicationDescription(
        QObject::tr("Portable Android screen and camera mirroring for Linux."));
    parser.addHelpOption();
    parser.addVersionOption();
    QCommandLineOption dataDirOption(
        QStringLiteral("data-dir"),
        QObject::tr("Keep configuration and logs in <folder> instead of next to the application."),
        QObject::tr("folder"));
    QCommandLineOption verboseOption(
        QStringLiteral("verbose"), QObject::tr("Write debug messages and echo the log to stderr."));
    // --check is handled before this point (see wantsCheck); the options are listed here so
    // that --help describes them.
    QCommandLineOption checkOption(
        QStringLiteral("check"),
        QObject::tr("Check that everything Scrism needs is present, print the result and exit."));
    QCommandLineOption quietOption(QStringLiteral("quiet"),
                                   QObject::tr("With --check: print only the problems."));
    parser.addOption(dataDirOption);
    parser.addOption(verboseOption);
    parser.addOption(checkOption);
    parser.addOption(quietOption);
    parser.process(app);

    QString dataOverride = parser.value(dataDirOption);
    if (dataOverride.isEmpty()) {
        dataOverride = qEnvironmentVariable("SCRISM_DATA_DIR");
    }
    const bool verbose = parser.isSet(verboseOption);

    const AppPaths paths = AppPaths::resolve(app.applicationDirPath(), dataOverride);

    Logger logger;
    Logger::Options logOptions;
    logOptions.directory = paths.logDir;
    logOptions.level = verbose ? LogLevel::Debug : LogLevel::Info;
    logOptions.echoToStderr = verbose;
    const bool logFileOk = logger.start(logOptions);
    installQtMessageHandler();

    logInfo("app", QObject::tr("Scrism %1 starting").arg(QString::fromLatin1(kAppVersion)));
    if (!paths.usable()) {
        logError("app", QObject::tr("No usable data folder: %1").arg(paths.problem));
    } else {
        if (paths.usingFallback) {
            logWarn("app", QObject::tr("Using fallback data folder %1 (%2)")
                               .arg(paths.dataDir, paths.problem));
        }
        logInfo("app", QObject::tr("Data folder: %1").arg(paths.dataDir));
        if (!logFileOk) {
            logWarn("app", QObject::tr("Cannot write the log file, logging to memory only"));
        }
    }

    // Crash handling and cleanup come first, before anything is started. A crash writes a
    // report next to the log; scrcpy processes that an earlier run left behind are ended.
    QString crashReport;
    if (paths.usable()) {
        CrashGuard::install(paths.logDir, QString::fromLatin1(kAppVersion));
        crashReport = CrashGuard::pendingReport(paths.logDir);
        const QString childFile = paths.dataDir + QStringLiteral("/run/children.txt");
        for (const ChildRegistry::Stale& stale : ChildRegistry::cleanupStale(childFile)) {
            logWarn("app", QObject::tr("Left over from an earlier run: %1 (process %2) - %3")
                               .arg(stale.program)
                               .arg(stale.pid)
                               .arg(stale.ended ? QObject::tr("ended") : QObject::tr("not ours any more")));
        }
        ChildRegistry::setStateFile(childFile);
    }
    // SIGINT, SIGTERM and SIGHUP close the window instead of killing Scrism in the middle
    // of something, so scrcpy is stopped properly.
    TerminationSignals termination;

    SettingsStore store(paths.configFile);
    store.load();
    if (!verbose) {
        logger.setLevel(store.settings().logLevel);
    }
    logger.setKeepFiles(store.settings().logKeepFiles);

    const SystemInfo info = readSystemInfo();
    logInfo("app", QObject::tr("Qt %1, kernel %2, platform %3, glibc %4")
                       .arg(info.qtVersion, info.kernel, QGuiApplication::platformName(),
                            info.glibc.isEmpty() ? QStringLiteral("n/a") : info.glibc));

    Theme theme(app);
    theme.setMode(store.settings().theme);

    // Device detection. The adb server is started after the window is shown, so a slow
    // or missing adb never delays the first frame.
    AdbClient adb;
    DeviceManager devices(adb);
    devices.setConfig(AdbConfig::fromSettings(store.settings(), paths, app.applicationDirPath()));
    QObject::connect(&store, &SettingsStore::changed, &devices, [&] {
        devices.setConfig(
            AdbConfig::fromSettings(store.settings(), paths, app.applicationDirPath()));
    });

    MainWindow window(paths, store, logger, theme, devices);
    window.show();
    QObject::connect(&termination, &TerminationSignals::requested, &window, [&window](int signal) {
        logInfo("app", QObject::tr("Received %1, closing").arg(CrashGuard::signalName(signal)));
        window.close();
        QApplication::quit();
    });
    if (!crashReport.isEmpty()) {
        logWarn("app", QObject::tr("The last run ended in a crash: %1").arg(crashReport));
        window.reportCrash(crashReport);
        CrashGuard::acknowledge(crashReport);
    }
    QTimer::singleShot(0, &devices, [&devices] { devices.start(); });

    const int result = app.exec();
    devices.stop();

    logInfo("app", QObject::tr("Scrism exiting with code %1").arg(result));
    removeQtMessageHandler();
    logger.stop();
    return result;
}
