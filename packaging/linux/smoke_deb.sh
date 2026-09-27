#!/bin/bash
# Smoke test of KaiwaLens's .deb (spec 026 T107), on a clean Ubuntu of a
# supported release, as root (a CI container):
#
#   packaging/linux/smoke_deb.sh <kaiwalens_<ver>_amd64.deb>
#
# 1. apt installs the package, and its Depends alone bring in everything
#    the program loads: nothing may be "not found" before any test tool is
#    installed on top.
# 2. It starts on a plain X server with software GL and a private session
#    bus, in a throwaway home; it writes only under the XDG folders and
#    leaves the package's files as dpkg installed them.
# 3. A second start with --quit ends it (the command channel), exit 0.
# 4. apt removes it and leaves the learner's folders alone.
set -u
deb="$(readlink -f "$1")"
fail() { echo "::error title=.deb smoke::$*"; echo "FAIL: $*"; exit 1; }

export DEBIAN_FRONTEND=noninteractive
# Minimal container images tell dpkg to skip /usr/share/doc and the like;
# a learner's system installs everything, and dpkg --verify below should
# see what they would.
rm -f /etc/dpkg/dpkg.cfg.d/excludes
apt-get update -y > /dev/null
apt-get install -y --no-install-recommends "$deb" || fail "apt could not install the package"
[ -x /usr/bin/kaiwalens ] || fail "no /usr/bin/kaiwalens"
missing="$(ldd /usr/bin/kaiwalens | grep 'not found')"
[ -z "$missing" ] || fail "libraries the package's Depends did not bring: $missing"
[ -f /usr/share/applications/org.kaiwalens.KaiwaLens.desktop ] || fail "no desktop entry"
ls /usr/share/icons/hicolor/*/apps/org.kaiwalens.KaiwaLens.png > /dev/null 2>&1 || fail "no icons"
[ -f /usr/share/kaiwalens/models/ppocr/rec.onnx ] || fail "no OCR models in /usr/share/kaiwalens"
[ -s /etc/ssl/certs/ca-certificates.crt ] || fail "no system trust store: HTTPS (updates, dictionaries) cannot work"
echo "installed; Depends: $(dpkg-query -W -f='${Depends}' kaiwalens)"

# The test tools, only now.
apt-get install -y --no-install-recommends xvfb xauth dbus libgl1-mesa-dri libglx-mesa0 > /dev/null ||
  fail "could not install the test tools"

home="$(mktemp -d)"
export HOME="$home" XDG_CONFIG_HOME= XDG_DATA_HOME= XDG_STATE_HOME= XDG_CACHE_HOME= XDG_RUNTIME_DIR="$home/run"
mkdir -m 0700 "$XDG_RUNTIME_DIR"
export LIBGL_ALWAYS_SOFTWARE=1

# One X server and one bus for both starts, so the second finds the first.
dbus-run-session -- xvfb-run -a -s "-screen 0 1920x1080x24" bash -c '
  kaiwalens > "$HOME/stdout.log" 2>&1 &
  pid=$!
  log="$HOME/.local/state/KaiwaLens/log.txt"
  for _ in $(seq 1 60); do
    sleep 1
    kill -0 "$pid" 2>/dev/null || { cat "$HOME/stdout.log"; echo "exited during start-up"; exit 11; }
    [ -s "$log" ] && grep -q "Tray: " "$log" && break  # logged after Instance::listen
  done
  sleep 3
  kill -0 "$pid" 2>/dev/null || { cat "$HOME/stdout.log"; echo "exited during start-up"; exit 11; }
  kaiwalens --quit || { echo "--quit failed ($?)"; kill "$pid"; exit 12; }
  for _ in $(seq 1 20); do kill -0 "$pid" 2>/dev/null || break; sleep 1; done
  kill -0 "$pid" 2>/dev/null && { kill -KILL "$pid"; echo "still running 20 s after --quit"; exit 13; }
  wait "$pid"
  exit $?
'
code=$?
log="$home/.local/state/KaiwaLens/log.txt"
if [ -s "$log" ]; then
  echo "--- $log"
  cat "$log"
fi
case "$code" in
  0) ;;
  11) fail "exited during start-up" ;;
  12) fail "the second start's --quit failed" ;;
  13) fail "still running 20 s after --quit" ;;
  *) fail "exit code $code after --quit" ;;
esac
[ -s "$log" ] || fail "no log at $log (the state folder)"
[ -f "$home/.config/KaiwaLens/config.yml" ] || fail "no settings at ~/.config/KaiwaLens/config.yml"
grep -q "error setting certificate" "$log" && fail "HTTPS could not use the system's trust store (see the log)"
[ ! -e "$PWD/log.txt" ] || fail "a log.txt was written into the folder it was started from"
changed="$(dpkg --verify kaiwalens)"
[ -z "$changed" ] || fail "the program changed the package's own files: $changed"
[ ! -e "$home/.local/share/applications/org.kaiwalens.KaiwaLens.desktop" ] ||
  fail "the package's copy wrote its own desktop entry too (that is the AppImage's job)"

apt-get remove -y kaiwalens > /dev/null || fail "apt could not remove the package"
[ ! -e /usr/bin/kaiwalens ] || fail "/usr/bin/kaiwalens is still there after removal"
[ -f "$home/.config/KaiwaLens/config.yml" ] || fail "removing the package took the learner's settings"
rm -rf "$home"
echo "PASS: the .deb installed with its own Depends, started, kept its files in the XDG folders, quit on --quit and removed cleanly"
