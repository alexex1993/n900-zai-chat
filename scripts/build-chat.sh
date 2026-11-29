#!/bin/bash
set -euo pipefail
source "$(dirname "$0")/common.sh"
TARGET="${1:-FREMANTLE_ARMEL}"
case "$TARGET" in
  FREMANTLE_ARMEL) ARCH=armel ;;
  FREMANTLE_X86) ARCH=i386 ;;
  *) echo "Usage: $0 [FREMANTLE_ARMEL|FREMANTLE_X86]" >&2; exit 2 ;;
esac

STAGE="$(mktemp -d "$ROOT/.local/chat-build.XXXXXXXX")"
trap 'rm -rf "$STAGE"' EXIT
mkdir -p "$STAGE/mobile-chat"
for file in VERSION build.sh chat.cpp chat.h icon.png main.cpp mobile-chat.desktop \
    mobile-chat.pro protocol.cpp protocol.h tests.cpp tests.pro; do
  cp "$ROOT/app/$file" "$STAGE/mobile-chat/"
done
"$ROOT/scripts/stage-chat-runtime.sh" "$STAGE/mobile-chat/runtime"

tar --format ustar -C "$STAGE" -cf - mobile-chat | \
  "$ROOT/scripts/ssh.sh" "mkdir -p '$SDK_STAGE_ROOT' && tar -m -C '$SDK_STAGE_ROOT' -xf -"
"$ROOT/scripts/ssh.sh" "bash -s -- '$TARGET' '$SDK_PROJECT'" <<'GUEST'
set -eu
target=$1
if [ "$(/scratchbox/login sb-conf current)" != "$target" ]; then
  /scratchbox/login sb-conf select "$target" || {
    echo 'Cannot select the build target. Stop the SDK UI before switching targets.' >&2
    exit 1
  }
fi
[ "$(/scratchbox/login sb-conf current)" = "$target" ]
/scratchbox/login -d "$2" ./build.sh
GUEST

PACKAGE="mobile-chat_${APP_VERSION}_${ARCH}.deb"
"$ROOT/scripts/ssh.sh" "cat '$SDK_STAGE_ROOT/mobile-chat/$PACKAGE'" > "$STAGE/$PACKAGE"
mv "$STAGE/$PACKAGE" "$ROOT/dist/$PACKAGE"
echo "Built: $ROOT/dist/$PACKAGE"
