#!/usr/bin/env bash
# Tests the packaging scripts with a small fake tree (no Qt, scrcpy or adb needed):
# bundle.sh, verify-bundle.sh and the launcher. Exit 77 = skipped (a needed tool is missing).
#
#   tests/packaging/test_bundle.sh [repo root]

set -uo pipefail

repo=${1:-$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)}
for tool in gcc ldd objdump sha256sum tar gzip awk; do
    command -v "$tool" >/dev/null || { echo "SKIP: $tool not found"; exit 77; }
done

T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
export SCRISM_NO_AUTO_SHORTCUT=1   # the launcher tests must not write into the real home folder
fails=0
ok()  { echo "  ok    $*"; }
bad() { echo "  FAIL  $*"; fails=$((fails + 1)); }
check() { # check <description> <command...>
    local d=$1; shift
    if "$@" >/dev/null 2>&1; then ok "$d"; else bad "$d"; fi
}
check_not() {
    local d=$1; shift
    if "$@" >/dev/null 2>&1; then bad "$d"; else ok "$d"; fi
}

# --- a fake build: a library only the package knows, three programs, two Qt plugins ---------
mkdir -p "$T/fakelibs" "$T/build/portable/bin" "$T/qt/plugins/platforms" "$T/qt/plugins/imageformats" \
         "$T/scrcpy/bin" "$T/scrcpy/share/scrcpy" "$T/scrcpy-src" "$T/pt"

cat >"$T/fake.c" <<'C'
int fake_value(void) { return 42; }
C
gcc -shared -fPIC -o "$T/fakelibs/libfake.so.1" -Wl,-soname,libfake.so.1 "$T/fake.c"
ln -s libfake.so.1 "$T/fakelibs/libfake.so"

cat >"$T/scrism.c" <<'C'
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
int fake_value(void);
int main(int argc, char** argv) {
    int quiet = 0, check = 0;
    for (int i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "--version")) { printf("Scrism 9.9.9 %d\n", fake_value()); return 0; }
        if (!strcmp(argv[i], "--check")) check = 1;
        if (!strcmp(argv[i], "--quiet")) quiet = 1;
    }
    if (check) {
        const char* rc = getenv("FAKE_CHECK_RC");
        int code = rc ? atoi(rc) : 0;
        if (code == 1) puts("[ MISSING ] adb: not found");
        else if (!quiet) puts("[ ok      ] everything");
        return code;
    }
    puts("GUI started");
    return 0;
}
C
cat >"$T/tool.c" <<'C'
#include <stdio.h>
int fake_value(void);
int main(int argc, char** argv) {
    (void)argv;
    printf(argc > 1 ? "tool 9.9 %d\n" : "tool\n", fake_value());
    return 0;
}
C
cat >"$T/plugin.c" <<'C'
int fake_value(void);
int plugin_value(void) { return fake_value(); }
C
L="-L$T/fakelibs -lfake"
gcc -o "$T/build/portable/bin/scrism" "$T/scrism.c" $L
gcc -o "$T/scrcpy/bin/scrcpy" "$T/tool.c" $L
gcc -o "$T/pt/adb" "$T/tool.c" $L
gcc -shared -fPIC -o "$T/qt/plugins/platforms/libqxcb.so" "$T/plugin.c" $L
gcc -shared -fPIC -o "$T/qt/plugins/imageformats/libqjpeg.so" "$T/plugin.c" $L
echo "server" >"$T/scrcpy/share/scrcpy/scrcpy-server"
echo "Apache License fake" >"$T/scrcpy-src/LICENSE"
echo "scrcpy notice" >"$T/scrcpy-src/NOTICE"
echo "adb notice" >"$T/pt/NOTICE.txt"

# shellcheck disable=SC2120   # the extra arguments are for callers that need them
bundle() {
    "$repo/packaging/bundle.sh" --build-dir "$T/build" --scrcpy-prefix "$T/scrcpy" --platform-tools "$T/pt" \
        --scrcpy-src "$T/scrcpy-src" --qt-plugins "$T/qt/plugins" --lib-path "$T/fakelibs" \
        --version 9.9.9 --out "$T/dist" --no-rpath "$@"
}

echo "bundle.sh"
bundle >"$T/bundle.log" 2>&1
check "builds a package" test -f "$T/dist/Scrism-9.9.9-linux-x86_64.tar.gz"
check "writes a checksum file" test -f "$T/dist/Scrism-9.9.9-linux-x86_64.tar.gz.sha256"
tar -xzf "$T/dist/Scrism-9.9.9-linux-x86_64.tar.gz" -C "$T"
P=$T/Scrism-9.9.9-linux-x86_64
check "bundles a library the system does not have" test -f "$P/lib/libfake.so.1"
check_not "does not bundle the C library" bash -c "ls '$P/lib' | grep -E '^(libc|libm|ld-linux)'"
check "keeps the execute bits" test -x "$P/bin/scrcpy" -a -x "$P/bin/adb" -a -x "$P/Scrism"
check "ships scrcpy-server where the program looks for it" test -f "$P/share/scrcpy/scrcpy-server"
check "ships qt.conf next to the program" test -f "$P/bin/qt.conf"
check "records the oldest glibc" test -s "$P/share/scrism/min-glibc"
check "copies scrcpy LICENSE and NOTICE unchanged" bash -c "cmp '$T/scrcpy-src/LICENSE' '$P/licenses/scrcpy/LICENSE' && cmp '$T/scrcpy-src/NOTICE' '$P/licenses/scrcpy/NOTICE'"
check "copies the adb NOTICE" test -f "$P/licenses/adb/NOTICE.txt"
check "writes the notice file" grep -q 'third-party components' "$P/licenses/THIRD-PARTY-NOTICES.txt"
check "does not ship a data folder" test ! -e "$P/data"
check "package has no absolute build paths in the manifest" bash -c "! grep -q '$T' '$P/share/scrism/MANIFEST.sha256'"

# Reproducible: same inputs and SOURCE_DATE_EPOCH give the same archive.
SOURCE_DATE_EPOCH=1700000000 bundle >/dev/null 2>&1; a=$(sha256sum <"$T/dist/Scrism-9.9.9-linux-x86_64.tar.gz")
SOURCE_DATE_EPOCH=1700000000 bundle >/dev/null 2>&1; b=$(sha256sum <"$T/dist/Scrism-9.9.9-linux-x86_64.tar.gz")
[ "$a" = "$b" ] && ok "same inputs give the same archive" || bad "archive is not reproducible"

# A relative --lib-path used to give a package with no libraries and no error.
(cd "$T" && "$repo/packaging/bundle.sh" --build-dir build --scrcpy-prefix scrcpy --platform-tools pt \
        --scrcpy-src scrcpy-src --qt-plugins qt/plugins --lib-path fakelibs --version 9.9.9 --out dist-rel --no-rpath >/dev/null 2>&1)
check "a relative --lib-path still bundles the libraries" bash -c "tar -tzf '$T/dist-rel/Scrism-9.9.9-linux-x86_64.tar.gz' | grep -q 'lib/libfake.so.1'"
check_not "a --lib-path folder that does not exist is an error" \
    "$repo/packaging/bundle.sh" --build-dir "$T/build" --scrcpy-prefix "$T/scrcpy" --platform-tools "$T/pt" \
    --qt-plugins "$T/qt/plugins" --lib-path "$T/nope" --version 9.9.9 --out "$T/dist4" --no-rpath

check_not "stops when a library cannot be found" \
    "$repo/packaging/bundle.sh" --build-dir "$T/build" --scrcpy-prefix "$T/scrcpy" --platform-tools "$T/pt" \
    --qt-plugins "$T/qt/plugins" --version 9.9.9 --out "$T/dist2" --no-rpath
check_not "--strict-licenses stops on an incomplete license bundle" bundle --strict-licenses

echo "static scrcpy dependencies (--static-licenses, --build-info)"
mkdir -p "$T/static/ffmpeg-1.0" "$T/static/sdl-1.0"
echo "FFmpeg LGPL text" >"$T/static/ffmpeg-1.0/COPYING.LGPLv2.1"
echo "zlib text" >"$T/static/sdl-1.0/LICENSE.txt"
echo "static list" >"$T/static/STATIC-DEPENDENCIES.txt"
bundle --static-licenses "$T/static" --build-info "scrism-commit: abc123" --build-info "scrcpy-server: built from source" \
    --out "$T/dist-static" >/dev/null 2>&1
tar -xzf "$T/dist-static/Scrism-9.9.9-linux-x86_64.tar.gz" -C "$T/dist-static"
PS=$T/dist-static/Scrism-9.9.9-linux-x86_64
check "copies the static licenses unchanged" bash -c "cmp '$T/static/ffmpeg-1.0/COPYING.LGPLv2.1' '$PS/licenses/scrcpy-static/ffmpeg-1.0/COPYING.LGPLv2.1' && cmp '$T/static/STATIC-DEPENDENCIES.txt' '$PS/licenses/scrcpy-static/STATIC-DEPENDENCIES.txt'"
check "the notice says what is linked into scrcpy" grep -q 'Linked into bin/scrcpy itself' "$PS/licenses/THIRD-PARTY-NOTICES.txt"
check "BUILD-INFO has the extra lines" bash -c "grep -q '^scrism-commit: abc123' '$PS/share/scrism/BUILD-INFO.txt' && grep -q '^scrcpy-server: built from source' '$PS/share/scrism/BUILD-INFO.txt'"
check_not "no static paragraph in the notice without --static-licenses" grep -q 'Linked into bin/scrcpy itself' "$P/licenses/THIRD-PARTY-NOTICES.txt"
check_not "--static-licenses folder that does not exist is an error" bundle --static-licenses "$T/nope" --out "$T/dist5"
rm "$T/static/STATIC-DEPENDENCIES.txt"
bundle --static-licenses "$T/static" --out "$T/dist6" >"$T/static6.log" 2>&1
check "warns when STATIC-DEPENDENCIES.txt is missing" grep -q 'STATIC-DEPENDENCIES.txt' "$T/static6.log"

echo "verify-bundle.sh"
"$repo/packaging/verify-bundle.sh" "$T/dist/Scrism-9.9.9-linux-x86_64.tar.gz" >"$T/verify.log" 2>&1
rc=$?
[ "$rc" = 0 ] && ok "accepts the package" || { bad "rejects a good package"; sed 's/^/        /' "$T/verify.log"; }
rm "$P/lib/libfake.so.1"
check_not "rejects a package with a missing library" "$repo/packaging/verify-bundle.sh" "$P"
cp "$T/fakelibs/libfake.so.1" "$P/lib/libfake.so.1"
echo tamper >>"$P/share/scrcpy/scrcpy-server"
check_not "rejects a changed file" "$repo/packaging/verify-bundle.sh" "$P" --no-run
tar -xzf "$T/dist/Scrism-9.9.9-linux-x86_64.tar.gz" -C "$T"   # restore

echo "launcher"
S="$T/with space/Scrism 9"
mkdir -p "$T/with space"
cp -a "$P" "$S"
out=$(env -u LD_LIBRARY_PATH "$S/Scrism" --version 2>&1)
[ "$out" = "Scrism 9.9.9 42" ] && ok "runs from a folder with a space, finds lib/ without any install" || bad "launcher run: $out"
ln -s "$S/Scrism" "$T/link-to-scrism"
out=$(env -u LD_LIBRARY_PATH "$T/link-to-scrism" --version 2>&1)
[ "$out" = "Scrism 9.9.9 42" ] && ok "works through a symlink" || bad "symlink run: $out"
out=$(env -u LD_LIBRARY_PATH "$S/Scrism" 2>&1)
[ "$out" = "GUI started" ] && ok "starts after a passing check" || bad "start: $out"

out=$(FAKE_CHECK_RC=1 "$S/Scrism" 2>&1); rc=$?
{ [ "$rc" = 1 ] && grep -q 'adb: not found' <<<"$out" && ! grep -q 'GUI started' <<<"$out"; } \
    && ok "a failed check stops the start and shows the report" || bad "failed check: rc=$rc out=$out"
out=$(SCRISM_SKIP_CHECK=1 FAKE_CHECK_RC=1 "$S/Scrism" 2>&1)
[ "$out" = "GUI started" ] && ok "SCRISM_SKIP_CHECK starts anyway" || bad "skip: $out"
out=$(FAKE_CHECK_RC=1 "$S/Scrism" --check 2>&1); rc=$?
[ "$rc" = 1 ] && ok "--check passes the exit code through" || bad "--check rc=$rc"

echo 99.0 >"$S/share/scrism/min-glibc"
out=$("$S/Scrism" 2>&1); rc=$?
{ [ "$rc" = 1 ] && grep -q 'System too old' <<<"$out"; } && ok "refuses a glibc that is too old, and says which" || bad "old glibc: rc=$rc $out"
echo 2.0 >"$S/share/scrism/min-glibc"

chmod -x "$S/bin/scrism"
out=$("$S/Scrism" 2>&1)
[ "$out" = "GUI started" ] && ok "repairs lost execute permission" || bad "chmod repair: $out"

f=$T/xdg/applications/scrism-portable.desktop
env -u SCRISM_NO_AUTO_SHORTCUT XDG_DATA_HOME="$T/xdg" SCRISM_SKIP_CHECK=1 "$S/Scrism" >/dev/null 2>&1
{ [ -f "$f" ] && grep -qF "Exec=\"$S/Scrism\"" "$f"; } && ok "a normal start writes the menu entry" || bad "auto shortcut missing"
rm -f "$f"
env -u SCRISM_NO_AUTO_SHORTCUT XDG_DATA_HOME="$T/xdg" "$S/Scrism" --version >/dev/null 2>&1
[ ! -e "$f" ] && ok "--version does not write a menu entry" || bad "--version wrote a menu entry"
env -u SCRISM_NO_AUTO_SHORTCUT XDG_DATA_HOME="$T/xdg" "$S/Scrism" --remove-shortcut >/dev/null 2>&1
env -u SCRISM_NO_AUTO_SHORTCUT XDG_DATA_HOME="$T/xdg" SCRISM_SKIP_CHECK=1 "$S/Scrism" >/dev/null 2>&1
[ ! -e "$f" ] && ok "after --remove-shortcut a start does not write it again" || bad "entry re-added after remove"
XDG_DATA_HOME="$T/xdg" "$S/Scrism" --create-shortcut >/dev/null 2>&1
{ [ -f "$f" ] && grep -qF "Exec=\"$S/Scrism\"" "$f"; } && ok "menu entry points at the current folder, quoted" || bad "shortcut content"
XDG_DATA_HOME="$T/xdg" "$S/Scrism" --remove-shortcut >/dev/null 2>&1
[ ! -e "$f" ] && ok "menu entry is removed again" || bad "shortcut not removed"
mkdir -p "$T"'/odd$dir'
cp -a "$P" "$T"'/odd$dir/Scrism'
check_not "refuses a menu entry for a folder name it cannot quote" env XDG_DATA_HOME="$T/xdg" "$T"'/odd$dir/Scrism/Scrism' --create-shortcut

if command -v patchelf >/dev/null; then
    echo "rpath"
    "$repo/packaging/bundle.sh" --build-dir "$T/build" --scrcpy-prefix "$T/scrcpy" --platform-tools "$T/pt" \
        --scrcpy-src "$T/scrcpy-src" --qt-plugins "$T/qt/plugins" --lib-path "$T/fakelibs" \
        --version 9.9.9 --out "$T/dist3" >/dev/null 2>&1
    mkdir -p "$T/r" && tar -xzf "$T/dist3/Scrism-9.9.9-linux-x86_64.tar.gz" -C "$T/r"
    out=$(env -u LD_LIBRARY_PATH "$T/r/Scrism-9.9.9-linux-x86_64/bin/scrism" --version 2>&1)
    [ "$out" = "Scrism 9.9.9 42" ] && ok "bin/scrism finds lib/ without the launcher (RPATH)" || bad "rpath run: $out"
else
    echo "  skip  RPATH test (patchelf not installed)"
fi

echo
[ "$fails" = 0 ] && echo "PASSED" || { echo "FAILED: $fails"; exit 1; }
