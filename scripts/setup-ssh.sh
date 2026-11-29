#!/bin/bash
set -euo pipefail
case "${1:-}" in
  sdk)
    source "$(dirname "$0")/common.sh"
    key="$SDK_KEY"
    host="$SDK_HOST"
    options=("${SDK_CONNECTION_OPTIONS[@]}")
    ;;
  device)
    source "$(dirname "$0")/device-common.sh"
    key="$DEVICE_KEY"
    host="$DEVICE_LOGIN"
    options=("${DEVICE_CONNECTION_OPTIONS[@]}")
    ;;
  *) echo "Usage: $0 sdk|device" >&2; exit 2 ;;
esac

if [ ! -f "$key" ]; then
  ssh-keygen -q -t rsa -b 2048 -N '' -C "n900-zai-chat-$1" -f "$key"
fi
ssh-copy-id -i "$key.pub" "${options[@]}" "$host"
ssh "${options[@]}" -o BatchMode=yes -o IdentitiesOnly=yes -i "$key" "$host" hostname
