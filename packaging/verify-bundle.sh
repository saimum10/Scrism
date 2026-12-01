#!/usr/bin/env bash
# Checks a finished package: layout, checksums, libraries, the programs inside, licenses,
# and that it still works after being moved to a folder with a space in its name.
#
#   packaging/verify-bundle.sh <Scrism-X-linux-x86_64.tar.gz | extracted folder> [--no-run]
#
# --no-run skips starting scrcpy, adb and scrism (for machines that cannot run them).
# Exit code 0: everything passed. Run it in a clean container (debian:trixie-slim) to prove
# the package needs nothing that is not in it.

set -uo pipefail

here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
target=${1:-}
run=1
[ "${2:-}" = "--no-run" ] && run=0
[ -n "$target" ] || { sed -n '2,10p' "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//'; exit 2; }

fails=0
pass() { echo "  ok    $*"; }
bad()  { echo "  FAIL  $*"; fails=$((fails + 1)); }
info() { echo "  note  $*"; }

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

if [ -d "$target" ]; then
    root=$(cd "$target" && pwd)
else
    [ -f "$target" ] || { echo "not found: $target" >&2; exit 2; }
    if [ -f "$target.sha256" ]; then
        if ( cd "$(dirname "$target")" && sha256sum -c "$(basename "$target").sha256" >/dev/null 2>&1 ); then
            pass "archive checksum"
        else
            bad "archive checksum does not match $(basename "$target").sha256"
        fi
    fi
    tar -xzf "$target" -C "$work" || { echo "cannot extract $target" >&2; exit 2; }
    root=$(find "$work" -mindepth 1 -maxdepth 1 -type d | head -n1)
fi
echo "Verifying $root"

# --- layout ---------------------------------------------------------------------------------
echo "Layout"
for f in Scrism bin/scrism bin/scrcpy bin/adb; do
    [ -x "$root/$f" ] && pass "$f is executable" || bad "$f missing or not executable"
done
for f in bin/qt.conf share/scrcpy/scrcpy-server share/scrism/MANIFEST.sha256 share/scrism/BUILD-INFO.txt \
         licenses/THIRD-PARTY-NOTICES.txt; do
    [ -f "$root/$f" ] && pass "$f" || bad "$f missing"
done
compgen -G "$root/plugins/platforms/libq*.so" >/dev/null && pass "Qt platform plugin" || bad "no Qt platform plugin in plugins/platforms"
[ -d "$root/lib" ] && pass "lib/" || bad "lib/ missing"
[ -d "$root/data" ] && bad "data/ must not be shipped (it is created on first run)" || pass "no data/ folder shipped"

# --- licenses -------------------------------------------------------------------------------
echo "Licenses"
[ -f "$root/licenses/scrcpy/LICENSE" ] || compgen -G "$root/licenses/third-party/scrcpy*.copyright" >/dev/null \
    && pass "scrcpy license" || bad "no scrcpy license in licenses/"
[ -f "$root/licenses/adb/NOTICE.txt" ] || compgen -G "$root/licenses/third-party/adb*.copyright" >/dev/null \
    && pass "adb notice" || bad "no adb notice in licenses/"
[ -f "$root/licenses/texts/LGPL-3.txt" ] && pass "LGPL-3 text" || bad "licenses/texts/LGPL-3.txt missing"
[ -f "$root/licenses/texts/Apache-2.0.txt" ] && pass "Apache-2.0 text" || bad "licenses/texts/Apache-2.0.txt missing"

# --- checksums ------------------------------------------------------------------------------
echo "Checksums"
if ( cd "$root" && sha256sum -c share/scrism/MANIFEST.sha256 --quiet 2>/dev/null ); then
    pass "every file matches MANIFEST.sha256"
else
    bad "files differ from MANIFEST.sha256"
fi

# --- libraries ------------------------------------------------------------------------------
echo "Libraries"
excludes=()
while IFS= read -r line; do
    line=${line%%#*}; line=${line//[[:space:]]/}
    [ -n "$line" ] && excludes+=("$line")
done <"$here/excludelist.txt"
is_system_lib() {
    local pat
    for pat in "${excludes[@]}"; do
        # shellcheck disable=SC2254
        case $1 in $pat) return 0 ;; esac
    done
    return 1
}
is_elf() { [ "$(head -c4 "$1" 2>/dev/null | od -An -c | tr -d ' ')" = '177ELF' ]; }

unresolved=0
system_missing=()
while IFS= read -r f; do
    is_elf "$f" || continue
    while IFS= read -r line; do
        lib=$(echo "$line" | awk '{print $1}')
        if is_system_lib "$lib"; then
            system_missing+=("$lib")
        else
            bad "$(basename "$f") needs $lib, which is neither in the package nor a system library"
            unresolved=1
        fi
    done < <(LD_LIBRARY_PATH=$root/lib ldd "$f" 2>/dev/null | grep 'not found')
done < <(find "$root/bin" "$root/lib" "$root/plugins" -type f)
[ "$unresolved" = 0 ] && pass "every library is in the package or is a system library"
if [ ${#system_missing[@]} -gt 0 ]; then
    info "not installed on this machine (expected on the target system): $(printf '%s\n' "${system_missing[@]}" | sort -u | tr '\n' ' ')"
fi

# --- run it ---------------------------------------------------------------------------------
if [ "$run" = 1 ]; then
    echo "Programs"
    export LD_LIBRARY_PATH=$root/lib
    "$root/bin/scrcpy" --version >/dev/null 2>&1 && pass "bin/scrcpy --version" || bad "bin/scrcpy --version failed"
    "$root/bin/adb" version >/dev/null 2>&1 && pass "bin/adb version" || bad "bin/adb version failed"
    unset LD_LIBRARY_PATH

    echo "Start-up check, from a folder with a space in its name"
    moved=$work/"moved folder"
    mkdir -p "$moved"
    cp -a "$root" "$moved/Scrism"
    data=$work/data
    # DISPLAY only has to be set: --check looks at the variable, it does not open a window.
    out=$(env -u WAYLAND_DISPLAY DISPLAY=:0 SCRISM_DATA_DIR="$data" "$moved/Scrism/Scrism" --check 2>&1)
    rc=$?
    if [ "$rc" = 0 ]; then
        pass "Scrism --check passes after the move"
    else
        bad "Scrism --check exited with $rc"
        echo "$out" | sed 's/^/        /'
    fi
    [ -d "$moved/Scrism/data" ] && bad "the check wrote data/ into the package folder although SCRISM_DATA_DIR was set" || pass "data went to SCRISM_DATA_DIR"
fi

echo
if [ "$fails" = 0 ]; then
    echo "PASSED"
else
    echo "FAILED: $fails problem(s)"
    exit 1
fi
