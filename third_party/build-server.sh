#!/usr/bin/env bash
# Produces the scrcpy-server file that scrcpy pushes to the phone.
#
#   third_party/build-server.sh <scrcpy source folder> <output file> [--prebuilt]
#
# Default: builds it from the pinned source with scrcpy's own release/build_server.sh
# (Gradle, JDK 17 and the Android SDK; the GitHub runner image has them, set GRADLE=gradle to
# use the installed Gradle instead of the wrapper, as scrcpy's own workflow does).
# --prebuilt: downloads scrcpy's official release file instead and checks its SHA-256 from
# versions.env. That is the fallback when the Gradle build is broken; the package then says so in
# share/scrism/BUILD-INFO.txt.
#
# The last line printed is "server-source: built from source" or "server-source: official prebuilt".
set -euo pipefail

here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
# SCRISM_VERSIONS_ENV points at another pin file (the tests use it).
# shellcheck source=third_party/versions.env
. "${SCRISM_VERSIONS_ENV:-$here/versions.env}"

die() { echo "build-server.sh: $*" >&2; exit 1; }

src=${1:-}
out=${2:-}
mode=${3:-source}
if [ -z "$src" ] || [ -z "$out" ]; then
    die "usage: $0 <scrcpy source folder> <output file> [--prebuilt]"
fi
case $mode in source|--prebuilt) ;; *) die "unknown option: $mode" ;; esac
mkdir -p "$(dirname "$out")"

if [ "$mode" = "--prebuilt" ]; then
    command -v curl >/dev/null || die "curl not found"
    command -v sha256sum >/dev/null || die "sha256sum not found"
    curl --fail --location --silent --show-error --output "$out" "$SCRCPY_SERVER_URL"
    got=$(sha256sum "$out" | cut -d' ' -f1)
    [ "$got" = "$SCRCPY_SERVER_SHA256" ] || { rm -f "$out"; die "checksum of the downloaded server is $got, expected $SCRCPY_SERVER_SHA256"; }
    echo "server-source: official prebuilt"
else
    [ -x "$src/release/build_server.sh" ] || die "$src/release/build_server.sh not found; is $src the scrcpy source?"
    ( cd "$src" && release/build_server.sh )
    built=$src/release/work/build-server/server/scrcpy-server
    [ -f "$built" ] || die "the build did not produce $built"
    cp "$built" "$out"
    echo "server-source: built from source"
fi

# The file is a zip (an Android package); a broken download or build shows up here.
command -v unzip >/dev/null && { unzip -tq "$out" >/dev/null || die "$out is not a valid archive"; }
[ -s "$out" ] || die "$out is empty"
