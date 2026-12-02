# Screen mirroring

The Screen page shows the phone screen on the computer and lets you control it with mouse and
keyboard. The picture is drawn by scrcpy in its own window; Scrism sets it up, starts it and explains
what went wrong if it fails.

## Use

1. Connect the phone (USB or Wi-Fi) and select it on the Dashboard or Connection page.
2. Choose the values and press **Start mirroring**.
3. **Stop** ends it, **Restart** stops and starts again with the values on the page.
   Closing the scrcpy window also ends it ("Window closed").
4. **Screenshot** saves a picture of the phone screen into the screenshots folder (Settings > Storage).

## Settings on the page

| Setting | Meaning |
| --- | --- |
| Resolution | Longest side of the picture in pixels. "Original" sends the full size. |
| Frame rate | Frames per second. |
| Bitrate | Video quality in Mbps; higher is sharper and needs more bandwidth. |
| Rotation | Turn the picture (Automatic follows the phone). |
| Start in fullscreen | Open the window in fullscreen. |
| Keep window on top | Keep the window above other windows. |
| Hide window border | Remove the window frame. |
| Allow mouse and keyboard control | Switch off to only watch. |

The starting values come from Settings > Video defaults and Preview window.

If your scrcpy does not support an option, it is not used and the page tells you which one.

## If it does not start

The page shows what happened, the likely cause and what to do, plus the last lines of scrcpy's
output. The Logs page has the full output.
