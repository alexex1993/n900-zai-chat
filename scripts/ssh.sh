#!/bin/bash
set -euo pipefail
source "$(dirname "$0")/common.sh"
exec ssh "${SSH_OPTIONS[@]}" -o BatchMode=yes "$SDK_HOST" "$@"
