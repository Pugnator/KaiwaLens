#!/bin/bash
# Smoke test of an AppImage (spec 026 T044): does the package start on a
# plain X server, put itself in the desktop's menus, keep its files where
# they belong, and quit cleanly when the session ends?
#
#   packaging/linux/smoke_appimage.sh <file.AppImage> <App name> <desktop id>
#
# Run it under xvfb-run with software GL (LIBGL_ALWAYS_SOFTWARE=1). The
# package runs with --appimage-extract-and-run - a container has no FUSE -
# in a throwaway home, so the learner's-first-start path is what is tested.
set -u
image="$1"
app="$2"
id="$3"

home="$(mktemp -d)"
trap 'rm -rf "$home"' EXIT
export HOME="$home" XDG_CONFIG_HOME= XDG_DATA_HOME= XDG_STATE_HOME= XDG_CACHE_HOME=
fail() { echo "::error title=AppImage smoke ($app)::$*"; echo "FAIL: $*"; exit 1; }

"$image" --appimage-extract-and-run > "$home/stdout.log" 2>&1 &
pid=$!
# Starting under software GL builds the font atlas on the CPU: seconds.
for _ in $(seq 1 30); do
  sleep 1
  kill -0 "$pid" 2>/dev/null || { cat "$home/stdout.log"; fail "exited during start-up"; }
  [ -s "$home/.local/state/$app/log.txt" ] && grep -q "Desktop entry" "$home/.local/state/$app/log.txt" && break
done
sleep 3
kill -0 "$pid" 2>/dev/null || { cat "$home/stdout.log"; fail "exited during start-up"; }

log="$home/.local/state/$app/log.txt"
[ -s "$log" ] || fail "no log at $log (the state folder)"
entry="$home/.local/share/applications/$id.desktop"
[ -f "$entry" ] || fail "no desktop entry at $entry"
grep -q '^Exec="' "$entry" || fail "the desktop entry has no quoted Exec"
ls "$home/.local/share/icons/hicolor/"*/apps/"$id.png" > /dev/null 2>&1 || fail "no icons installed"
[ -f "$home/.config/$app/config.yml" ] || fail "no settings at ~/.config/$app/config.yml"

# The session ends: SIGTERM, as at logout, to the application itself - the
# AppImage runtime starts it as a child and waits for it. The application
# closes as its window's X does, exits 0, and the runtime passes that on.
app_pid="$(pgrep -P "$pid" | head -1)"
[ -n "$app_pid" ] || fail "cannot find the application's process under the runtime ($pid)"
kill -TERM "$app_pid"
for _ in $(seq 1 20); do
  kill -0 "$pid" 2>/dev/null || break
  sleep 1
done
if kill -0 "$pid" 2>/dev/null; then
  kill -KILL "$app_pid" "$pid"
  fail "still running 20 s after SIGTERM"
fi
wait "$pid"
code=$?
grep -q "Quit requested by the system" "$log" || fail "SIGTERM was not seen as a quit"

echo "--- $log"
cat "$log"
[ "$code" -eq 0 ] || fail "exit code $code after SIGTERM"
echo "PASS: $app started, integrated into the desktop, kept its files in the XDG folders and quit cleanly"
