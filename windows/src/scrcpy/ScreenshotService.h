#pragma once

#include "adb/DeviceInfo.h"

#include <QObject>
#include <QString>

class QProcess;

namespace scrism {

class AdbClient;

// Takes a screenshot of the phone with "adb exec-out screencap -p" and saves it
// as a PNG file. scrcpy has no screenshot function of its own. It works with or
// without a running mirroring session. The image is read as raw bytes, so it is
// not changed on the way.
class ScreenshotService : public QObject {
    Q_OBJECT
public:
    explicit ScreenshotService(const AdbClient& adb, QObject* parent = nullptr);
    ~ScreenshotService() override;

    bool busy() const { return m_process != nullptr; }

    // Starts the capture; the result arrives as finished(). Returns false (and
    // emits nothing) if another capture is still running.
    bool capture(const QString& serial, const QString& directory);

    // Name of the next file in the folder: scrism-YYYYMMDD-HHMMSS.png, with a
    // number added if it exists already.
    static QString uniquePath(const QString& directory);
    // True if the bytes start with the PNG signature and are not trivially short.
    static bool looksLikePng(const QByteArray& data);

signals:
    // path is set on success; otherwise error explains the failure.
    void finished(const QString& path, const scrism::Guidance& error);

private:
    void finish(const QString& path, const Guidance& error);

    const AdbClient& m_adb;
    QProcess* m_process = nullptr;
};

} // namespace scrism

Q_DECLARE_METATYPE(scrism::Guidance)
