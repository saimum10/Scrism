#!/usr/bin/env bash
# Clones the pinned scrcpy source (third_party/versions.env) and checks that the tag still
# points at the pinned commit. scrcpy is built as it is: no patch is applied to it.
#
#   third_party/fetch-scrcpy.sh <destination folder>
set -euo pipefail

here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
# SCRISM_VERSIONS_ENV points at another pin file (the tests use it).
# shellcheck source=third_party/versions.env
. "${SCRISM_VERSIONS_ENV:-$here/versions.env}"

dest=${1:-}
[ -n "$dest" ] || { echo "usage: $0 <destination folder>" >&2; exit 2; }
command -v git >/dev/null || { echo "fetch-scrcpy.sh: git not found" >&2; exit 1; }

if [ -e "$dest" ]; then
    echo "fetch-scrcpy.sh: $dest already exists; remove it first" >&2
    exit 1
fi

git -c advice.detachedHead=false clone --quiet --depth 1 --branch "$SCRCPY_TAG" "$SCRCPY_REPO" "$dest"
got=$(git -C "$dest" rev-parse HEAD)
if [ "$got" != "$SCRCPY_COMMIT" ]; then
    echo "fetch-scrcpy.sh: tag $SCRCPY_TAG points at $got, but $SCRCPY_COMMIT is pinned." >&2
    echo "The tag was moved or the pin is wrong. Nothing was built." >&2
    rm -rf "$dest"
    exit 1
fi
echo "scrcpy $SCRCPY_TAG ($got) is in $dest"
