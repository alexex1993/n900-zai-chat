#!/bin/bash
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
export LC_ALL=C LANG=C
mkdir -p "$ROOT/.local"
N900_ADDRESS="${N900_HOST:?Set N900_HOST to the N900 IP address.}"
DEVICE_KEY="${N900_DEVICE_SSH_KEY:-$ROOT/.local/n900_id_rsa}"
DEVICE_CONNECTION_OPTIONS=(-p 22 -o HostKeyAlgorithms=+ssh-rsa
  -o PubkeyAcceptedAlgorithms=+ssh-rsa
  -o KexAlgorithms=+diffie-hellman-group14-sha1
  -o "UserKnownHostsFile=$ROOT/.local/n900_known_hosts"
  -o StrictHostKeyChecking=accept-new -o ConnectTimeout=10
  -o ServerAliveInterval=15 -o ServerAliveCountMax=2)
DEVICE_SSH_OPTIONS=("${DEVICE_CONNECTION_OPTIONS[@]}"
  -i "$DEVICE_KEY" -o IdentitiesOnly=yes)
DEVICE_LOGIN="root@$N900_ADDRESS"
