#!/usr/bin/env bash
# Version management. The one place the version lives is project(Scrism VERSION x.y.z) in
# CMakeLists.txt; the program, the package name and the release all follow it.
#
#   packaging/release/version.sh get                 print the version, e.g. 0.10.0
#   packaging/release/version.sh set X.Y.Z           change it in CMakeLists.txt
#   packaging/release/version.sh parse-tag vX.Y.Z    check the form of the tag; print the release
#                                                    version (tag without "v"). Used by the release
#                                                    workflow: the version you type is the version.
#   packaging/release/version.sh check-tag vX.Y.Z    like parse-tag, and stop unless the version
#                                                    is the one in CMakeLists.txt
#   packaging/release/version.sh prerelease vX.Y.Z   print true or false
#
# A tag is vX.Y.Z, or vX.Y.Z-<suffix> (v1.0.0-rc1, v1.0.0-beta.2, ...), which is a pre-release.
set -euo pipefail

here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
repo=$(cd "$here/../.." && pwd)
cmake_file=${SCRISM_CMAKE_FILE:-$repo/CMakeLists.txt}

die() { echo "version.sh: $*" >&2; exit 1; }

current() {
    local v
    v=$(sed -n 's/^project(Scrism VERSION \([0-9][0-9]*\.[0-9][0-9]*\.[0-9][0-9]*\)[ )].*/\1/p' "$cmake_file" | head -n1)
    [ -n "$v" ] || die "cannot read project(Scrism VERSION x.y.z) from $cmake_file"
    echo "$v"
}

tag_re='^v([0-9]+\.[0-9]+\.[0-9]+)(-[0-9A-Za-z][0-9A-Za-z.]*)?$'

parse_tag() { # parse_tag <tag>: sets tag_base and tag_suffix
    [[ ${1:-} =~ $tag_re ]] || die "\"${1:-}\" is not a release tag (expected vX.Y.Z or vX.Y.Z-rc1)"
    tag_base=${BASH_REMATCH[1]}
    tag_suffix=${BASH_REMATCH[2]}
}

case ${1:-} in
    get)
        current
        ;;
    set)
        new=${2:-}
        [[ $new =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || die "usage: version.sh set X.Y.Z"
        old=$(current)
        tmp=$(mktemp)
        trap 'rm -f "$tmp"' EXIT
        sed "s/^project(Scrism VERSION $old\([ )]\)/project(Scrism VERSION $new\1/" "$cmake_file" >"$tmp"
        [ "$(SCRISM_CMAKE_FILE=$tmp "${BASH_SOURCE[0]}" get)" = "$new" ] || die "the edit did not take effect"
        cat "$tmp" >"$cmake_file"
        echo "version.sh: $old -> $new in $cmake_file"
        echo "Next: add a \"## $new - <title>\" section to CHANGELOG.md, commit, then: git tag v$new && git push origin v$new"
        ;;
    parse-tag)
        parse_tag "${2:-}"
        echo "${2#v}"
        ;;
    check-tag)
        parse_tag "${2:-}"
        have=$(current)
        [ "$tag_base" = "$have" ] || die "tag ${2} is for $tag_base, but CMakeLists.txt says $have. Run: version.sh set $tag_base (and commit), or use the tag v$have"
        echo "${2#v}"
        ;;
    prerelease)
        parse_tag "${2:-}"
        if [ -n "$tag_suffix" ]; then echo true; else echo false; fi
        ;;
    -h|--help|"")
        sed -n '2,/^[^#]/{/^#/p}' "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//'
        ;;
    *)
        die "unknown command: $1 (try --help)"
        ;;
esac
