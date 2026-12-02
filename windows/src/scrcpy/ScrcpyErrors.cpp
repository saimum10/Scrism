#include "ScrcpyErrors.h"

#include <QObject>
#include <QRegularExpression>
#include <initializer_list>
#include <csignal>

namespace scrism {

namespace {

bool any(const QString& haystack, std::initializer_list<const char*> needles) {
    for (const char* needle : needles) {
        if (haystack.contains(QLatin1String(needle))) {
            return true;
        }
    }
    return false;
}

} // namespace

ScrcpyDiagnosis diagnoseScrcpyFailure(const QStringList& lines, int exitCode, bool crashed) {
    ScrcpyDiagnosis d;
    // Normal progress messages (INFO, DEBUG) are left out of the search: they
    // mention encoders and codecs on every successful start.
    QStringList problemLines;
    for (const QString& line : lines) {
        const QString t = line.trimmed().toLower();
        const bool progress = t.startsWith(QLatin1String("info:")) ||
                              t.startsWith(QLatin1String("debug:")) ||
                              t.startsWith(QLatin1String("[server] info:")) ||
                              t.startsWith(QLatin1String("[server] debug:"));
        if (!progress) {
            problemLines << t;
        }
    }
    const QString text = problemLines.join(QLatin1Char('\n'));
    const QString fullText = lines.join(QLatin1Char('\n')).toLower();

    if (crashed) {
        // For a program that was ended by a signal, Qt reports the signal number as the
        // exit code.
        d.kind = ScrcpyFailure::Crashed;
        QString cause;
#ifdef Q_OS_WIN
        // On Windows a crashed program reports the NTSTATUS code of the exception as its exit
        // code (0xC0000005 = invalid memory access, 0xC0000135 = a DLL was not found).
        const quint32 code = static_cast<quint32>(exitCode);
        if (code == 0xC0000135u || code == 0xC0000139u || code == 0xC0000142u) {
            d.kind = ScrcpyFailure::MissingLibrary;
            d.guidance = {QObject::tr("scrcpy cannot start because a DLL is missing."),
                          QObject::tr("scrcpy.exe needs a DLL that is not next to it or not "
                                      "installed on this computer."),
                          QObject::tr("Extract the whole Scrism folder again (all files must stay "
                                      "together), or choose a complete scrcpy under Settings.")};
            return d;
        }
        if (code == 0xC0000005u) {
            cause = QObject::tr("It stopped with an invalid memory access, which points to a "
                                "fault in scrcpy or in a graphics driver.");
        } else if (code == 0xC0000409u || code == 0xC0000374u) {
            cause = QObject::tr("It stopped because of a fatal internal error (exit code "
                                "0x%1).").arg(code, 8, 16, QLatin1Char('0'));
        } else {
            cause = QObject::tr("The program was ended by the system (exit code 0x%1), for "
                                "example because of a graphics driver problem.")
                        .arg(code, 8, 16, QLatin1Char('0'));
        }
#else
        switch (exitCode) {
            case SIGKILL:
                cause = QObject::tr("The system ended it (signal 9). This usually means the "
                                    "computer ran out of memory.");
                break;
            case SIGSEGV:
            case SIGBUS:
            case SIGILL:
            case SIGFPE:
            case SIGABRT:
                cause = QObject::tr("It stopped with signal %1, which points to a fault in "
                                    "scrcpy or in a graphics driver.")
                            .arg(exitCode);
                break;
            default:
                cause = exitCode > 0
                            ? QObject::tr("The program was ended by the system (signal %1), "
                                          "for example because of a graphics driver problem.")
                                  .arg(exitCode)
                            : QObject::tr("The program was ended by the system (for example a "
                                          "graphics driver problem).");
                break;
        }
#endif
        d.guidance = {QObject::tr("scrcpy crashed."), cause,
                      QObject::tr("Start mirroring again. If it keeps crashing, look at the last "
                                  "output lines below and update scrcpy.")};
        return d;
    }

    if (any(text, {"error while loading shared libraries", "cannot open shared object file"})) {
        d.kind = ScrcpyFailure::MissingLibrary;
        QString library;
        static const QRegularExpression soName(QStringLiteral(R"(([\w.+\-]+\.so[\w.]*))"));
        for (const QString& line : lines) {
            if (line.contains(QLatin1String("shared object"), Qt::CaseInsensitive) ||
                line.contains(QLatin1String("shared libraries"), Qt::CaseInsensitive)) {
                const QRegularExpressionMatch m = soName.match(line);
                if (m.hasMatch()) {
                    library = m.captured(1);
                    break;
                }
            }
        }
        d.guidance = {QObject::tr("scrcpy cannot start because a library is missing."),
                      library.isEmpty()
                          ? QObject::tr("This scrcpy needs a shared library that is not "
                                        "installed on this computer.")
                          : QObject::tr("This scrcpy needs %1, which is not installed on this "
                                        "computer.")
                                .arg(library),
                      QObject::tr("Install the missing library with your package manager, or "
                                  "choose a complete scrcpy under Settings.")};
        return d;
    }

    if (any(text, {"unauthorized"})) {
        d.kind = ScrcpyFailure::DeviceUnauthorized;
        d.guidance = {QObject::tr("The phone has not allowed this computer."),
                      QObject::tr("USB debugging was not confirmed on the phone."),
                      QObject::tr("Unlock the phone and tap Allow on the USB debugging question, "
                                  "then start again.")};
    } else if (any(text, {"device offline", "device is offline"})) {
        d.kind = ScrcpyFailure::DeviceOffline;
        d.guidance = {QObject::tr("The phone is offline."),
                      QObject::tr("The connection to the phone is half open."),
                      QObject::tr("Unplug and plug the cable again, or use Reconnect on the "
                                  "Dashboard, then start again.")};
    } else if (any(text, {"inject_events", "injecting input events"})) {
        d.kind = ScrcpyFailure::ControlBlocked;
        d.guidance = {QObject::tr("The phone does not allow control from the computer."),
                      QObject::tr("Some phones need an extra permission before they accept "
                                  "mouse and keyboard input."),
                      QObject::tr("In Developer options turn on \"USB debugging (Security "
                                  "settings)\", or switch off mouse and keyboard control here.")};
    } else if (any(text, {"could not find any adb device", "no adb device", "no devices/emulators",
                          "device not found"}) ||
               (text.contains(QLatin1String("device '")) &&
                text.contains(QLatin1String("not found")))) {
        d.kind = ScrcpyFailure::DeviceNotFound;
        d.guidance = {QObject::tr("scrcpy could not find the phone."),
                      QObject::tr("The phone was unplugged or adb lost it."),
                      QObject::tr("Check the cable and the device list on the Dashboard, then "
                                  "start again.")};
    } else if (any(text, {"could not execute adb", "failed to execute adb", "adb: not found",
                          "adb: command not found", "failed to start adb"})) {
        d.kind = ScrcpyFailure::AdbProblem;
        d.guidance = {QObject::tr("scrcpy could not run adb."),
                      QObject::tr("The adb program is missing or cannot be started."),
                      QObject::tr("Check the adb program under Settings, then start again.")};
    } else if (any(text, {"scrcpy-server"}) &&
               any(text, {"no such file", "could not find", "cannot find", "failed to read",
                          "could not read", "not found"})) {
        d.kind = ScrcpyFailure::ServerFileMissing;
        d.guidance = {QObject::tr("scrcpy's phone-side file is missing."),
                      QObject::tr("This scrcpy installation is incomplete (scrcpy-server was "
                                  "not found)."),
                      QObject::tr("Reinstall scrcpy or choose a complete scrcpy under "
                                  "Settings.")};
    } else if (any(text, {"encoder", "mediacodec", "could not open codec"})) {
        d.kind = ScrcpyFailure::EncoderFailed;
        d.guidance = {QObject::tr("The phone could not encode the screen video."),
                      QObject::tr("The resolution, frame rate or bitrate is too high for the "
                                  "phone's video encoder, or the encoder is busy."),
                      QObject::tr("Choose a smaller resolution (for example 1920 px) or a "
                                  "lower bitrate and frame rate, then start again.")};
    } else if (any(text, {"could not initialize sdl", "could not create window",
                          "could not open display", "cannot open display", "no available video "
                          "device", "could not create renderer", "could not initialize "
                          "video"})) {
        d.kind = ScrcpyFailure::DisplayFailed;
        d.guidance = {QObject::tr("scrcpy could not open its window."),
                      QObject::tr("There is no usable display or graphics driver for it."),
                      QObject::tr("Run Scrism from a normal desktop session and check the "
                                  "graphics drivers.")};
    } else if (any(text, {"server connection failed", "could not connect to the server",
                          "connection refused", "connection reset", "unable to connect"})) {
        d.kind = ScrcpyFailure::ServerConnection;
        d.guidance = {QObject::tr("scrcpy could not connect to the phone."),
                      QObject::tr("The phone ended the connection, the cable or Wi-Fi link "
                                  "dropped, or the phone blocked the helper app."),
                      QObject::tr("Unlock the phone, check the connection and start again. "
                                  "Use Reconnect on the Dashboard if the phone shows as "
                                  "offline.")};
    } else if (exitCode == kScrcpyExitDeviceDisconnected ||
               any(fullText, {"device disconnected", "disconnected"})) {
        d.kind = ScrcpyFailure::DeviceLost;
        d.guidance = {QObject::tr("The phone was disconnected."),
                      QObject::tr("The cable was unplugged, the Wi-Fi link dropped or the phone "
                                  "went to sleep."),
                      QObject::tr("Connect the phone again and start mirroring.")};
    } else {
        d.kind = ScrcpyFailure::Generic;
        d.guidance = {QObject::tr("scrcpy stopped with an error (exit code %1).").arg(exitCode),
                      QObject::tr("See the last output lines below for the reason."),
                      QObject::tr("Fix the problem shown there and start again. The Logs page "
                                  "has the full output.")};
    }
    return d;
}

namespace {

// The output without scrcpy's normal progress lines, lower case.
QString problemText(const QStringList& lines) {
    QStringList problemLines;
    for (const QString& line : lines) {
        const QString t = line.trimmed().toLower();
        const bool progress = t.startsWith(QLatin1String("info:")) ||
                              t.startsWith(QLatin1String("debug:")) ||
                              t.startsWith(QLatin1String("[server] info:")) ||
                              t.startsWith(QLatin1String("[server] debug:"));
        if (!progress) {
            problemLines << t;
        }
    }
    return problemLines.join(QLatin1Char('\n'));
}

} // namespace

ScrcpyDiagnosis diagnoseCameraFailure(const QStringList& lines, int exitCode, bool crashed) {
    if (!crashed) {
        const QString text = problemText(lines);
        if (text.contains(QLatin1String("camera"))) {
            ScrcpyDiagnosis d;
            if (any(text, {"before android 12", "requires android 12", "android 12 or",
                           "api 31"})) {
                d.kind = ScrcpyFailure::CameraAndroidTooOld;
                d.guidance = {QObject::tr("Camera mirroring needs Android 12 or newer."),
                              QObject::tr("This phone runs an older Android version."),
                              QObject::tr("Use screen mirroring with this phone instead.")};
                return d;
            }
            if (any(text, {"camera_in_use", "camera in use", "already in use", "max_cameras_in_use",
                           "max cameras in use", "being used by another", "camera is busy"})) {
                d.kind = ScrcpyFailure::CameraBusy;
                d.guidance = {QObject::tr("The camera is in use."),
                              QObject::tr("Another app on the phone, or another scrcpy window, is "
                                          "using this camera."),
                              QObject::tr("Close the other camera app or the other camera window "
                                          "and start again.")};
                return d;
            }
            if (any(text, {"camera_disabled", "camera is disabled", "disabled by policy",
                           "disabled by the device", "permission denial", "securityexception",
                           "camera_error", "access denied", "permission denied"})) {
                d.kind = ScrcpyFailure::CameraDenied;
                d.guidance = {QObject::tr("The phone does not allow camera access."),
                              QObject::tr("The camera is switched off (for example by a privacy "
                                          "switch or a work policy), or the phone blocks it for "
                                          "this connection."),
                              QObject::tr("Unlock the phone, check the camera privacy setting and "
                                          "start again.")};
                return d;
            }
            if (any(text, {"size"}) &&
                any(text, {"not found", "not supported", "unsupported", "invalid", "no matching",
                           "could not find", "cannot find"})) {
                d.kind = ScrcpyFailure::CameraSize;
                d.guidance = {QObject::tr("The camera does not offer that size or frame rate."),
                              QObject::tr("Not every camera supports every size and frame rate."),
                              QObject::tr("Press Detect cameras and choose one of the listed "
                                          "sizes, or use Automatic.")};
                return d;
            }
            if (any(text, {"not found", "no matching", "could not find", "cannot find", "no camera",
                           "no such camera", "unknown camera", "invalid camera", "not available"})) {
                d.kind = ScrcpyFailure::CameraNotFound;
                d.guidance = {QObject::tr("The phone has no such camera."),
                              QObject::tr("There is no camera with that direction or id, or the "
                                          "phone does not offer it to scrcpy."),
                              QObject::tr("Press Detect cameras and choose one from the list, or "
                                          "use the other direction.")};
                return d;
            }
        }
    }

    ScrcpyDiagnosis d = diagnoseScrcpyFailure(lines, exitCode, crashed);
    if (d.kind == ScrcpyFailure::EncoderFailed) {
        d.guidance = {QObject::tr("The phone could not encode the camera video."),
                      QObject::tr("The camera size, frame rate or bitrate is too high for the "
                                  "phone's video encoder, or the encoder is busy (for example "
                                  "while screen mirroring runs)."),
                      QObject::tr("Choose a smaller camera size or a lower bitrate and frame rate, "
                                  "or stop screen mirroring, then start again.")};
    }
    return d;
}

} // namespace scrism
