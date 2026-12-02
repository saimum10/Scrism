#pragma once

#include <QSet>
#include <QString>

namespace scrism {

// What the installed scrcpy supports, learned from "scrcpy --version" and
// "scrcpy --help" instead of being assumed. An option that is not in the help
// text is never sent (Rule 9).
struct ScrcpyCapabilities {
    QString version;     // e.g. "3.1"
    QSet<QString> flags; // long options found in the help, e.g. "--max-fps"

    bool supports(const QString& flag) const { return flags.contains(flag); }
    // Camera mirroring arrived in scrcpy 2.2 (--video-source, --camera-facing).
    bool supportsCamera() const {
        return supports(QStringLiteral("--video-source")) &&
               supports(QStringLiteral("--camera-facing"));
    }
    // First of these that is supported, or an empty string.
    QString firstSupported(const QStringList& candidates) const;
};

// "scrcpy 3.1 <https://github.com/Genymobile/scrcpy>" -> "3.1". Empty if the
// text does not look like scrcpy's version line.
QString parseScrcpyVersion(const QString& versionText);

// Every long option (--something) mentioned in the help text.
QSet<QString> parseScrcpyFlags(const QString& helpText);

} // namespace scrism
