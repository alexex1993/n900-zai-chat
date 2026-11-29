#!/bin/bash
set -euo pipefail
source "$(dirname "$0")/common.sh"
PACKAGE="$ROOT/dist/mobile-chat_${APP_VERSION}_armel.deb"
if [ ! -s "$PACKAGE" ]; then
  echo 'Build the ARMEL package first with ./scripts/build-chat.sh.' >&2
  exit 1
fi
"$ROOT/scripts/device-ssh.sh" 'set -eu
  package=$(mktemp /home/.mobile-chat.XXXXXXXX)
  trap '\''rm -f "$package"'\'' EXIT
  cat > "$package"
  dpkg -i "$package"' < "$PACKAGE"
