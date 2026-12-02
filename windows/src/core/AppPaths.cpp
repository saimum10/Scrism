#include "AppPaths.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>

namespace scrism {

namespace {

// Creates the folder layout under base and proves that we can write to it.
bool prepare(const QString& base, QString* error) {
    const QStringList folders = {base, base + "/logs", base + "/screenshots"};
    for (const QString& folder : folders) {
        if (!QDir().mkpath(folder)) {
            *error = QObject::tr("Cannot create folder %1").arg(QDir::toNativeSeparators(folder));
            return false;
        }
    }
    QFile probe(base + "/.write-test");
    if (!probe.open(QIODevice::WriteOnly)) {
        *error = QObject::tr("Cannot write to folder %1").arg(QDir::toNativeSeparators(base));
        return false;
    }
    probe.close();
    probe.remove();
    return true;
}

AppPaths fromBase(AppPaths paths, const QString& base) {
    paths.dataDir = QDir::cleanPath(base);
    paths.logDir = paths.dataDir + "/logs";
    paths.screenshotsDir = paths.dataDir + "/screenshots";
    paths.configFile = paths.dataDir + "/config.ini";
    return paths;
}

} // namespace

AppPaths AppPaths::resolve(const QString& appDirPath, const QString& dataOverride,
                           const QString& fallbackBase) {
    AppPaths paths;

    QDir root(appDirPath);
    if (root.dirName() == "bin") {
        root.cdUp();
    }
    paths.rootDir = root.absolutePath();

    const QString primary =
        dataOverride.isEmpty() ? paths.rootDir + "/data" : QDir(dataOverride).absolutePath();

    QString error;
    if (prepare(primary, &error)) {
        return fromBase(paths, primary);
    }

    const QString fallback =
        fallbackBase.isEmpty()
            ? QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/scrism"
            : fallbackBase;

    QString fallbackError;
    if (prepare(fallback, &fallbackError)) {
        paths = fromBase(paths, fallback);
        paths.usingFallback = true;
        paths.problem = error;
        return paths;
    }

    paths.problem = error + "; " + fallbackError;
    return paths;
}

} // namespace scrism
