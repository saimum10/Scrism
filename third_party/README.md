# third_party

Scripts for the release build of scrcpy and adb. Nothing here is built by CMake, and no scrcpy
source is stored in this repository.

| File | Purpose |
| --- | --- |
| `versions.env` | the pins: scrcpy tag and commit, fallback server checksum |
| `fetch-scrcpy.sh` | clone the pinned tag, stop if it no longer points at the pinned commit |
| `build-server.sh` | scrcpy-server: from source (Gradle) or the official file (`--prebuilt`) |
| `build-scrcpy.sh` | scrcpy and adb with scrcpy's own recipe; checks the result; lays out what `packaging/bundle.sh` takes |

Details, deviations and how to update the pins: [docs/RELEASE.md](../docs/RELEASE.md).
