#!/usr/bin/env bash
# Writes the GitHub release notes (Markdown, to standard output): the CHANGELOG.md section of the
# version, then download, checksum, requirement and component information read from the package.
#
#   packaging/release/release-notes.sh <release version> [--archive <tar.gz>] [--repo <owner/name>] \
#                                      [--changelog <file>] [--allow-missing]
#
# <release version> is the tag without "v": 0.10.0, or 0.10.0-rc1 for a pre-release (its notes
# come from the 0.10.0 section). Stops with an error when CHANGELOG.md has no section for it,
# unless --allow-missing is given: the notes then say that there is no changelog entry.
set -euo pipefail

here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
repo=$(cd "$here/../.." && pwd)

die() { echo "release-notes.sh: $*" >&2; exit 1; }

release=${1:-}
[ -n "$release" ] || die "usage: release-notes.sh <release version> [--archive <tar.gz>] [--repo <owner/name>] [--changelog <file>]"
shift
archive=
github_repo=
changelog=$repo/CHANGELOG.md
allow_missing=0
while [ $# -gt 0 ]; do
    case $1 in
        --archive) archive=$2; shift 2 ;;
        --repo) github_repo=$2; shift 2 ;;
        --changelog) changelog=$2; shift 2 ;;
        --allow-missing) allow_missing=1; shift ;;
        *) die "unknown option: $1" ;;
    esac
done

base=${release%%-*}
[[ $base =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || die "\"$release\" is not a version (expected X.Y.Z or X.Y.Z-rc1)"
[ -f "$changelog" ] || die "$changelog not found"

# --- the changelog section: from "## <base> ..." to the next "## " -------------------------------
have_section=1
section=$(awk -v v="$base" '
    /^## / {
        if (on) exit
        split($0, parts, " ")
        if (parts[2] == v) { on = 1; next }
    }
    on { print }
    END { if (!on) exit 3 }
' "$changelog") || have_section=0
if [ "$have_section" = 0 ]; then
    [ "$allow_missing" = 1 ] || die "$changelog has no \"## $base - ...\" section; add one before releasing"
    title=
    section="There is no changelog entry for this version."
else
    title=$(sed -n "s/^## $base *\(- *\)\{0,1\}//p" "$changelog" | head -n1)
    # Trim blank lines at both ends.
    section=$(printf '%s\n' "$section" | sed -e '/./,$!d' | sed -e ':a' -e '/^[[:space:]]*$/{$d;N;ba' -e '}')
    [ -n "$section" ] || die "the $base section of $changelog is empty"
fi

echo "# Scrism $release${title:+ - $title}"
echo
case $release in *-*) echo "> Pre-release: for testing."; echo ;; esac
printf '%s\n' "$section"
echo

# --- download -------------------------------------------------------------------------------------
if [ -n "$archive" ]; then
    [ -f "$archive" ] || die "archive not found: $archive"
    name=$(basename "$archive")
    sum=$(sha256sum "$archive" | cut -d' ' -f1)
    size=$(du -h "$archive" | cut -f1)
    folder=${name%.tar.gz}
    echo "## Download"
    echo
    echo "| File | Size | SHA-256 |"
    echo "| --- | --- | --- |"
    echo "| \`$name\` | $size | \`$sum\` |"
    echo
    echo "Extract and run, nothing to install:"
    echo
    echo '```sh'
    echo "tar -xzf $name"
    echo "cd $folder"
    echo "./Scrism"
    echo '```'
    echo
    echo "\`./Scrism --check\` prints what is present and what is missing without opening a window. Use \`tar\` to extract (a zip tool can drop the execute permission; the launcher repairs it). Settings, logs and screenshots are kept in the \`data/\` folder inside the extracted folder."
    echo
    echo "Check the download: \`sha256sum -c $name.sha256\` (the file is attached), or compare with the table above."
    echo

    # --- what is inside, from the package itself -------------------------------------------------------
    info=$(tar -xzOf "$archive" "$folder/share/scrism/BUILD-INFO.txt" 2>/dev/null || true)
    min_glibc=$(sed -n 's/^min glibc: //p' <<<"$info" | head -n1)
    echo "## Requirements"
    echo
    echo "* Linux on x86_64 with glibc ${min_glibc:-2.41} or newer (built on Debian 13; Debian 13 and newer distributions)."
    echo "* A graphical session (X11 or Wayland) and a working OpenGL driver."
    echo "* An Android phone with USB debugging, or Wireless debugging (Android 11 and newer). Camera mirroring needs Android 12 or newer."
    echo "* Virtual Webcam only: the \`v4l2loopback\` kernel module (the page shows how to install it). Without it, screen and camera mirroring work as before."
    echo
    echo "## What is inside"
    echo
    if [ -n "$info" ]; then
        # BUILD-INFO.txt lines are "key: value"; the first line is the product and version.
        sed '1d;/^min glibc:/d' <<<"$info" | sed 's/^\([^:]*\): \(.*\)$/* \1: \2/'
    fi
    echo "* Qt 6 and the other libraries are in \`lib/\`, the licenses of everything in \`licenses/\`."
    echo
fi

# --- license of Scrism itself ------------------------------------------------------------------
if [ ! -f "$repo/LICENSE" ]; then
    echo "Scrism's own license has not been chosen yet; the third-party licenses are in the package (\`licenses/\`)."
    echo
fi
if [ -n "$github_repo" ]; then
    echo "Full list of changes: https://github.com/$github_repo/blob/v$base/CHANGELOG.md"
fi
