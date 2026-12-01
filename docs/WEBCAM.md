# Virtual webcam (Phase 7)

The Virtual Webcam page sends the phone camera into a virtual camera (`/dev/videoN`).
Video calls, OBS, browsers and other programs then list it as an ordinary webcam.
Scrism does this with scrcpy (`--video-source=camera --v4l2-sink=/dev/videoN`) and the
Linux kernel module **v4l2loopback**.

It needs Android 12 or newer (the camera source of scrcpy) and a scrcpy built with V4L2
support, which means a Linux build of scrcpy 2.2 or newer. Screen mirroring and camera
mirroring do not need any of this and work without it.

## What the page checks

Scrism reads the system when the page is shown, when Refresh is pressed and after the
module was loaded. It never polls and never writes to a device.

| State | What it means | What the page offers |
| --- | --- | --- |
| Module not installed | v4l2loopback is not installed for the running kernel | the install command (Copy) |
| Module not loaded | installed, but not loaded | Load module, and the same command to run yourself |
| Loaded, no camera | the module is loaded without a virtual camera for Scrism | what to do (unload and load again) |
| No permission | a virtual camera exists, but this user may not write to it | add yourself to the `video` group |
| Ready | a virtual camera exists and can be written | Start virtual webcam |
| Not supported here | no Video4Linux in this system (another OS, a container) | an explanation |

How a virtual camera is recognised: `/sys/class/video4linux/*/name` gives the name, and
`VIDIOC_QUERYCAP` gives the driver. The driver `v4l2 loopback` marks a virtual camera. A
real webcam is listed as "not a virtual camera" and cannot be chosen. A device that
cannot be asked (no permission to open it) counts as real. Scrism refuses to write into
anything else, even if you edit the config file.

## Installing the module

The page shows the command for your distribution (read from `/etc/os-release`):

* Debian, Ubuntu and derivatives: `sudo apt install v4l2loopback-dkms linux-headers-$(uname -r)`
* Fedora: `sudo dnf install akmod-v4l2loopback` (from RPM Fusion)
* Arch and derivatives: `sudo pacman -S v4l2loopback-dkms linux-headers`
* Other: install v4l2loopback from your packages, or build it from
  <https://github.com/v4l2loopback/v4l2loopback>.

If the kernel was updated since the last restart, its module folder is gone and the page
says to restart the computer.

## Loading the module

Load module asks for confirmation, then runs

```
pkexec modprobe v4l2loopback devices=1 video_nr=10 exclusive_caps=1 card_label="Scrism Camera"
```

The number is the lowest one from 10 up that no `/dev/video*` uses, so a real webcam is
not renumbered. `exclusive_caps=1` is what makes browsers and video-call programs accept
the device as a webcam. The password is asked by the system's own dialog (polkit);
Scrism never sees it and runs nothing as root itself. The command is handed to the system
as a list of arguments, not as a shell line. If `pkexec` is missing, the button is
disabled and the command can be run in a terminal.

After the module was loaded the page reads the devices again. Whatever the result, the
system decides, not the exit code.

Loading does not survive a restart. To load it at every start, use your distribution's
mechanism (`/etc/modules-load.d/` and `/etc/modprobe.d/`) with the same options.

### Secure Boot

With Secure Boot on, the kernel loads only signed modules. A DKMS package asks for a key
the first time (MOK enrollment); until it is enrolled, `modprobe` fails with "Key was
rejected by service". The page recognises this and says so. Enroll the key, or turn
Secure Boot off in the firmware settings.

## Using it

1. Pick the virtual camera, the phone camera (direction and, after Detect cameras, the
   exact camera), size, frame rate and bitrate.
2. Press Start virtual webcam. The status shows Starting, then Streaming, and the
   Dashboard shows the same.
3. Choose "Scrism Camera" in the other program.
4. Stop ends the stream; the device stays.

| Page setting | scrcpy option |
| --- | --- |
| Direction / Camera device | `--camera-facing` / `--camera-id` (only one is sent) |
| Resolution | `--camera-size=WxH` or `--max-size=N` |
| Frame rate | `--camera-fps` |
| Bitrate | `--video-bit-rate` |
| Orientation | `--capture-orientation` (rotates the stream that other programs receive) |
| (always) | `--no-audio`, `--v4l2-sink=/dev/videoN` |
| Preview off (default) | `--no-playback` |
| Preview on | no `--no-playback`; scrcpy shows its window as well |

The size and frame rate of the camera are the size and frame rate of the webcam. Other
programs may ask for another size; v4l2loopback hands them what scrcpy sends.

Notes:

* The phone camera serves one program at a time. While Camera mirroring is running, Start
  is held back and the page says why.
* Restart stops and starts again with the values shown. Changing size or frame rate of a
  device that other programs have open may need them to reopen it.
* Options this scrcpy does not list are not sent; the page names them.
* Without a preview, scrcpy prints nothing that says it is running; the stream counts as
  running after a few seconds, and a failure to open the device appears within one or two.

## Problems

| Message | Cause | What to do |
| --- | --- | --- |
| The virtual camera is already in use | another program (another scrcpy, OBS) writes into it | stop it or choose another device |
| This user may not write to the virtual camera | not in the device's group | `sudo usermod -aG video $USER`, log out and in |
| The virtual camera is gone | module unloaded or device removed | Refresh, load the module, start again |
| The device does not accept the video | not a v4l2loopback device, or set up for another size | choose a v4l2loopback device; unload and load the module |
| The camera is in use | another app or scrcpy window uses the phone camera | close it |
| This scrcpy has no virtual webcam output | a scrcpy built without V4L2 (no `--v4l2-sink`) | install a Linux build of scrcpy |

The messages that scrcpy prints for a busy or refused device are matched by the words
"v4l2", "video4linux", "/dev/video" or "output device" together with the reason
(permission denied, resource busy, no such file, invalid argument). If a scrcpy version
words them differently, the page still shows "scrcpy could not write to the virtual
camera" with the last output lines, and the Logs page has the full output.

## For developers

* `src/v4l2/V4l2Probe.*`: pure functions (`probeV4l2`, `v4l2Guidance`, `installAdvice`,
  `loadModuleArguments`, `explainModprobeFailure`, `isVideoDevicePath`). The paths and the
  `VIDIOC_QUERYCAP` call are parameters, so tests run on a computer built in a folder
  (`tests/FakeV4l2System.h`).
* `src/v4l2/V4l2Monitor.*`: the latest snapshot, scanned in a worker thread.
* `src/v4l2/V4l2ModuleLoader.*`: `pkexec modprobe`, asynchronous; the program is
  replaceable for tests.
* `src/scrcpy/WebcamSession.*`, `WebcamPrerequisites.*`, `buildWebcamArgs()`,
  `diagnoseWebcamFailure()`.
* `src/ui/pages/WebcamPage.*`.
* Tests: `tst_v4l2probe`, `tst_webcamargs`, `tst_webcamerrors`, `tst_webcamsession`,
  `tst_webcampage`, and additions to `tst_mainwindow` and `tst_settings`.
