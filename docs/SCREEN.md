# Screen mirroring (Phase 4)

## How it works

Scrism does not draw the phone screen itself. It builds the arguments, starts the
official `scrcpy` program, follows it and explains what went wrong. scrcpy opens
its own window with the live picture and handles mouse and keyboard in it.

```
ScreenPage -> ScreenSession -> ScrcpyArgsBuilder -> ProcessRunner -> scrcpy
                    |                 ^
                    |           ScrcpyEnvironment (--version, --help, paths)
                    +--> DeviceManager (is the phone still there?)
```

* `ScrcpyEnvironment`: finds scrcpy and reads its options once at start-up.
* `ScrcpyArgsBuilder`: pure function from options to `--name=value` arguments.
* `ProcessRunner`: one process, its own process group, line-by-line output.
* `ScreenSession`: ties them together, stops when the phone disappears.
* `ScreenshotService`: `adb exec-out screencap -p`, independent of scrcpy.

## Options and what they become

| Page | scrcpy argument |
| --- | --- |
| Device | `--serial=<serial>` (always) |
| Resolution | `--max-size=N` (omitted for Original) |
| Frame rate | `--max-fps=N` |
| Bitrate | `--video-bit-rate=NM` (`--bit-rate` on older scrcpy) |
| Control off | `--no-control` |
| Fullscreen | `--fullscreen` |
| Keep on top | `--always-on-top` |
| Hide border | `--window-borderless` |
| Rotation | `--display-orientation=N` (`--orientation` if that is all there is) |
| Window title | `--window-title=Scrism - <model>` |

An option that does not appear in `scrcpy --help` is never sent; the Screen page
lists it as not supported.

## Stop and exit

Stop sends SIGTERM (scrcpy cleans up the phone side itself). After 3 seconds the
whole process group is killed. Closing Scrism stops scrcpy first. Closing the
scrcpy window is a normal end ("Window closed"). A failure shows three lines and
the last output lines; the Logs page has everything.

## Things that need a real phone to confirm

These depend on scrcpy's exact behaviour and were written from its documentation,
not tested against a phone:

* The start-up lines used to switch the state from Starting to Running
  (`INFO: Texture:`, `INFO: Renderer:`, `[server] INFO: Device:`). Without any of
  them the state changes after 10 seconds anyway.
* Exit code 2 meaning "device disconnected".
* The wording of scrcpy's error messages that the explanations look for.
* `--display-orientation` as the rotation option on the scrcpy you bundle.
