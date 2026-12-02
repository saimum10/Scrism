#!/bin/sh
# Scrism launcher. Lives in the root of the portable package, next to bin/, lib/ and plugins/.
#
#   ./Scrism [scrism options]        start Scrism
#   ./Scrism --check [--quiet]       check what Scrism needs, print it and exit
#   ./Scrism --create-shortcut       add a menu entry that points at this folder
#   ./Scrism --remove-shortcut       remove that menu entry (and stop re-adding it)
#   ./Scrism --help-launcher         this text
#
# The first start writes that menu entry by itself (and updates it after the folder was
# moved): GNOME and other desktops take the taskbar icon from it. Turn this off with
# SCRISM_NO_AUTO_SHORTCUT=1 or by running --remove-shortcut once.
#
# Everything is found relative to this file, so the folder can be moved or renamed.
# Environment: SCRISM_SKIP_CHECK=1 starts without the start-up check,
#              SCRISM_DATA_DIR=<folder> keeps data somewhere else.

set -u

self=$0
if resolved=$(readlink -f -- "$self" 2>/dev/null) && [ -n "$resolved" ]; then
    self=$resolved
fi
ROOT=$(cd "$(dirname -- "$self")" 2>/dev/null && pwd -P) || {
    echo "Scrism: cannot find its own folder." >&2
    exit 1
}
BIN=$ROOT/bin/scrism
DESKTOP_ID=scrism-portable
SHORTCUT_NAME=$DESKTOP_ID.desktop

# ---------------------------------------------------------------------------------------
# Messages. From a terminal they go to stderr. Without one (double click) a dialog is shown
# when the system has a tool for it, because nobody sees stderr then.

have() { command -v "$1" >/dev/null 2>&1; }

fail() {
    title=$1
    text=$2
    printf 'Scrism: %s\n%s\n' "$title" "$text" >&2
    if [ -t 2 ] && [ -z "${SCRISM_FORCE_DIALOG:-}" ]; then
        exit 1
    fi
    if [ -n "${DISPLAY:-}${WAYLAND_DISPLAY:-}" ]; then
        if have zenity; then
            zenity --error --no-markup --title="Scrism" --text="$title

$text" 2>/dev/null
        elif have kdialog; then
            kdialog --title "Scrism" --error "$title

$text" 2>/dev/null
        elif have xmessage; then
            xmessage -center "$title

$text" 2>/dev/null
        elif have notify-send; then
            notify-send -u critical "Scrism: $title" "$text" 2>/dev/null
        fi
    fi
    exit 1
}

# version_ge A B: success when dotted version A is at least B (2.41 >= 2.38).
version_ge() {
    awk -v a="$1" -v b="$2" 'BEGIN {
        n = split(a, x, "."); m = split(b, y, "."); k = (n > m) ? n : m
        for (i = 1; i <= k; i++) {
            p = x[i] + 0; q = y[i] + 0
            if (p > q) exit 0
            if (p < q) exit 1
        }
        exit 0
    }'
}

# ---------------------------------------------------------------------------------------
# Menu entry. The Desktop Entry format has no relative paths, so the entry is written with
# the folder this launcher is in right now; run --create-shortcut again after moving it.

create_shortcut() {
    case $ROOT in
        *[\"\`\$\\]*)
            echo "Scrism: the folder name contains a quote, backtick, \$ or backslash, which a" >&2
            echo "menu entry cannot hold. Move Scrism to another folder and try again." >&2
            return 1
            ;;
    esac
    dir=${XDG_DATA_HOME:-$HOME/.local/share}/applications
    mkdir -p "$dir" || return 1
    icon=$ROOT/share/scrism/scrism.png
    [ -f "$icon" ] || icon=scrism
    {
        echo "[Desktop Entry]"
        echo "Type=Application"
        echo "Version=1.0"
        echo "Name=Scrism"
        echo "GenericName=Android screen and camera mirroring"
        echo "Comment=Mirror an Android screen or camera to the desktop"
        echo "Exec=\"$ROOT/Scrism\""
        echo "TryExec=$ROOT/Scrism"
        echo "Icon=$icon"
        echo "Terminal=false"
        echo "Categories=Utility;"
        echo "Keywords=android;scrcpy;mirror;screen;camera;webcam;"
        echo "StartupWMClass=scrism"
    } >"$dir/$SHORTCUT_NAME" || return 1
    chmod 644 "$dir/$SHORTCUT_NAME"
    have update-desktop-database && update-desktop-database "$dir" 2>/dev/null
    rm -f "$ROOT/share/scrism/no-auto-shortcut" 2>/dev/null
    echo "Menu entry written: $dir/$SHORTCUT_NAME"
}

# Called on every normal start. Writes the menu entry when it is missing or points at another
# folder, unless the user turned that off. Never prints and never stops the start.
ensure_shortcut() {
    [ -n "${SCRISM_NO_AUTO_SHORTCUT:-}" ] && return 0
    [ -e "$ROOT/share/scrism/no-auto-shortcut" ] && return 0
    [ -n "${HOME:-}${XDG_DATA_HOME:-}" ] || return 0
    file=${XDG_DATA_HOME:-$HOME/.local/share}/applications/$SHORTCUT_NAME
    if [ -f "$file" ] && grep -qxF "Exec=\"$ROOT/Scrism\"" "$file" 2>/dev/null; then
        return 0
    fi
    create_shortcut >/dev/null 2>&1 || true
    return 0
}

remove_shortcut() {
    file=${XDG_DATA_HOME:-$HOME/.local/share}/applications/$SHORTCUT_NAME
    if [ -f "$file" ]; then
        rm -f "$file" && echo "Menu entry removed: $file"
    else
        echo "No menu entry at $file"
    fi
    # Remembered inside the folder, so the next start does not write the entry again.
    : >"$ROOT/share/scrism/no-auto-shortcut" 2>/dev/null || true
}

case ${1:-} in
    --create-shortcut) create_shortcut; exit $? ;;
    --remove-shortcut) remove_shortcut; exit $? ;;
    --help-launcher)
        sed -n '2,17p' "$ROOT/Scrism" | sed 's/^# \{0,1\}//'
        exit 0
        ;;
esac

# ---------------------------------------------------------------------------------------
# Can this machine run the package at all?

arch=$(uname -m 2>/dev/null)
if [ "$arch" != "x86_64" ]; then
    fail "Wrong processor type" "This package is built for x86_64 processors, this computer reports \"$arch\"."
fi

# Extracting with a tool that drops permission bits leaves the programs not executable.
if [ ! -x "$BIN" ]; then
    chmod u+x "$ROOT"/bin/* 2>/dev/null
fi
if [ ! -x "$BIN" ]; then
    fail "Scrism is not executable" "$BIN is missing or not executable.
Extract the package with: tar -xzf <file>.tar.gz
(a zip tool or a file manager can lose the execute permission)."
fi

min_glibc=
[ -r "$ROOT/share/scrism/min-glibc" ] && min_glibc=$(sed -n '1p' "$ROOT/share/scrism/min-glibc")
if [ -n "$min_glibc" ]; then
    have_glibc=$(getconf GNU_LIBC_VERSION 2>/dev/null | sed 's/^glibc //')
    if [ -z "$have_glibc" ]; then
        fail "Unsupported system" "This package needs glibc $min_glibc or newer. This system does not report a glibc version (musl, for example, is not supported)."
    fi
    if ! version_ge "$have_glibc" "$min_glibc"; then
        fail "System too old" "This package needs glibc $min_glibc or newer; this system has glibc $have_glibc.
Use a newer distribution (the package is built on Debian 13) or build Scrism from source."
    fi
fi

# ---------------------------------------------------------------------------------------
# Environment. The bundled libraries and Qt plugins come first, so nothing has to be
# installed. bin/qt.conf names the plugin folder as well; the variable is a second route
# that also reaches programs started from Scrism.

LD_LIBRARY_PATH=$ROOT/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}
QT_PLUGIN_PATH=$ROOT/plugins
# The window reports this as its application id, so the taskbar can match it with the
# menu entry written by --create-shortcut and show the Scrism icon.
SCRISM_DESKTOP_ID=$DESKTOP_ID
export LD_LIBRARY_PATH QT_PLUGIN_PATH SCRISM_DESKTOP_ID

# ---------------------------------------------------------------------------------------
# Start-up check. Options that do not open a window skip it (--check prints it itself).

check=1
[ -n "${SCRISM_SKIP_CHECK:-}" ] && check=
for a in "$@"; do
    case $a in
        --check|--version|-v|--help|-h|--help-all) check= ;;
    esac
done

if [ -n "$check" ]; then
    data_dir=
    prev=
    for a in "$@"; do
        [ "$prev" = "--data-dir" ] && data_dir=$a
        case $a in --data-dir=*) data_dir=${a#--data-dir=} ;; esac
        prev=$a
    done
    if [ -n "$data_dir" ]; then
        out=$("$BIN" --check --quiet --data-dir "$data_dir" 2>&1)
    else
        out=$("$BIN" --check --quiet 2>&1)
    fi
    rc=$?
    case $rc in
        0) ;;
        1) fail "Scrism cannot start" "$out" ;;
        *) fail "Scrism could not be started" "$out

(exit code $rc) A missing or too old system library is the usual cause; the message above names it." ;;
    esac
fi

# A normal start (one that opens the window) makes sure the menu entry exists.
window=1
for a in "$@"; do
    case $a in
        --check|--version|-v|--help|-h|--help-all) window= ;;
    esac
done
[ -n "$window" ] && ensure_shortcut

exec "$BIN" "$@"
