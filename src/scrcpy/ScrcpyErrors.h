#pragma once

#include "adb/DeviceInfo.h"

#include <QString>
#include <QStringList>

namespace scrism {

enum class ScrcpyFailure {
    Generic,
    Crashed,
    DeviceNotFound,
    DeviceUnauthorized,
    DeviceOffline,
    DeviceLost,
    ServerConnection,
    ControlBlocked,
    EncoderFailed,
    DisplayFailed,
    ServerFileMissing,
    AdbProblem,
    MissingLibrary, // scrcpy cannot start because a shared library is not installed
    // Camera mirroring only
    CameraAndroidTooOld,
    CameraNotFound,
    CameraSize,
    CameraBusy,
    CameraDenied,
    // Virtual webcam only
    VideoDeviceBusy,
    VideoDeviceDenied,
    VideoDeviceMissing,
    VideoDeviceRejected,
    VideoDeviceFailed,
};

struct ScrcpyDiagnosis {
    ScrcpyFailure kind = ScrcpyFailure::Generic;
    Guidance guidance; // what happened, likely cause, what to do
};

// scrcpy's exit code when the device disappeared (from its source, not from
// its documentation; the output text is checked as well).
inline constexpr int kScrcpyExitDeviceDisconnected = 2;

// Explains why scrcpy stopped. lines are the last lines it printed (stdout and
// stderr together); crashed is true when the process was killed by a signal.
// Known messages get a specific explanation; anything else gets a generic one
// that says what the exit code was.
ScrcpyDiagnosis diagnoseScrcpyFailure(const QStringList& lines, int exitCode, bool crashed);

// Like diagnoseScrcpyFailure(), for a camera session: messages about the camera
// (too old Android, no such camera or size, camera in use, camera disabled) are
// recognised first, and a video encoder failure is explained for the camera. All
// other problems get the explanation of diagnoseScrcpyFailure().
ScrcpyDiagnosis diagnoseCameraFailure(const QStringList& lines, int exitCode, bool crashed);

// Like diagnoseCameraFailure(), for a virtual webcam session: messages about the video
// device (/dev/videoN busy, no permission, gone, refusing the format) are recognised
// first. Everything else is explained as a camera failure.
ScrcpyDiagnosis diagnoseWebcamFailure(const QStringList& lines, int exitCode, bool crashed);

} // namespace scrism
