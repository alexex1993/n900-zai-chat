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
mkdir -p "$STAGE/zai-chat"
for file in VERSION build.sh chat.cpp chat.h main.cpp postinst.sh protocol.cpp protocol.h \
    tests.cpp tests.pro zai-chat-app-manager.png zai-chat.desktop zai-chat.png zai-chat.pro; do
  cp "$ROOT/app/$file" "$STAGE/zai-chat/"
done
"$ROOT/scripts/stage-chat-runtime.sh" "$STAGE/zai-chat/runtime"
base64 < "$STAGE/zai-chat/zai-chat-app-manager.png" | sed 's/^/ /' \
  > "$STAGE/zai-chat/runtime/zai-chat-app-manager.b64"

tar --format ustar -C "$STAGE" -cf - zai-chat | \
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

PACKAGE="zai-chat_${APP_VERSION}_${ARCH}.deb"
"$ROOT/scripts/ssh.sh" "cat '$SDK_STAGE_ROOT/zai-chat/$PACKAGE'" > "$STAGE/$PACKAGE"
mv "$STAGE/$PACKAGE" "$ROOT/dist/$PACKAGE"
echo "Built: $ROOT/dist/$PACKAGE"
