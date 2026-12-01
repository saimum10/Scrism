#!/usr/bin/env bash
# Starts the packaged Scrism for real, without a display (Qt's "offscreen" platform), and checks
# that it comes up, stays up, writes its log and ends cleanly when asked to. A missing library or
# plugin that --check does not notice shows up here.
#
#   packaging/smoke-test.sh <Scrism-X-linux-x86_64.tar.gz | extracted folder> [--seconds N]
#
# Exit code 0: passed. Needs no phone, no X server and no Wayland.
set -uo pipefail

target=${1:-}
seconds=5
if [ "${2:-}" = "--seconds" ]; then seconds=${3:-5}; fi
[ -n "$target" ] || { sed -n '2,/^[^#]/{/^#/p}' "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//'; exit 2; }

work=$(mktemp -d)
pid=
cleanup() {
    [ -n "$pid" ] && kill -KILL "$pid" 2>/dev/null
    rm -rf "$work"
}
trap cleanup EXIT

fails=0
ok()  { echo "  ok    $*"; }
bad() { echo "  FAIL  $*"; fails=$((fails + 1)); }

if [ -d "$target" ]; then
    root=$(cd "$target" && pwd)
else
    [ -f "$target" ] || { echo "not found: $target" >&2; exit 2; }
    tar -xzf "$target" -C "$work" || { echo "cannot extract $target" >&2; exit 2; }
    root=$(find "$work" -mindepth 1 -maxdepth 1 -type d | head -n1)
fi
[ -x "$root/Scrism" ] || { echo "no launcher in $root" >&2; exit 2; }

data=$work/data
log=$work/run.log
echo "Starting $root/Scrism (offscreen, $seconds s)"

# --check wants a graphical session variable; the offscreen platform never opens a connection.
env DISPLAY="${DISPLAY:-:0}" QT_QPA_PLATFORM=offscreen SCRISM_DATA_DIR="$data" \
    "$root/Scrism" >"$log" 2>&1 &
pid=$!

sleep "$seconds"
if kill -0 "$pid" 2>/dev/null; then
    ok "still running after $seconds s"
else
    wait "$pid"; rc=$?
    bad "ended by itself with exit code $rc"
    sed 's/^/        /' "$log"
    pid=
    echo; echo "FAILED: $fails problem(s)"; exit 1
fi

kill -TERM "$pid" 2>/dev/null
for _ in $(seq 1 100); do
    kill -0 "$pid" 2>/dev/null || break
    sleep 0.1
done
if kill -0 "$pid" 2>/dev/null; then
    bad "did not end within 10 s of SIGTERM"
else
    wait "$pid"; rc=$?
    if [ "$rc" = 0 ]; then ok "ended cleanly on SIGTERM"; else bad "SIGTERM ended it with exit code $rc"; fi
fi
pid=

if compgen -G "$data/logs/*" >/dev/null; then ok "wrote a log into the data folder"; else bad "no log in $data/logs"; fi
if [ -d "$root/data" ]; then bad "wrote data/ into the package although SCRISM_DATA_DIR was set"; else ok "kept the package folder clean"; fi

if grep -qiE 'could not load|cannot open shared object|no Qt platform plugin|symbol lookup error' "$log"; then
    bad "the output mentions a missing library or plugin"
    sed 's/^/        /' "$log"
else
    ok "no loader or plugin errors in the output"
fi

echo
if [ "$fails" = 0 ]; then echo "PASSED"; else echo "FAILED: $fails problem(s)"; exit 1; fi
