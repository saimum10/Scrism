#pragma once

#include <QString>

namespace scrism {

// Where Scrism keeps its configuration, logs and screenshots.
//
// The portable package keeps everything in <app folder>/data. If that folder
// cannot be written (for example a read-only mount) the paths fall back to
// ~/.local/share/scrism and usingFallback is set so the UI can tell the user.
struct AppPaths {
    QString rootDir; // folder that contains bin/ (the portable root)
    QString dataDir; // empty if no usable location was found
    QString logDir;
    QString screenshotsDir;
    QString configFile;
    bool usingFallback = false;
    QString problem; // human readable reason when falling back or failing

    bool usable() const { return !dataDir.isEmpty(); }

    // appDirPath: folder of the executable. dataOverride: explicit data folder
    // (command line or SCRISM_DATA_DIR). fallbackBase: replacement for
    // ~/.local/share/scrism, mainly for tests.
    static AppPaths resolve(const QString& appDirPath, const QString& dataOverride = {},
                            const QString& fallbackBase = {});
};

} // namespace scrism
