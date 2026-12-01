# Phase 10: GitHub Actions and release

How a release is built, checked and published, what is pinned, and what has and has not been
run. Scripts are in `packaging/release/` and `third_party/`, workflows in `.github/workflows/`.

## Making a release

1. On GitHub: Actions > Release > Run workflow. Choose the branch, type the tag, which is the
   version (`v1.0.0`, or `v1.0.0-rc1` for a pre-release), and `server_source` (`source`, or
   `prebuilt` as the fallback below). Pushing a tag (`git tag v1.0.0 && git push origin v1.0.0`)
   does the same.
2. The build sets that version in the program and in the package name
   (`Scrism-1.0.0-linux-x86_64.tar.gz`). `CMakeLists.txt` does not have to say the same; the
   workflow changes it in its own copy of the source only.
3. When all jobs are green, the package, its `.sha256` and the notes are in a **draft** release.
   Open Releases, check it, press **Publish release**. The tag is created on the built commit
   when you publish (a manual run) or already exists (a tag push).

The notes come from the `## 1.0.0 - <title>` section of `CHANGELOG.md` if there is one (a
pre-release `v1.0.0-rc1` uses the `1.0.0` section); without one the notes say so. Untick
`create_draft` for a build-only test: the package and the notes are then kept as workflow
artifacts for 30 days. Running a tag again replaces its earlier draft; a published release is
never overwritten (delete it first). To also change the version in the repository, run
`packaging/release/version.sh set 1.0.0` and commit.

## Workflows

`ci.yml` (push, pull request): on `debian:trixie`, `cmake --preset debug|asan`, build, `ctest`;
ShellCheck on all scripts and the release script test. The code is not checked with
clang-format: the existing sources do not follow `.clang-format` (about 590 differences with
clang-format 18), and enforcing it needs a one-time reformat of the whole tree.

`release.yml` (manual with a tag input, or a pushed tag `v*`):

| Job | Where | What |
| --- | --- | --- |
| Version | ubuntu | `version.sh parse-tag` (form of the tag) |
| scrcpy-server | ubuntu | pinned scrcpy source, JDK 17, Gradle (`third_party/build-server.sh`) |
| Build package | `debian:trixie` | scrcpy + adb (`third_party/build-scrcpy.sh`), Scrism build and `ctest`, `bundle.sh --strict-licenses`, `verify-bundle.sh` |
| Check in a clean container | `debian:trixie-slim` | only the graphics stack and fontconfig installed; `verify-bundle.sh`, `smoke-test.sh` |
| Release notes | ubuntu | `release-notes.sh`, shown in the run summary |
| Add to draft release | ubuntu | `gh release create --draft` with the package, its `.sha256` and the notes |

The package is built on Debian 13 (glibc 2.41), so it runs on Debian 13 and newer systems;
`share/scrism/min-glibc` records the exact minimum and the launcher checks it.

Every action is pinned to a commit SHA (comment: the version). The workflow token is read-only
except in the draft-release job.

## What is pinned

`third_party/versions.env`: scrcpy tag `v5.0.1` and its commit (the build stops when the tag
points elsewhere), and the checksum of scrcpy's official server file (fallback only).
Everything scrcpy downloads is pinned with a SHA-256 by scrcpy's own scripts at that tag: SDL,
dav1d, FFmpeg, libusb and the platform-tools zip with adb. Their versions are written into the
package (`licenses/scrcpy-static/STATIC-DEPENDENCIES.txt`). Qt 6 and the other libraries come
from the Debian 13 packages of the build container; their versions are in
`licenses/THIRD-PARTY-NOTICES.txt`.

### Updating the pins

1. Pick the scrcpy tag, get its commit: `git ls-remote https://github.com/Genymobile/scrcpy 'refs/tags/vX.Y.Z*'`
   (use the line ending in `^{}` if there is one).
2. Take the server checksum from "Option 2: Use prebuilt server" in `doc/build.md` of that tag.
3. Edit `third_party/versions.env`. Read the tag's `release/build_linux.sh`, `app/deps/*.sh` and
   its `.github/workflows/release.yml`: if its build packages changed, update
   `packaging/release/install-build-deps.sh`. Check Scrism's scrcpy options still exist
   (`--v4l2-sink`, `--video-source`, `--camera-*`, `--list-cameras`, ...). Run the Release
   workflow as a dry run.

## Decisions and deviations

* **scrcpy-server** is built from source, the way scrcpy's own workflow builds it. If Gradle or
  the Android SDK on the runner breaks, run the workflow manually with `server_source=prebuilt`.
  `BUILD-INFO.txt` and the release notes say which was used. A tag build never uses the
  fallback by itself.
* **adb** is Google's Platform-Tools binary, checked against the SHA-256 that scrcpy pins, not
  built from source (the Android platform source tree is not a practical build step). The
  notice files from the zip go into `licenses/adb/`.
* **Qt and the libraries Qt needs** come from Debian packages, not source. Their copyright
  files are copied into the package.
* **Static LGPL parts.** scrcpy's recipe links FFmpeg (LGPL) and libusb (LGPL) into `bin/scrcpy`.
  The package ships their license files, the source addresses with SHA-256 and says that
  `bin/scrcpy` can be replaced by a build with other versions. This is not legal advice.
* **Scrism's own license** is still not chosen; release notes and `THIRD-PARTY-NOTICES.txt` say
  so until a `LICENSE` file exists.
* The container image is `debian:trixie` by tag. Pin it by digest
  (`debian:trixie@sha256:...`) for fully repeatable builds.

## What has been run, and what has not

Run here (Ubuntu 24.04, 1 CPU, no GitHub):

* The full `ctest` suite (30 tests) with Qt 6.4, including the packaging tests with real
  `patchelf`, the new `release` test, ShellCheck at warning level on every script, and a parse and
  lint of both workflow files.
* A real package with real Qt, system scrcpy 1.25 and adb (`bundle.sh --use-system-tools`):
  `verify-bundle.sh` and `smoke-test.sh` pass (the first time Phase 9 ran on a real build).
* `fetch-scrcpy.sh` against the real scrcpy repository (tag and commit match).

**Not run**, so the first run on GitHub may need a correction:

* Both workflows, as workflows.
* The scrcpy source build (`release/build_linux.sh`: SDL, dav1d, FFmpeg, libusb), the Gradle build
  of the server, and the checks in `build-scrcpy.sh` on its result.
* The Debian 13 package names in `install-build-deps.sh` (they were checked against the Ubuntu
  24.04 archive; optional audio back ends are skipped if a name does not exist).
* The clean `debian:trixie-slim` check. If it reports a library it cannot find, install the
  Debian package for it in the workflow step if every desktop has it, or remove it from
  `packaging/excludelist.txt` so that it is bundled.
* Whether scrcpy 5.0.1's output still matches what Scrism's parsers expect (camera lists,
  capabilities). The option names all exist in 5.0.1; nothing was run against a phone.
* The `asan` CI job.
