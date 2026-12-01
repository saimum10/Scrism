# Camera mirroring (Phase 5)

## How it works

Like the screen, the camera picture is drawn by scrcpy, not by Scrism. Scrism
builds the arguments, starts the official `scrcpy` program with
`--video-source=camera`, follows it and explains what went wrong. scrcpy opens its
own window with the live camera picture. The phone needs no app; scrcpy starts its
helper on the phone as it does for the screen.

```
CameraPage -> CameraSession -> buildCameraArgs -> ProcessRunner -> scrcpy
     |              |                 ^
     |              |           ScrcpyEnvironment (--version, --help, paths)
     |              +--> cameraBlocker (scrcpy 2.2+, phone online, Android 12+)
     +--> CameraLister -> scrcpy --list-camera-sizes -> parseCameraList
```

* `CameraSession`: one camera session, with its own `ProcessRunner`. Screen and
  camera are separate scrcpy processes, so each starts and stops on its own and
  one failing does not stop the other.
* `buildCameraArgs`: pure function from `CameraOptions` to `--name=value`
  arguments. An option this scrcpy does not list in `--help` is not sent; the page
  names it instead (Rule 9).
* `CameraLister`: optional. "Detect cameras" asks the phone which cameras, sizes
  and frame rates it has. It runs in the background (a few seconds) and fills the
  drop-down lists. Mirroring works without it.
* `cameraBlocker`: the checks shared by Start and Detect, in this order: scrcpy
  ready, scrcpy 2.2 or newer, phone selected, phone online, Android 12 or newer.

## Options and what they become

| Page | scrcpy argument |
| --- | --- |
| Device | `--serial=<serial>` (always) |
| Source | `--video-source=camera` (always) |
| Direction | `--camera-facing=front\|back\|external` |
| Camera device (after Detect) | `--camera-id=<id>` instead of the direction |
| Resolution: size from the list | `--camera-size=WxH` |
| Resolution: Up to N px | `--max-size=N` |
| Frame rate | `--camera-fps=N` (omitted for Automatic) |
| Bitrate | `--video-bit-rate=NM` (`--bit-rate` on older scrcpy) |
| Microphone off (default) | `--no-audio` |
| Orientation | `--display-orientation=N` (`--orientation` if that is all there is) |
| Fullscreen / on top / borderless | `--fullscreen`, `--always-on-top`, `--window-borderless` |
| Window title | `--window-title=Scrism Camera - <model>` |

Rules the builder enforces:

* `--camera-id` and `--camera-facing` are never sent together; scrcpy refuses the
  pair. A chosen camera device wins over the direction.
* `--camera-size` and `--max-size` are never sent together; scrcpy refuses that
  pair too. Choosing both is reported as an error.
* Camera mirroring has no mouse and keyboard control, so the page has no control
  option and Scrism sends no `--no-control` for it.
* The camera source plays the phone's microphone by default. The page keeps it
  off (`--no-audio`) unless "Also play the phone's microphone" is ticked.

Orientation values are `0`, `90`, `180`, `270` and the mirrored `flip0`, `flip90`,
`flip180`, `flip270`. A mirrored picture is what most people expect from the front
camera. This rotates the window picture; a rotation of the captured stream itself
(`--capture-orientation`) is what the virtual webcam uses, see [WEBCAM.md](WEBCAM.md).

## Defaults

Direction, bitrate and the three window options start from Settings. Frame rate
and resolution start as Automatic: a camera offers only certain frame rates, and a
value it does not have makes scrcpy fail. Saving the Settings page changes the
values here only if that default itself changed.

## Android 12 and the phone's cameras

scrcpy can capture the camera from Android 12 (API 31). On an older phone Scrism
says so before it starts scrcpy and offers screen mirroring instead. While the
phone's Android version is still unknown (adb has not answered yet) Start is not
blocked; scrcpy's own message is explained if it refuses.

Some phones do not offer every camera to scrcpy. "Detect cameras" shows exactly
what scrcpy sees; if it reports none, mirroring will not work either.

## Errors

Besides the Phase 4 explanations, camera sessions get specific ones for: phone
older than Android 12, camera in use (another app or another scrcpy window),
camera switched off or blocked, no such camera, size or frame rate the camera does
not offer, and a video encoder failure (explained for the camera, with a hint that
screen mirroring running at the same time can cause it). Each is three lines (what,
likely cause, what to do) plus the last 20 output lines.

## Screen and camera at the same time

They are independent and both can run. Whether a phone can do both depends on its
video encoders and camera hardware; if it cannot, the second one fails and the
explanation above says why. Scrism does not stop the first one.

## Things that need a real phone to confirm

These were written from scrcpy's documentation and source, not tested against a
phone (this build environment had neither Qt nor a phone, and the code was not
compiled there):

* The exact text of `scrcpy --list-camera-sizes`. The parser accepts the heading
  line `--camera-id=0    (back, 4000x3000, fps=[15, 24, 30])`, the size lines
  `- 1920x1080` below it, an optional `[server] INFO: ` prefix, and ignores the
  high speed section. If a scrcpy version prints it differently, Detect reports
  "no cameras" and mirroring still works with Automatic settings.
* That scrcpy disables control by itself in camera mode (no flag is sent).
* That `--camera-fps` with a value from the camera's own list is accepted.
* The wording of scrcpy's camera errors that the explanations look for
  (`CAMERA_IN_USE`, `CAMERA_DISABLED`, "not supported before Android 12", ...).
* `--display-orientation` (and its `flip` values) on the scrcpy you bundle.
