#pragma once

#include "ScrcpyCapabilities.h"

#include <QString>
#include <QStringList>

namespace scrism {

// Everything the Screen page can ask of a mirroring session.
struct ScreenOptions {
    QString serial;           // adb serial; empty = the selected device (filled in by ScreenSession)
    int maxSize = 0;          // longest side in pixels, 0 = original
    int fps = 60;             // frames per second
    int bitrateMbps = 8;      // video bit rate in Mbps
    bool control = true;      // mouse and keyboard control
    bool fullscreen = false;
    bool alwaysOnTop = false;
    bool borderless = false;
    int rotation = -1;        // -1 = automatic, otherwise 0, 90, 180 or 270
    QString windowTitle;      // empty = scrcpy's own title
};

// Everything the Camera page can ask of a camera mirroring session. Camera
// mirroring has no mouse and keyboard control, so there is no option for it.
struct CameraOptions {
    QString serial;      // adb serial; empty = the selected device (filled in by CameraSession)
    QString facing = QStringLiteral("back"); // front, back or external; used when cameraId is empty
    QString cameraId;    // one camera from the list (--camera-id); empty = choose by facing
    QString size;        // "WxH" (--camera-size); empty = automatic
    int maxSize = 0;     // longest side in pixels (--max-size), 0 = none; not together with size
    int fps = 0;         // frames per second (--camera-fps), 0 = automatic
    int bitrateMbps = 8; // video bit rate in Mbps
    QString orientation; // empty = automatic; 0, 90, 180, 270, flip0, flip90, flip180, flip270
    bool microphone = false; // also play the phone's microphone; off sends --no-audio
    bool fullscreen = false;
    bool alwaysOnTop = false;
    bool borderless = false;
    QString windowTitle; // empty = scrcpy's own title
};

// Everything the Virtual Webcam page asks of a session: the phone camera is written into a
// v4l2loopback device (--v4l2-sink). The size and frame rate of the camera are the size and
// frame rate of the webcam. The microphone is never used.
struct WebcamOptions {
    QString serial;      // adb serial; empty = the selected device (filled in by WebcamSession)
    QString videoDevice; // /dev/videoN, a v4l2loopback device
    QString facing = QStringLiteral("back"); // front, back or external; used when cameraId is empty
    QString cameraId;    // one camera from the list (--camera-id); empty = choose by facing
    QString size;        // "WxH" (--camera-size); empty = automatic
    int maxSize = 0;     // longest side in pixels (--max-size), 0 = none; not together with size
    int fps = 0;         // frames per second (--camera-fps), 0 = automatic
    int bitrateMbps = 8; // video bit rate in Mbps
    QString orientation; // rotation of the stream itself (--capture-orientation): empty =
                         // automatic; 0, 90, 180, 270, flip0, flip90, flip180, flip270
    bool preview = false; // also open scrcpy's own window; off sends --no-playback
    int bufferMs = 0;     // --v4l2-buffer, a delay that smooths jitter; 0 = not sent
    QString windowTitle;  // for the preview window; empty = scrcpy's own title
};

struct BuiltArgs {
    QStringList args;
    // Options that were asked for but are not supported by this scrcpy; they are
    // not in args. Each entry is a short human readable text.
    QStringList skipped;
    QString error; // set when the options are invalid; args is empty then

    bool ok() const { return error.isEmpty(); }
};

// Turns the options into scrcpy arguments. Every argument uses the
// --name=value form. Pure function: no process, no I/O.
BuiltArgs buildScreenArgs(const ScreenOptions& options, const ScrcpyCapabilities& caps);

// Same for camera mirroring: --video-source=camera plus the camera choice, size,
// frame rate and bit rate. --camera-size and --max-size exclude each other (scrcpy
// refuses the pair), so that combination is reported as an error.
BuiltArgs buildCameraArgs(const CameraOptions& options, const ScrcpyCapabilities& caps);

// Same for the virtual webcam: the camera arguments of buildCameraArgs() (without a
// window and without audio) plus --v4l2-sink=<device>. --capture-orientation rotates what
// goes into the webcam, not just the preview. The device must be /dev/videoN, and a scrcpy
// that does not list --v4l2-sink (built without V4L2 support) is reported as an error.
BuiltArgs buildWebcamArgs(const WebcamOptions& options, const ScrcpyCapabilities& caps);

// The command as one line for the log; arguments with spaces are quoted.
QString commandLineText(const QString& program, const QStringList& args);

} // namespace scrism
