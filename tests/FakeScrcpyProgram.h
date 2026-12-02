#pragma once

// A stand-in for the scrcpy program for tests: a shell script that answers
// --version and --help like scrcpy does and otherwise behaves as the environment
// variable FAKE_SCRCPY_MODE says. Every start is recorded in $FAKE_SCRCPY_LOG.
//
//   run (default)  prints its start-up lines and runs until SIGTERM
//   fail           prints "ERROR: Server connection failed" and exits with 1
//   disconnect     prints "WARN: Device disconnected" and exits with 2
//   crash          kills itself with SIGSEGV
//   quit           exits with 0 on its own (the user closed the window)
//   ignoreterm     ignores SIGTERM, only SIGKILL stops it (and its child)
//   helper         starts a helper (sleep) in its own group, writes its pid to
//                  $FAKE_SCRCPY_HELPER_PID, then runs like \"run\"; the helper outlives the program
//   stubbornhelper like helper, but the helper ignores SIGTERM
//   helperquit     starts a helper like helper, then exits with 0 at once
//   daemonhelper   like helper, but the helper starts a session of its own (like the adb server)
//   partial        prints lines with CRLF and without a final newline, then exits with 0
//   camerabusy     prints a camera-in-use exception and exits with 1
//   v4lbusy        prints that the v4l2 output device is busy and exits with 1
//   v4ldenied      prints that the v4l2 output device refuses access and exits with 1
//
// Started with --no-playback (a virtual webcam without preview) it prints the line scrcpy
// prints when its v4l2 sink is open instead of the window lines.
//
// Asked for --list-camera-sizes or --list-cameras it prints two cameras (back 0,
// front 1) and exits; mode fail makes that fail, mode nocameras prints no camera.
// Those calls are recorded in $FAKE_SCRCPY_LIST_LOG when it is set (not in
// $FAKE_SCRCPY_LOG, which only sees mirroring starts).

#include <QFile>
#include <QString>

inline const char* fakeScrcpyScript() {
    return R"FAKE(#!/bin/sh
case "$1" in
  --version)
    echo "scrcpy 3.1 <https://github.com/Genymobile/scrcpy>"
    echo "    dependencies: ffmpeg 7.1"
    exit 0 ;;
  --help)
    cat <<'HELP'
Usage: scrcpy [options]

Options:

    --always-on-top
        Make scrcpy window always on top (above other windows).

    -b, --video-bit-rate=value
        Encode the video at the given bit-rate.

    --capture-orientation=value
        Set the capture video orientation.

    --camera-facing=front|back|external
        Select the device camera by its lens facing.

    --camera-fps=value
        Specify the camera capture frame rate.

    --camera-id=id
        Specify the device camera id to mirror.

    --camera-size=<width>x<height>
        Specify an explicit camera capture size.

    --display-orientation=value
        Set the initial display orientation.

    -f, --fullscreen
        Start in fullscreen.

    --list-camera-sizes
        List the valid camera capture sizes.

    --list-cameras
        List cameras available on the device.

    --max-fps=value
        Limit the frame rate of screen capture.

    -m, --max-size=value
        Limit both the width and height of the video to value.

    --no-audio
        Disable audio forwarding.

    --no-playback
        Disable video and audio playback on the computer.

    --no-control
        Disable device control.

    -s, --serial=serial
        The device serial number.

    --v4l2-buffer=ms
        Add a buffering delay before pushing frames.

    --v4l2-sink=/dev/videoN
        Output to v4l2loopback device.

    --video-source=source
        Select the video source (display or camera).

    --window-borderless
        Disable window decorations.

    --window-title=text
        Set a custom window title.
HELP
    exit 0 ;;
esac
for arg in "$@"; do
  case "$arg" in
    --list-camera-sizes|--list-cameras)
      echo "$@" >> "${FAKE_SCRCPY_LIST_LOG:-/dev/null}"
      case "$FAKE_SCRCPY_MODE" in
        fail)
          echo "ERROR: Server connection failed" >&2
          exit 1 ;;
        nocameras)
          echo "scrcpy 3.1 <https://github.com/Genymobile/scrcpy>"
          echo "[server] INFO: List of cameras:"
          exit 0 ;;
      esac
      echo "scrcpy 3.1 <https://github.com/Genymobile/scrcpy>"
      cat <<'CAMS'
[server] INFO: List of cameras:
[server] INFO:     --camera-id=0    (back, 4000x3000, fps=[15, 24, 30])
[server] INFO:         - 4000x3000
[server] INFO:         - 1920x1080
[server] INFO:         - 1280x720
[server] INFO:       High speed capture (--camera-high-speed):
[server] INFO:         - 1280x720 (fps=[120, 240])
[server] INFO:     --camera-id=1    (front, 3264x2448, fps=[15, 30])
[server] INFO:         - 3264x2448
[server] INFO:         - 1920x1080
[server] INFO:         - 640x480
CAMS
      exit 0 ;;
  esac
done
echo "$@" >> "$FAKE_SCRCPY_LOG"
NOPLAY=0
SINK=
for arg in "$@"; do
  case "$arg" in
    --no-playback) NOPLAY=1 ;;
    --v4l2-sink=*) SINK="${arg#--v4l2-sink=}" ;;
  esac
done
echo "INFO: scrcpy 3.1 <https://github.com/Genymobile/scrcpy>"
echo "[server] INFO: Device: [Google] Pixel 7 (Android 14)"
if [ "$NOPLAY" = 1 ]; then
  echo "INFO: v4l2 sink started to device: $SINK"
else
  echo "INFO: Renderer: opengl"
  echo "INFO: Texture: 1080x2400"
fi
case "$FAKE_SCRCPY_MODE" in
  v4lbusy)
    echo "ERROR: Could not open v4l2 sink $SINK: Device or resource busy" >&2
    exit 1 ;;
  v4ldenied)
    echo "ERROR: Failed to open output device: $SINK (Permission denied)" >&2
    exit 1 ;;
esac
case "$FAKE_SCRCPY_MODE" in
  fail)
    echo "ERROR: Server connection failed" >&2
    exit 1 ;;
  disconnect)
    echo "WARN: Device disconnected" >&2
    exit 2 ;;
  camerabusy)
    echo "[server] ERROR: android.hardware.camera2.CameraAccessException: CAMERA_IN_USE (4): The camera device is in use already" >&2
    exit 1 ;;
  crash)
    kill -SEGV $$ ;;
  quit)
    exit 0 ;;
  partial)
    printf 'one\r\ntwo\nthree'
    exit 0 ;;
  ignoreterm)
    trap '' TERM
    sleep 30 &
    wait ;;
  helper)
    sleep 60 &
    echo $! > "$FAKE_SCRCPY_HELPER_PID" ;;
  stubbornhelper)
    sh -c "trap '' TERM; sleep 60" &
    echo $! > "$FAKE_SCRCPY_HELPER_PID" ;;
  helperquit)
    sleep 60 &
    echo $! > "$FAKE_SCRCPY_HELPER_PID"
    exit 0 ;;
  daemonhelper)
    setsid sleep 60 &
    echo $! > "$FAKE_SCRCPY_HELPER_PID" ;;
esac
trap 'exit 0' TERM
while :; do sleep 0.1; done
)FAKE";
}

inline bool writeScript(const QString& path, const QByteArray& text) {
    QFile script(path);
    if (!script.open(QIODevice::WriteOnly)) {
        return false;
    }
    script.write(text);
    script.close();
    return script.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner |
                                 QFileDevice::ExeOwner);
}

inline bool writeFakeScrcpy(const QString& path) {
    return writeScript(path, fakeScrcpyScript());
}
