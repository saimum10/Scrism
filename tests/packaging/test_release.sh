#!/usr/bin/env bash
# Tests the release scripts: version.sh, release-notes.sh, fetch-scrcpy.sh (pin check on a local
# repository) and build-server.sh (checksum of the prebuilt fallback). No network needed.
# Exit 77 = skipped (a needed tool is missing).
#
#   tests/packaging/test_release.sh [repo root]

set -uo pipefail

repo=${1:-$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)}
for tool in git tar gzip sha256sum awk curl; do
    command -v "$tool" >/dev/null || { echo "SKIP: $tool not found"; exit 77; }
done

T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
fails=0
ok()  { echo "  ok    $*"; }
bad() { echo "  FAIL  $*"; fails=$((fails + 1)); }
check() { local d=$1; shift; if "$@" >/dev/null 2>&1; then ok "$d"; else bad "$d"; fi; }
check_not() { local d=$1; shift; if "$@" >/dev/null 2>&1; then bad "$d"; else ok "$d"; fi; }

V=$repo/packaging/release/version.sh
N=$repo/packaging/release/release-notes.sh

echo "version.sh"
cat >"$T/CMakeLists.txt" <<'C'
cmake_minimum_required(VERSION 3.22)
project(Scrism VERSION 1.2.3 LANGUAGES CXX)
C
export SCRISM_CMAKE_FILE=$T/CMakeLists.txt
[ "$("$V" get)" = 1.2.3 ] && ok "reads the version" || bad "get"
[ "$("$V" check-tag v1.2.3)" = 1.2.3 ] && ok "accepts the matching tag, prints the release version" || bad "check-tag"
[ "$("$V" check-tag v1.2.3-rc1)" = 1.2.3-rc1 ] && ok "accepts a pre-release tag of the same version" || bad "check-tag rc"
check_not "rejects a tag for another version" "$V" check-tag v1.2.4
check_not "rejects a tag that is not a version" "$V" check-tag latest
[ "$("$V" parse-tag v7.8.9)" = 7.8.9 ] && ok "parse-tag takes any version, whatever CMakeLists.txt says" || bad "parse-tag"
[ "$("$V" parse-tag v7.8.9-beta.2)" = 7.8.9-beta.2 ] && [ "$("$V" prerelease v7.8.9-beta.2)" = true ] && ok "any suffix is a pre-release" || bad "parse-tag suffix"
check_not "parse-tag rejects a tag that is not a version" "$V" parse-tag 7.8
check_not "parse-tag rejects a bad suffix" "$V" parse-tag 'v1.2.3-'
check_not "check-tag still compares with CMakeLists.txt" "$V" check-tag v7.8.9
[ "$("$V" prerelease v1.2.3-beta2)" = true ] && [ "$("$V" prerelease v1.2.3)" = false ] && ok "tells pre-releases apart" || bad "prerelease"
"$V" set 1.3.0 >/dev/null 2>&1
[ "$("$V" get)" = 1.3.0 ] && grep -q 'cmake_minimum_required(VERSION 3.22)' "$T/CMakeLists.txt" \
    && ok "set changes only the project version" || bad "set"
check_not "set rejects a bad version" "$V" set 1.3
unset SCRISM_CMAKE_FILE
check "the real CMakeLists.txt has a readable version" "$V" get

echo "release-notes.sh"
cat >"$T/CHANGELOG.md" <<'C'
# Changelog

## 2.0.0 - Big release

First paragraph.

* item one
* item two

## 1.0.0 - Older

Old text.
C
out=$("$N" 2.0.0 --changelog "$T/CHANGELOG.md" 2>&1)
{ head -n1 <<<"$out" | grep -qx '# Scrism 2.0.0 - Big release' && grep -q 'item two' <<<"$out" && ! grep -q 'Old text' <<<"$out"; } \
    && ok "uses exactly the section of the version" || bad "section: $out"
out=$("$N" 2.0.0-rc1 --changelog "$T/CHANGELOG.md" 2>&1)
{ grep -q 'Pre-release' <<<"$out" && grep -q 'item one' <<<"$out"; } && ok "a pre-release uses the base version's section and says so" || bad "rc notes"
check_not "stops when the changelog has no section" "$N" 3.0.0 --changelog "$T/CHANGELOG.md"
out=$("$N" 3.0.0 --changelog "$T/CHANGELOG.md" --allow-missing 2>&1)
{ head -n1 <<<"$out" | grep -qx '# Scrism 3.0.0' && grep -q 'no changelog entry' <<<"$out"; } && ok "--allow-missing writes notes without a section" || bad "allow-missing: $out"
printf '# Changelog\n\n## 4.0.0 - Empty\n\n## 3.0.0 - x\ntext\n' >"$T/EMPTY.md"
check_not "stops on an empty section" "$N" 4.0.0 --changelog "$T/EMPTY.md"
check "the real CHANGELOG has a section for the current version" "$N" "$("$V" get)"

mkdir -p "$T/pkg/Scrism-2.0.0-linux-x86_64/share/scrism"
printf 'Scrism 2.0.0\nscrcpy: scrcpy 5.0.1\nadb: Android Debug Bridge version 1.0.41\nmin glibc: 2.41\nscrcpy-server: built from source\n' \
    >"$T/pkg/Scrism-2.0.0-linux-x86_64/share/scrism/BUILD-INFO.txt"
( cd "$T/pkg" && tar -czf Scrism-2.0.0-linux-x86_64.tar.gz Scrism-2.0.0-linux-x86_64 )
out=$("$N" 2.0.0 --changelog "$T/CHANGELOG.md" --archive "$T/pkg/Scrism-2.0.0-linux-x86_64.tar.gz" --repo me/scrism 2>&1)
sum=$(sha256sum "$T/pkg/Scrism-2.0.0-linux-x86_64.tar.gz" | cut -d' ' -f1)
grep -q "$sum" <<<"$out" && ok "lists the archive checksum" || bad "checksum missing"
grep -q 'glibc 2.41 or newer' <<<"$out" && ok "takes the glibc requirement from the package" || bad "glibc line"
grep -q '^\* scrcpy: scrcpy 5.0.1' <<<"$out" && grep -q '^\* scrcpy-server: built from source' <<<"$out" && ok "lists the components from BUILD-INFO" || bad "components"
grep -q 'tar -xzf Scrism-2.0.0-linux-x86_64.tar.gz' <<<"$out" && ok "has the extract and run commands" || bad "commands"
grep -q 'github.com/me/scrism/blob/v2.0.0/CHANGELOG.md' <<<"$out" && ok "links the full changelog" || bad "link"

echo "fetch-scrcpy.sh"
git init -q "$T/up" && git -C "$T/up" -c user.name=t -c user.email=t@t commit -q --allow-empty -m one && git -C "$T/up" tag v1.0
good=$(git -C "$T/up" rev-parse HEAD)
printf 'SCRCPY_REPO=%s\nSCRCPY_TAG=v1.0\nSCRCPY_COMMIT=%s\nSCRCPY_SERVER_URL=file://%s/server\nSCRCPY_SERVER_SHA256=%s\n' \
    "$T/up" "$good" "$T" "$(printf 'server-bytes' | sha256sum | cut -d' ' -f1)" >"$T/good.env"
printf 'SCRCPY_REPO=%s\nSCRCPY_TAG=v1.0\nSCRCPY_COMMIT=0000000000000000000000000000000000000000\n' "$T/up" >"$T/moved.env"
check "clones when the tag points at the pinned commit" env SCRISM_VERSIONS_ENV="$T/good.env" "$repo/third_party/fetch-scrcpy.sh" "$T/clone1"
check_not "refuses when the tag points somewhere else" env SCRISM_VERSIONS_ENV="$T/moved.env" "$repo/third_party/fetch-scrcpy.sh" "$T/clone2"
[ ! -e "$T/clone2" ] && ok "leaves nothing behind after a refusal" || bad "clone2 left behind"
check_not "refuses a destination that exists" env SCRISM_VERSIONS_ENV="$T/good.env" "$repo/third_party/fetch-scrcpy.sh" "$T/clone1"

echo "build-server.sh --prebuilt"
printf 'server-bytes' >"$T/server"
if command -v unzip >/dev/null && command -v zip >/dev/null; then
    ( cd "$T" && echo x >f && zip -q server.zip f ) && cp "$T/server.zip" "$T/server"
    printf 'SCRCPY_SERVER_URL=file://%s/server\nSCRCPY_SERVER_SHA256=%s\n' "$T" "$(sha256sum "$T/server" | cut -d' ' -f1)" >"$T/good.env"
    out=$(SCRISM_VERSIONS_ENV="$T/good.env" "$repo/third_party/build-server.sh" "$T/none" "$T/out/server" --prebuilt 2>&1)
    [ "$(tail -n1 <<<"$out")" = "server-source: official prebuilt" ] && ok "accepts a download with the right checksum" || bad "prebuilt: $out"
    printf 'SCRCPY_SERVER_URL=file://%s/server\nSCRCPY_SERVER_SHA256=%064d\n' "$T" 0 >"$T/bad.env"
    check_not "rejects a download with another checksum" env SCRISM_VERSIONS_ENV="$T/bad.env" "$repo/third_party/build-server.sh" "$T/none" "$T/out/server2" --prebuilt
    [ ! -e "$T/out/server2" ] && ok "removes a rejected download" || bad "bad download kept"
else
    echo "  skip  prebuilt server test (zip/unzip not installed)"
fi

echo
[ "$fails" = 0 ] && echo "PASSED" || { echo "FAILED: $fails"; exit 1; }
