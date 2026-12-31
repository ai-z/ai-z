#!/bin/sh
# SPDX-License-Identifier: MIT
set -eu

# A private Broadway socket lets GTK realize and draw the window on a headless
# builder. Keep real user settings and custom dashboards out of this test.
work=$(mktemp -d)
export XDG_CONFIG_HOME="$work/config" XDG_RUNTIME_DIR="$work" XDG_DATA_HOME="$work/data"
export GDK_BACKEND=broadway BROADWAY_DISPLAY=:7 GSK_RENDERER=cairo GTK_A11Y=none G_DEBUG=fatal-warnings
"$2" -u "$work/broadway.sock" "$BROADWAY_DISPLAY" >"$work/log" 2>&1 &
server=$!
cleanup() {
  kill "$server" 2>/dev/null || :
  wait "$server" 2>/dev/null || :
  rm -rf "$work"
}
trap cleanup EXIT
tries=0
while [ ! -S "$work/broadway.sock" ]; do
  tries=$((tries + 1))
  if [ "$tries" -ge 100 ] || ! kill -0 "$server" 2>/dev/null; then
    cat "$work/log" >&2
    exit 1
  fi
  sleep 0.05
done
"$1" --ui-smoke
test ! -e "$XDG_CONFIG_HOME/ai-z/gui-appearance"
test ! -e "$XDG_CONFIG_HOME/ai-z/gui-servers.json"
test ! -e "$XDG_CONFIG_HOME/ai-z/config.ini"
