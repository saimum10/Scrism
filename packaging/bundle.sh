#!/usr/bin/env bash
# Builds the portable package (Scrism-<version>-linux-x86_64.tar.gz) from a finished build.
#
#   packaging/bundle.sh --build-dir build/release \
#       --scrcpy-prefix <dir with bin/scrcpy and share/scrcpy/scrcpy-server> \
#       --platform-tools <dir with adb> \
#       [--scrcpy-src <scrcpy source dir, for LICENSE and NOTICE>] \
#       [--static-licenses <dir from third_party/build-scrcpy.sh>] \
#       [--qt-plugins <dir>] [--lib-path <dir>[:<dir>...]] \
#       [--version X.Y.Z] [--out dist] [--build-info "text"]... \
#       [--strict-licenses] [--no-rpath]
#
#   packaging/bundle.sh --build-dir build/release --use-system-tools
#       takes scrcpy and adb from PATH (Debian: apt install scrcpy adb). For a package to try
#       on your own machine; a release is built from the pinned sources instead.
#
# Layout of the package (see docs/PACKAGING.md):
#   Scrism  bin/  lib/  plugins/  share/  licenses/            (data/ appears on first run)

set -euo pipefail

here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
repo=$(cd "$here/.." && pwd)

build_dir=
scrcpy_prefix=
platform_tools=
scrcpy_src=
static_licenses=
build_info=()
qt_plugins=
extra_lib_path=
version=
out_dir=$repo/dist
strict=0
use_rpath=1
use_system=0

die() { echo "bundle.sh: $*" >&2; exit 1; }
warn() { echo "bundle.sh: warning: $*" >&2; }
note() { echo "bundle.sh: $*"; }

while [ $# -gt 0 ]; do
    case $1 in
        --build-dir) build_dir=$2; shift 2 ;;
        --scrcpy-prefix) scrcpy_prefix=$2; shift 2 ;;
        --platform-tools) platform_tools=$2; shift 2 ;;
        --scrcpy-src) scrcpy_src=$2; shift 2 ;;
        --static-licenses) static_licenses=$2; shift 2 ;;
        --build-info) build_info+=("$2"); shift 2 ;;
        --qt-plugins) qt_plugins=$2; shift 2 ;;
        --lib-path) extra_lib_path=$2; shift 2 ;;
        --version) version=$2; shift 2 ;;
        --out) out_dir=$2; shift 2 ;;
        --strict-licenses) strict=1; shift ;;
        --no-rpath) use_rpath=0; shift ;;
        --use-system-tools) use_system=1; shift ;;
        -h|--help) sed -n '2,18p' "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//'; exit 0 ;;
        *) die "unknown option: $1" ;;
    esac
done

if [ -n "$extra_lib_path" ]; then
    # ldd prints the library path the way it was found, so relative entries would be lost.
    abs_parts=()
    IFS=: read -ra parts <<<"$extra_lib_path"
    for d in "${parts[@]}"; do
        [ -d "$d" ] || die "--lib-path folder does not exist: $d"
        abs_parts+=("$(cd "$d" && pwd -P)")
    done
    extra_lib_path=$(IFS=:; echo "${abs_parts[*]}")
fi

[ -n "$build_dir" ] || die "--build-dir is required"
scrism_bin=$build_dir/portable/bin/scrism
[ -x "$scrism_bin" ] || die "$scrism_bin not found; build first: cmake --build --preset release"

for tool in ldd objdump sha256sum tar gzip find; do
    command -v "$tool" >/dev/null || die "needed tool not found: $tool"
done
if [ "$use_rpath" = 1 ]; then
    command -v patchelf >/dev/null || die "patchelf not found (apt install patchelf), or pass --no-rpath"
fi

# --- version -------------------------------------------------------------------------------
if [ -z "$version" ]; then
    version=$(sed -n 's/^project(Scrism VERSION \([0-9][0-9.]*\).*/\1/p' "$repo/CMakeLists.txt" | head -n1)
fi
[ -n "$version" ] || die "cannot read the version; pass --version"
name=Scrism-$version-linux-x86_64

# --- where scrcpy and adb come from -------------------------------------------------------
scrcpy_bin=
scrcpy_server=
adb_bin=
if [ "$use_system" = 1 ]; then
    scrcpy_bin=$(command -v scrcpy || true)
    adb_bin=$(command -v adb || true)
    for s in /usr/share/scrcpy/scrcpy-server /usr/local/share/scrcpy/scrcpy-server; do
        [ -f "$s" ] && scrcpy_server=$s && break
    done
else
    [ -n "$scrcpy_prefix" ] || die "--scrcpy-prefix is required (or --use-system-tools)"
    [ -n "$platform_tools" ] || die "--platform-tools is required (or --use-system-tools)"
    scrcpy_bin=$scrcpy_prefix/bin/scrcpy
    scrcpy_server=$scrcpy_prefix/share/scrcpy/scrcpy-server
    adb_bin=$platform_tools/adb
fi
[ -x "$scrcpy_bin" ] || die "scrcpy program not found: ${scrcpy_bin:-<none>}"
[ -f "$scrcpy_server" ] || die "scrcpy-server file not found: ${scrcpy_server:-<none>}"
[ -x "$adb_bin" ] || die "adb program not found: ${adb_bin:-<none>}"

# --- Qt plugins -----------------------------------------------------------------------------
if [ -z "$qt_plugins" ]; then
    for q in qmake6 qmake-qt6 qmake; do
        if command -v "$q" >/dev/null; then
            qt_plugins=$("$q" -query QT_INSTALL_PLUGINS 2>/dev/null || true)
            [ -d "$qt_plugins" ] && break
            qt_plugins=
        fi
    done
fi
if [ -z "$qt_plugins" ]; then
    for d in /usr/lib/x86_64-linux-gnu/qt6/plugins /usr/lib64/qt6/plugins /usr/lib/qt6/plugins; do
        [ -d "$d" ] && qt_plugins=$d && break
    done
fi
[ -d "$qt_plugins" ] || die "Qt plugin folder not found; pass --qt-plugins"
[ -d "$qt_plugins/platforms" ] || die "$qt_plugins/platforms does not exist"

# --- lay out the package ------------------------------------------------------------------
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
root=$work/$name
mkdir -p "$root"/{bin,lib,plugins,share/scrcpy,share/scrism,licenses/third-party}

install -m 755 "$scrism_bin" "$root/bin/scrism"
install -m 755 "$scrcpy_bin" "$root/bin/scrcpy"
install -m 755 "$adb_bin" "$root/bin/adb"
install -m 644 "$scrcpy_server" "$root/share/scrcpy/scrcpy-server"
install -m 755 "$here/Scrism.sh" "$root/Scrism"
install -m 644 "$here/qt.conf" "$root/bin/qt.conf"
icon=$repo/resources/desktop/icons/hicolor/256x256/apps/scrism.png
[ -f "$icon" ] && install -m 644 "$icon" "$root/share/scrism/scrism.png"

# Qt plugins: only what a desktop session needs. Whole folders for the small ones; the
# platform folder is filtered so that unrelated platforms (eglfs, linuxfb, ...) stay out.
copy_dir() { # copy_dir <relative folder> [name glob]
    local rel=$1 glob=${2:-*}
    [ -d "$qt_plugins/$rel" ] || { note "Qt plugin folder not present, skipped: $rel"; return 0; }
    mkdir -p "$root/plugins/$rel"
    find "$qt_plugins/$rel" -maxdepth 1 -type f -name "$glob" -exec cp -L {} "$root/plugins/$rel/" \;
}
for p in libqxcb.so libqwayland-generic.so libqwayland-egl.so libqoffscreen.so; do
    [ -f "$qt_plugins/platforms/$p" ] && { mkdir -p "$root/plugins/platforms"; cp -L "$qt_plugins/platforms/$p" "$root/plugins/platforms/"; }
done
compgen -G "$root/plugins/platforms/libq*.so" >/dev/null || die "no usable Qt platform plugin was copied"
for d in imageformats iconengines xcbglintegrations platforminputcontexts \
         wayland-decoration-client wayland-graphics-integration-client wayland-shell-integration; do
    copy_dir "$d"
done

# --- exclude list ----------------------------------------------------------------------------
excludes=()
while IFS= read -r line; do
    line=${line%%#*}; line=${line//[[:space:]]/}
    [ -n "$line" ] && excludes+=("$line")
done <"$here/excludelist.txt"

is_excluded() { # is_excluded <file name>
    local f=$1 pat
    for pat in "${excludes[@]}"; do
        # shellcheck disable=SC2254
        case $f in $pat) return 0 ;; esac
    done
    return 1
}

is_elf() { [ "$(head -c4 "$1" 2>/dev/null | od -An -c | tr -d ' ')" = '177ELF' ]; }

# --- collect shared libraries --------------------------------------------------------------
# ldd lists every library a program needs, including indirect ones, so one pass over the
# programs and plugins is enough.
libsearch=$(dirname "$(dirname "$qt_plugins")")/lib
ld_path=${extra_lib_path:+$extra_lib_path:}$libsearch
[ -d "$(dirname "$scrcpy_bin")/../lib" ] && ld_path=$ld_path:$(cd "$(dirname "$scrcpy_bin")/../lib" && pwd)

declare -A origin=()   # file name -> real path it was copied from
missing=0
collect_from() {
    local file=$1 line lib path
    while IFS= read -r line; do
        case $line in
            *"not found"*)
                lib=$(echo "$line" | awk '{print $1}')
                if is_excluded "$lib"; then continue; fi
                warn "$(basename "$file") needs $lib, which was not found"
                missing=1
                ;;
            *"=>"*)
                lib=$(echo "$line" | awk '{print $1}')
                path=$(echo "$line" | sed -n 's/.*=> \([^ ][^ ]*\) (.*/\1/p')
                is_excluded "$lib" && continue
                if [ -z "$path" ] || [ ! -e "$path" ]; then
                    warn "$(basename "$file") needs $lib, but ldd gave no usable path (\"$path\")"
                    missing=1
                    continue
                fi
                [ -n "${origin[$lib]:-}" ] && continue
                origin[$lib]=$(readlink -f "$path")
                ;;
        esac
    done < <(LD_LIBRARY_PATH=$ld_path ldd "$file" 2>/dev/null || true)
}

while IFS= read -r f; do
    is_elf "$f" && collect_from "$f"
done < <(find "$root/bin" "$root/plugins" -type f ! -name qt.conf)
[ "$missing" = 0 ] || die "libraries are missing; set --lib-path or install the development packages"

for lib in "${!origin[@]}"; do
    cp -L "${origin[$lib]}" "$root/lib/$lib"
    chmod 644 "$root/lib/$lib"
done
note "bundled ${#origin[@]} shared libraries"
[ ${#origin[@]} -gt 0 ] || warn "no shared libraries were found to bundle; a real package always has Qt libraries in lib/"

# --- RPATH: programs find lib/ even when they are started without the launcher -----------------
if [ "$use_rpath" = 1 ]; then
    patchelf --set-rpath '$ORIGIN/../lib' "$root/bin/scrism" "$root/bin/scrcpy"
    # adb is usually a static program; patchelf has nothing to set there.
    is_elf "$root/bin/adb" && patchelf --set-rpath '$ORIGIN/../lib' "$root/bin/adb" 2>/dev/null || true
    while IFS= read -r f; do
        is_elf "$f" && patchelf --set-rpath '$ORIGIN:$ORIGIN/..' "$f"
    done < <(find "$root/lib" -maxdepth 1 -type f -name '*.so*')
    # Plugins sit in plugins/<kind>/; lib/ is two folders up.
    while IFS= read -r f; do
        is_elf "$f" && patchelf --set-rpath '$ORIGIN/../../lib' "$f"
    done < <(find "$root/plugins" -type f -name '*.so')
else
    warn "RPATH not set (--no-rpath): the programs depend on the Scrism launcher for lib/"
fi

# --- oldest glibc the package runs on (the launcher compares it with the system) -----------
min_glibc=$(
    find "$root/bin" "$root/lib" "$root/plugins" -type f | while IFS= read -r f; do
        is_elf "$f" && objdump -T "$f" 2>/dev/null
    done | grep -o 'GLIBC_[0-9][0-9.]*' | sed 's/GLIBC_//' | sort -t. -k1,1n -k2,2n -k3,3n -u | tail -n1
)
[ -n "$min_glibc" ] && echo "$min_glibc" >"$root/share/scrism/min-glibc"
note "needs glibc ${min_glibc:-unknown} or newer"

# --- licenses --------------------------------------------------------------------------------
lic=$root/licenses
license_problems=()

for t in Apache-2.0 LGPL-3 LGPL-2.1 GPL-3; do
    if [ -f "/usr/share/common-licenses/$t" ]; then
        mkdir -p "$lic/texts"; cp -L "/usr/share/common-licenses/$t" "$lic/texts/$t.txt"
    else
        license_problems+=("license text $t not found on this system")
    fi
done

# scrcpy (Apache-2.0): LICENSE and NOTICE stay unchanged.
mkdir -p "$lic/scrcpy" "$lic/adb"
if [ -n "$scrcpy_src" ]; then
    for f in LICENSE NOTICE; do
        [ -f "$scrcpy_src/$f" ] && cp -L "$scrcpy_src/$f" "$lic/scrcpy/$f"
    done
fi
[ -f "$lic/scrcpy/LICENSE" ] || license_problems+=("scrcpy LICENSE (pass --scrcpy-src)")
# What was linked into the scrcpy program (FFmpeg, SDL, dav1d, libusb): their license files and
# the list of sources, from third_party/build-scrcpy.sh. Without it the notice below describes
# the scrcpy program as one that links nothing statically.
if [ -n "$static_licenses" ]; then
    [ -d "$static_licenses" ] || die "--static-licenses folder does not exist: $static_licenses"
    mkdir -p "$lic/scrcpy-static"
    cp -rL "$static_licenses"/. "$lic/scrcpy-static/"
    [ -f "$lic/scrcpy-static/STATIC-DEPENDENCIES.txt" ] || \
        license_problems+=("STATIC-DEPENDENCIES.txt is not in --static-licenses $static_licenses")
fi
# adb: Google ships NOTICE.txt and source.properties in platform-tools.
if [ -n "$platform_tools" ]; then
    for f in NOTICE.txt source.properties; do
        [ -f "$platform_tools/$f" ] && cp -L "$platform_tools/$f" "$lic/adb/$f"
    done
fi

# Libraries and programs that came from Debian packages: copy each package's copyright file.
declare -A seen_pkg=()
pkg_lines=()
record_package() { # record_package <real path>
    command -v dpkg >/dev/null || return 1
    local pkg ver doc
    pkg=$(dpkg -S "$1" 2>/dev/null | head -n1 | cut -d: -f1) || return 1
    [ -n "$pkg" ] || return 1
    [ -n "${seen_pkg[$pkg]:-}" ] && return 0
    seen_pkg[$pkg]=1
    ver=$(dpkg-query -W -f='${Version}' "$pkg" 2>/dev/null || true)
    pkg_lines+=("$pkg $ver")
    doc=/usr/share/doc/$pkg/copyright
    if [ -f "$doc" ]; then
        cp -L "$doc" "$lic/third-party/$pkg.copyright"
    else
        license_problems+=("no copyright file for Debian package $pkg")
    fi
    return 0
}
for lib in "${!origin[@]}"; do record_package "${origin[$lib]}" || true; done
[ "$use_system" = 1 ] && { record_package "$(readlink -f "$scrcpy_bin")" || true; record_package "$(readlink -f "$adb_bin")" || true; }
# The Qt plugins come from Qt's packages as well.
while IFS= read -r f; do record_package "$(readlink -f "$f")" || true; done < <(find "$qt_plugins/platforms" -maxdepth 1 -name 'libqxcb.so' 2>/dev/null)
[ -f "$lic/adb/NOTICE.txt" ] || compgen -G "$lic/third-party/adb*.copyright" >/dev/null || \
    license_problems+=("adb NOTICE (platform-tools NOTICE.txt, or the Debian adb copyright)")
compgen -G "$lic/third-party/*qt6*.copyright" >/dev/null || compgen -G "$lic/third-party/libqt6*.copyright" >/dev/null || \
    license_problems+=("Qt copyright information (no Debian Qt package recorded)")

if [ -f "$repo/LICENSE" ]; then
    cp -L "$repo/LICENSE" "$lic/SCRISM-LICENSE.txt"
    scrism_license_line="Scrism itself: see SCRISM-LICENSE.txt."
else
    scrism_license_line="Scrism itself: the license has not been chosen yet (no LICENSE file in the source)."
fi

static_paragraph=
if [ -f "$lic/scrcpy-static/STATIC-DEPENDENCIES.txt" ]; then
    static_paragraph='
  Linked into bin/scrcpy itself, not shared libraries: FFmpeg (LGPL-2.1+), libusb (LGPL-2.1+),
  SDL (zlib) and dav1d (BSD-2-Clause). Their license files, the source addresses with SHA-256 and
  how to replace them are in licenses/scrcpy-static/ (start with STATIC-DEPENDENCIES.txt).
'
fi

scrcpy_version=$("$scrcpy_bin" --version 2>/dev/null | sed -n '1p' || true)
adb_version=$("$adb_bin" version 2>/dev/null | sed -n '1p' || true)
{
    cat <<TXT
Scrism $version - third-party components
=========================================

$scrism_license_line

Scrism starts the programs below and loads the libraries below. It does not contain a
modified copy of any of them. The libraries are shared libraries in lib/ and plugins/, so
each can be replaced by another build of the same version family.

Programs
  scrcpy   ${scrcpy_version:-unknown version}
           Apache-2.0, Copyright Genymobile / Romain Vimont.
           https://github.com/Genymobile/scrcpy   (licenses/scrcpy/LICENSE, NOTICE)
  adb      ${adb_version:-unknown version}
           Android Debug Bridge from the Android SDK Platform-Tools, Apache-2.0.
           https://developer.android.com/tools/releases/platform-tools   (licenses/adb/)

Libraries
  Qt 6 (Core, Gui, Widgets, Svg, Network and the plugins in plugins/): LGPL-3.0,
  https://www.qt.io/ - texts in licenses/texts/LGPL-3.txt and GPL-3.txt.
  The other libraries in lib/ (FFmpeg, SDL, libusb, ICU, X11/xcb, ...) each keep their own
  license; the copyright file of the package they came from is in licenses/third-party/.
  The LGPL libraries in lib/ are used as shared libraries and are not modified; their source is
  available from the project sites above and from the Debian archive for the versions below.
${static_paragraph}
Not included, taken from the system: the C library, the graphics stack, fontconfig,
the v4l2loopback kernel module (GPL, loaded by the system, never shipped here).

Debian packages the bundled libraries came from
TXT
    if [ ${#pkg_lines[@]} -gt 0 ]; then
        printf '  %s\n' "${pkg_lines[@]}" | sort
    else
        echo "  (not built on a Debian system: no package list)"
    fi
} >"$lic/THIRD-PARTY-NOTICES.txt"

if [ ${#license_problems[@]} -gt 0 ]; then
    for p in "${license_problems[@]}"; do warn "license file missing: $p"; done
    [ "$strict" = 1 ] && die "license bundle incomplete (--strict-licenses)"
fi

# --- manifest, then the archive -----------------------------------------------------------------
{
    echo "Scrism $version"
    echo "scrcpy: ${scrcpy_version:-unknown}"
    echo "adb: ${adb_version:-unknown}"
    echo "min glibc: ${min_glibc:-unknown}"
    [ ${#build_info[@]} -eq 0 ] || printf '%s\n' "${build_info[@]}"
} >"$root/share/scrism/BUILD-INFO.txt"

( cd "$root" && find . -type f ! -name MANIFEST.sha256 | LC_ALL=C sort | xargs -d '\n' sha256sum ) \
    >"$work/MANIFEST.sha256"
mv "$work/MANIFEST.sha256" "$root/share/scrism/MANIFEST.sha256"

mkdir -p "$out_dir"
archive=$out_dir/$name.tar.gz
epoch=${SOURCE_DATE_EPOCH:-$(date +%s)}
( cd "$work" && tar --sort=name --owner=0 --group=0 --numeric-owner --mtime="@$epoch" \
      -cf - "$name" ) | gzip -9n >"$archive"
( cd "$out_dir" && sha256sum "$name.tar.gz" >"$name.tar.gz.sha256" )

note "created $archive ($(du -h "$archive" | cut -f1))"
note "checksum $out_dir/$name.tar.gz.sha256"
