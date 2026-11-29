#!/bin/bash
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
export LC_ALL=C LANG=C
mkdir -p "$ROOT/.local" "$ROOT/dist"

APP_VERSION="$(cat "$ROOT/app/VERSION")"
SDK_HOST="maemo@${MAEMO_SDK_HOST:-127.0.0.1}"
SDK_KEY="${MAEMO_SDK_SSH_KEY:-$ROOT/.local/id_rsa}"
SDK_PROJECTS=/home/maemo/projects/n900-zai-chat
SDK_PROJECT="$SDK_PROJECTS/mobile-chat"
SDK_STAGE_ROOT="/scratchbox/users/maemo$SDK_PROJECTS"
SDK_CONNECTION_OPTIONS=(-p "${MAEMO_SDK_PORT:-2222}" -o HostKeyAlgorithms=+ssh-rsa
  -o PubkeyAcceptedAlgorithms=+ssh-rsa
  -o KexAlgorithms=+diffie-hellman-group14-sha1
  -o "UserKnownHostsFile=$ROOT/.local/sdk_known_hosts"
  -o StrictHostKeyChecking=accept-new -o ConnectTimeout=15)
SSH_OPTIONS=("${SDK_CONNECTION_OPTIONS[@]}" -i "$SDK_KEY" -o IdentitiesOnly=yes)
