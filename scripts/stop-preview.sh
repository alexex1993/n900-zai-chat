#!/bin/bash
set -euo pipefail
source "$(dirname "$0")/common.sh"
"$ROOT/scripts/ssh.sh" "bash -s -- '$SDK_PROJECT'" <<'GUEST'
set -eu
pkill -u "$(id -u)" -f "^$1/package-i386/opt/mobile-chat/mobile-chat( |$)" || true
/scratchbox/login af-sb-init.sh stop
pkill -u "$(id -u)" -f '^Xephyr :2 ' || true
GUEST
