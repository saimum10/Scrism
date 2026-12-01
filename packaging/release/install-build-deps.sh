#!/usr/bin/env bash
# Installs the packages the release build needs on Debian 13 (trixie), for the CI container.
#
#   packaging/release/install-build-deps.sh [--scrism] [--scrcpy] [--package]
#
# --scrism   Qt 6 and the tools to build and test Scrism (default when no group is named)
# --scrcpy   what scrcpy's release recipe needs (third_party/build-scrcpy.sh)
# --package  what packaging/bundle.sh needs besides the build
#
# A package in a REQUIRED list that cannot be installed stops the script. The OPTIONAL lists
# are audio and input back ends that SDL uses when present; a name that does not exist on this
# Debian release is skipped with a note, and SDL is built without that back end.
set -euo pipefail

die() { echo "install-build-deps.sh: $*" >&2; exit 1; }

groups=()
while [ $# -gt 0 ]; do
    case $1 in
        --scrism|--scrcpy|--package) groups+=("${1#--}"); shift ;;
        -h|--help) sed -n '2,/^[^#]/{/^#/p}' "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//'; exit 0 ;;
        *) die "unknown option: $1" ;;
    esac
done
[ ${#groups[@]} -gt 0 ] || groups=(scrism)

[ "$(id -u)" = 0 ] && sudo= || sudo=sudo
export DEBIAN_FRONTEND=noninteractive

required=(ca-certificates git)
optional=()

for g in "${groups[@]}"; do
    case $g in
        scrism)
            required+=(build-essential cmake ninja-build pkg-config
                       qt6-base-dev qt6-svg-dev libgl-dev libxkbcommon-dev
                       qt6-qpa-plugins qt6-wayland libqt6svg6 libxcb-cursor0
                       fonts-dejavu-core shellcheck)
            ;;
        scrcpy)
            # scrcpy's release workflow (build-linux-x86_64) installs this list; names are the
            # Debian ones. SDL, FFmpeg, dav1d and libusb themselves are built from source.
            required+=(meson ninja-build nasm cmake pkg-config build-essential wget unzip xz-utils
                       libdigest-sha-perl autoconf automake libtool python3
                       libv4l-dev libdrm-dev libva-dev libudev-dev
                       libx11-dev libxext-dev libxrandr-dev libxcursor-dev libxfixes-dev libxi-dev
                       libxss-dev libxtst-dev libxkbcommon-dev libwayland-dev wayland-protocols
                       libdecor-0-dev libgbm-dev libgl-dev libegl-dev libgles-dev libdbus-1-dev)
            optional+=(libasound2-dev libpulse-dev libaudio-dev libfribidi-dev libjack-jackd2-dev
                       libsndio-dev libibus-1.0-dev libthai-dev libpipewire-0.3-dev liburing-dev)
            ;;
        package)
            required+=(patchelf binutils file libc-bin tar gzip)
            ;;
    esac
done

# Remove duplicates, keep the order.
dedupe() { awk '!seen[$0]++'; }
mapfile -t required < <(printf '%s\n' "${required[@]}" | dedupe)
mapfile -t optional < <(printf '%s\n' "${optional[@]+"${optional[@]}"}" | dedupe | sed '/^$/d')

$sudo apt-get update -qq
echo "install-build-deps.sh: installing ${#required[@]} required packages"
$sudo apt-get install -y -qq --no-install-recommends "${required[@]}"

if [ ${#optional[@]} -gt 0 ]; then
    present=()
    for p in "${optional[@]}"; do
        if apt-cache show "$p" >/dev/null 2>&1; then
            present+=("$p")
        else
            echo "install-build-deps.sh: note: optional package $p does not exist here, skipped"
        fi
    done
    if [ ${#present[@]} -gt 0 ]; then
        $sudo apt-get install -y -qq --no-install-recommends "${present[@]}"
    fi
fi
echo "install-build-deps.sh: done"
