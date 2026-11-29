#!/bin/bash
set -euo pipefail
source "$(dirname "$0")/common.sh"
"$ROOT/scripts/ssh.sh" "bash -s -- '$SDK_PROJECT'" <<'GUEST'
set -eu
if [ "$(/scratchbox/login sb-conf current)" != FREMANTLE_X86 ]; then
  /scratchbox/login sb-conf select FREMANTLE_X86
fi
binary="$1/package-i386/opt/mobile-chat/mobile-chat"
test -x "/scratchbox/users/maemo$binary" || {
  echo 'Build the SDK package with ./scripts/build-chat.sh FREMANTLE_X86 first.' >&2
  exit 1
}
if ! DISPLAY=:0 xdpyinfo >/dev/null 2>&1; then
  echo 'Log in to the SDK desktop before starting a preview.' >&2
  exit 1
fi
if ! DISPLAY=:2 xdpyinfo >/dev/null 2>&1; then
  DISPLAY=:0 nohup Xephyr :2 -screen 800x480x16 -dpi 96 -ac -nolisten tcp \
    >/tmp/n900-zai-chat-xephyr.log 2>&1 </dev/null &
  for attempt in $(seq 1 30); do
    if DISPLAY=:2 xdpyinfo >/dev/null 2>&1; then break; fi
    sleep 1
  done
  DISPLAY=:2 xdpyinfo >/dev/null
fi
export DISPLAY=:2
if ! pgrep -u "$(id -u)" -x hildon-desktop >/dev/null; then
  /scratchbox/login af-sb-init.sh start >/tmp/n900-zai-chat-hildon.log 2>&1 </dev/null
fi
for attempt in $(seq 1 30); do
  if xprop -root _NET_SUPPORTING_WM_CHECK | grep -q 'window id'; then break; fi
  sleep 1
done
xprop -root _NET_SUPPORTING_WM_CHECK | grep -q 'window id'
if ! pgrep -u "$(id -u)" -f "^$binary( |$)" >/dev/null; then
  nohup /scratchbox/login run-standalone.sh "$binary" \
    >/tmp/n900-zai-chat-preview.log 2>&1 </dev/null &
fi
echo 'Zai Chat is opening in the 800x480 Xephyr window.'
GUEST
