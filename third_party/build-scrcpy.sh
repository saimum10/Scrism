#!/usr/bin/env bash
# Builds the scrcpy program for the package, from the pinned source, with scrcpy's own release
# recipe (release/build_linux.sh x86_64): SDL, dav1d, FFmpeg and libusb are downloaded as source
# (each with a SHA-256, pinned by scrcpy), built here and linked INTO the scrcpy program, and
# adb comes from the Android platform-tools zip, checked against its pinned SHA-256.
#
#   third_party/build-scrcpy.sh <scrcpy source folder> <scrcpy-server file> <output folder>
#
# Writes, ready for packaging/bundle.sh:
#   <out>/prefix/bin/scrcpy  <out>/prefix/share/scrcpy/scrcpy-server    --scrcpy-prefix
#   <out>/platform-tools/{adb,NOTICE.txt,source.properties}              --platform-tools
#   <out>/scrcpy-src/{LICENSE,NOTICE}                                    --scrcpy-src
#   <out>/static-licenses/                                               --static-licenses
#
# Needs the packages from packaging/release/install-build-deps.sh (--scrcpy).
set -euo pipefail

here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
# shellcheck source=third_party/versions.env
. "$here/versions.env"

die() { echo "build-scrcpy.sh: $*" >&2; exit 1; }
note() { echo "build-scrcpy.sh: $*"; }

src=${1:-}
server=${2:-}
out=${3:-}
if [ -z "$src" ] || [ -z "$server" ] || [ -z "$out" ]; then
    die "usage: $0 <scrcpy source folder> <scrcpy-server file> <output folder>"
fi
[ -x "$src/release/build_linux.sh" ] || die "$src/release/build_linux.sh not found; is $src the scrcpy source?"
[ -s "$server" ] || die "scrcpy-server file not found: $server"
for tool in meson ninja nasm cmake pkg-config wget shasum unzip readelf make autoreconf libtoolize; do
    command -v "$tool" >/dev/null || die "needed tool not found: $tool"
done
src=$(cd "$src" && pwd)
server=$(cd "$(dirname "$server")" && pwd)/$(basename "$server")
mkdir -p "$out"
out=$(cd "$out" && pwd)

# --- build ------------------------------------------------------------------------------------
( cd "$src" && release/build_linux.sh x86_64 )
dist=$src/release/work/build-linux-x86_64/dist
[ -x "$dist/scrcpy" ] || die "the build did not produce $dist/scrcpy"
[ -f "$dist/adb" ] || die "the build did not produce $dist/adb"

# --- checks on the result ---------------------------------------------------------------------
# The licenses we ship describe FFmpeg, SDL, dav1d and libusb as part of the scrcpy program.
# If one of them were loaded as a shared library instead, that text would be wrong.
if readelf -d "$dist/scrcpy" | grep -E 'NEEDED.*(libav|libsw|libSDL|libusb|libdav1d)'; then
    die "scrcpy depends on a shared FFmpeg, SDL, dav1d or libusb; expected a static build"
fi
note "shared libraries scrcpy needs:"
readelf -d "$dist/scrcpy" | sed -n 's/.*NEEDED.*\[\(.*\)\]/    \1/p'

version_line=$("$dist/scrcpy" --version 2>&1 | sed -n '1p' || true)
case $version_line in
    *"${SCRCPY_TAG#v}"*) note "$version_line" ;;
    *) die "scrcpy --version says \"$version_line\", expected ${SCRCPY_TAG#v}" ;;
esac
# Scrism's Virtual Webcam page (Phase 7) and Camera page (Phase 5) need these in the build.
help_text=$("$dist/scrcpy" --help 2>&1 || true)
for opt in --v4l2-sink --video-source --camera-facing --list-cameras; do
    grep -q -- "$opt" <<<"$help_text" || die "this scrcpy build has no $opt; Scrism needs it"
done

# --- lay out what bundle.sh wants -------------------------------------------------------------
rm -rf "$out/prefix" "$out/platform-tools" "$out/scrcpy-src" "$out/static-licenses"
mkdir -p "$out/prefix/bin" "$out/prefix/share/scrcpy" "$out/platform-tools" "$out/scrcpy-src" "$out/static-licenses"
install -m 755 "$dist/scrcpy" "$out/prefix/bin/scrcpy"
install -m 644 "$server" "$out/prefix/share/scrcpy/scrcpy-server"
install -m 755 "$dist/adb" "$out/platform-tools/adb"

# scrcpy's script unpacks only the adb file; the notice files stay in the zip it downloaded
# (and verified), so they are taken from there.
deps=$src/app/deps/work
zip=$(find "$deps/sources" -maxdepth 1 -name 'platform-tools-*-linux.zip' | head -n1)
[ -n "$zip" ] || die "the platform-tools zip is not in $deps/sources"
unzip -j -o -q "$zip" platform-tools/NOTICE.txt -d "$out/platform-tools" || die "NOTICE.txt is not in $zip"
unzip -j -o -q "$zip" platform-tools/source.properties -d "$out/platform-tools" || note "source.properties is not in $zip"

cp -L "$src/LICENSE" "$out/scrcpy-src/LICENSE"
[ -f "$src/NOTICE" ] && cp -L "$src/NOTICE" "$out/scrcpy-src/NOTICE"

# --- licenses of what was linked into scrcpy ----------------------------------------------------
# Each source folder keeps its own license files; they are copied unchanged.
for d in "$deps"/sources/*/; do
    name=$(basename "$d")
    case $name in platform-tools-*) continue ;; esac
    mkdir -p "$out/static-licenses/$name"
    find "$d" -maxdepth 1 -type f \( -iname 'COPYING*' -o -iname 'LICENSE*' -o -iname 'LICENCE*' -o -iname 'NOTICE*' \) \
        -exec cp -L {} "$out/static-licenses/$name/" \;
    compgen -G "$out/static-licenses/$name/*" >/dev/null || die "no license file found in the source of $name"
done

# Which source each component was built from: read from scrcpy's own scripts (no code is run).
sources_line() { # sources_line <script name> <label> <license>
    local script=$src/app/deps/$1 version url sha
    [ -f "$script" ] || { echo "  $2: script $1 not found" ; return 0; }
    version=$(sed -n 's/^VERSION=//p' "$script" | head -n1)
    url=$(sed -n 's/^URL="\(.*\)"$/\1/p' "$script" | head -n1)
    url=${url//\$VERSION/$version}
    sha=$(sed -n 's/^SHA256SUM=//p' "$script" | head -n1)
    printf '  %-9s %-8s %s\n            %s\n            SHA-256 %s\n' "$2" "$version" "$3" "$url" "$sha"
}
{
    cat <<TXT
Components linked into bin/scrcpy (static)
==========================================

bin/scrcpy was built by the Scrism release workflow from the official scrcpy source,
$SCRCPY_REPO
tag $SCRCPY_TAG, commit $SCRCPY_COMMIT, without any change to it, with scrcpy's own recipe
(release/build_linux.sh, which calls app/deps/*.sh at that tag). That recipe downloads the
sources below, checks each SHA-256, builds them and links them into the program.

TXT
    sources_line sdl.sh SDL "zlib license"
    sources_line dav1d.sh dav1d "BSD-2-Clause"
    sources_line ffmpeg.sh FFmpeg "LGPL-2.1-or-later (configured without any GPL part)"
    sources_line libusb.sh libusb "LGPL-2.1-or-later"
    cat <<TXT

The license files of these sources are in licenses/scrcpy-static/<name>/, unchanged.

FFmpeg and libusb are under the LGPL. Their source is at the addresses above (the same files
the build used). You may replace them: build scrcpy again from the commit above, with your own
versions of these libraries, and put the result in bin/scrcpy (Scrism starts the scrcpy it
finds in bin/, or the one chosen under Settings > scrcpy). The exact steps this package was
built with are in the Scrism source, docs/RELEASE.md and third_party/.

adb is not built from source. It is the program from Google's Android SDK Platform-Tools:
TXT
    sources_line adb_linux.sh platform-tools "Apache-2.0 (see licenses/adb/NOTICE.txt)"
} >"$out/static-licenses/STATIC-DEPENDENCIES.txt"

note "done: $out"
