#!/bin/bash
# Installs a snap of FlameRobin and checks that it starts and finds its files.
# Usage: utils/test-snap.sh flamerobin_<version>_amd64.snap
# Needs sudo, snapd, Xvfb and xdotool. Meant for CI: it replaces an installed
# flamerobin snap.
set -euo pipefail

snap_file=$(realpath "$1")
log=$(mktemp)
pids=()
cleanup() {
  [ ${#pids[@]} -eq 0 ] || kill "${pids[@]}" 2>/dev/null || true
}
trap cleanup EXIT

sudo snap install --dangerous "$snap_file"
snap connections flamerobin

echo "Checking the data files"
snap run --shell flamerobin -c \
  'test -f /usr/share/flamerobin/html-templates/DATABASE.html &&
   test -f /usr/share/flamerobin/docs/fr_whatsnew.html'

# With a database list there is no message box for first time users.
user_home="$HOME/snap/flamerobin/common/smoke-test"
mkdir -p "$user_home"
echo '<?xml version="1.0" encoding="UTF-8"?><root></root>' \
  > "$user_home/fr_databases.conf"

export DISPLAY=:99
Xvfb "$DISPLAY" -screen 0 1280x1024x24 -ac >/dev/null 2>&1 &
pids+=($!)
for _ in $(seq 100); do
  xdotool getdisplaygeometry >/dev/null 2>&1 && break
  sleep 0.1
done

echo "Starting FlameRobin"
snap run flamerobin -uh "$user_home" >"$log" 2>&1 &
app=$!
pids+=("$app")
for _ in $(seq 120); do
  if xdotool search --onlyvisible --name FlameRobin >/dev/null 2>&1; then
    echo "OK: the main window is open"
    exit 0
  fi
  if ! kill -0 "$app" 2>/dev/null; then
    echo "FAILED: FlameRobin ended"
    cat "$log"
    exit 1
  fi
  sleep 1
done
echo "FAILED: no main window after 2 minutes"
cat "$log"
exit 1
