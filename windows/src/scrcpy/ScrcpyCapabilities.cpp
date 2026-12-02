#include "ScrcpyCapabilities.h"

#include <QRegularExpression>
#include <QStringList>

namespace scrism {

QString ScrcpyCapabilities::firstSupported(const QStringList& candidates) const {
    for (const QString& flag : candidates) {
        if (supports(flag)) {
            return flag;
        }
    }
    return {};
}

QString parseScrcpyVersion(const QString& versionText) {
    static const QRegularExpression re(QStringLiteral("^\\s*scrcpy\\s+(\\d[^\\s]*)"),
                                       QRegularExpression::MultilineOption);
    const QRegularExpressionMatch m = re.match(versionText);
    return m.hasMatch() ? m.captured(1) : QString();
}

QSet<QString> parseScrcpyFlags(const QString& helpText) {
    // "--" that is not part of a longer run of dashes or a word, then the name.
    static const QRegularExpression re(QStringLiteral("(?<![A-Za-z0-9-])(--[a-z][a-z0-9-]*)"));
    QSet<QString> flags;
    auto it = re.globalMatch(helpText);
    while (it.hasNext()) {
        QString flag = it.next().captured(1);
        while (flag.endsWith(QLatin1Char('-'))) {
            flag.chop(1);
        }
        if (flag.size() > 2) {
            flags.insert(flag);
        }
    }
    return flags;
}

} // namespace scrism
