# Camera mirroring

The Camera page shows the camera of the phone in a window on the computer. It needs Android 12 or
newer and scrcpy 2.2 or newer. The picture is drawn by scrcpy; the phone needs no app.

## Use

1. Connect the phone and select it.
2. Choose the front or back camera.
3. Press **Start camera**. **Stop** ends it, **Restart** starts again with the values on the page.

**Detect cameras** (optional) asks the phone which cameras, sizes and frame rates it offers and
fills the lists. Mirroring also works with everything on Automatic.

## Settings on the page

| Setting | Meaning |
| --- | --- |
| Direction | Front, back or external camera. |
| Camera device | A specific camera (after Detect cameras). It replaces the direction. |
| Resolution | A size from the list, or "Up to N px". |
| Frame rate | Automatic or one the camera offers. |
| Bitrate | Video quality in Mbps. |
| Orientation | Rotate or mirror the picture. Mirrored is usual for the front camera. |
| Also play the phone's microphone | Off by default. |
| Fullscreen / on top / no border | Window options. |

Camera mirroring has no mouse or keyboard control. Frame rate and resolution start as Automatic,
because a value the camera does not have makes scrcpy fail.

## Notes

* Screen and camera mirroring are separate and can run together if the phone can do both. If it
  cannot, the second one fails and the page says why.
* The phone camera serves one program at a time. If it is in use by another app or window, close that
  first.
* On a phone older than Android 12 the page says so before starting.
