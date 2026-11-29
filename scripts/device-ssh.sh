#!/bin/bash
set -euo pipefail
source "$(dirname "$0")/device-common.sh"
exec ssh "${DEVICE_SSH_OPTIONS[@]}" -o BatchMode=yes "$DEVICE_LOGIN" "$@"
