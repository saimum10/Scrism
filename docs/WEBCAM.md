# Virtual webcam

The Virtual Webcam page sends the phone camera into a virtual camera (`/dev/videoN`). Video calls,
OBS, browsers and other programs then list it as an ordinary webcam, named "Scrism Camera".

It needs Android 12 or newer, a scrcpy built with V4L2 support (a Linux build of scrcpy 2.2 or newer)
and the Linux kernel module **v4l2loopback**. Screen and camera mirroring work without it.

## Use

1. Make sure the page shows **Ready** next to v4l2loopback (see below if it does not).
2. Pick the virtual camera, the phone camera (direction, or the exact camera after Detect cameras),
   size, frame rate and bitrate.
3. Press **Start virtual webcam**.
4. Choose "Scrism Camera" in the other program.
5. **Stop** ends the stream; the virtual camera stays.

The size and frame rate you choose are the size and frame rate of the webcam. "Also show a preview
window" opens scrcpy's window as well. Orientation turns the picture that other programs receive.

## Getting the module ready

| Status | What to do |
| --- | --- |
| Not installed | Install it. The page shows the command for your distribution and a Copy button. Debian/Ubuntu: `sudo apt install v4l2loopback-dkms linux-headers-$(uname -r)` |
| Not loaded | Press **Load module**. The system asks for your password. |
| Loaded, no camera | Unload and load the module again. |
| No permission | Add yourself to the `video` group: `sudo usermod -aG video $USER`, then log out and in. |
| Not supported here | This system has no Video4Linux (another OS or a container). |

To load it yourself, run this in a terminal (the number is the first free one from 10 up, so a real
webcam is not renumbered):

```
sudo modprobe v4l2loopback devices=1 video_nr=10 exclusive_caps=1 card_label="Scrism Camera"
```

The **Load module** button does the same through the system's own password dialog (polkit), because
`sudo` can only ask for a password in a terminal. If that dialog is not available, use the command
above. The module is gone after a restart; to load it at every start use
`/etc/modules-load.d/` and `/etc/modprobe.d/` with the same options.

With Secure Boot on, the module must be signed: enroll the key that the DKMS package asks for, or
turn Secure Boot off. Only virtual cameras can be chosen; a real webcam is never written to.

## Problems

| Message | What to do |
| --- | --- |
| The virtual camera is already in use | Stop the other program (another scrcpy, OBS) or choose another device. |
| This user may not write to the virtual camera | Add yourself to the `video` group (above). |
| The virtual camera is gone | Refresh, load the module, start again. |
| The camera is in use | Close the other app or scrcpy window that uses the phone camera, including Camera mirroring. |
| This scrcpy has no virtual webcam output | Use a Linux build of scrcpy with V4L2 support. |

The Logs page has the full scrcpy output.
