#!/bin/bash
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
STAGE="${1:?Usage: stage-chat-runtime.sh STAGING_DIRECTORY}"
BUNDLE="${N900_CA_BUNDLE:-}"
if [ -z "$BUNDLE" ]; then
  for candidate in /opt/homebrew/etc/ca-certificates/cert.pem \
      /usr/local/etc/ca-certificates/cert.pem /etc/ssl/certs/ca-certificates.crt /etc/ssl/cert.pem; do
    if [ -s "$candidate" ]; then
      BUNDLE="$candidate"
      break
    fi
  done
fi
if [ ! -s "$BUNDLE" ]; then
  echo 'Set N900_CA_BUNDLE to a current PEM CA bundle.' >&2
  exit 1
fi
mkdir -p "$STAGE/tls"
install -m 644 "$BUNDLE" "$STAGE/certs.pem"

extract() {
  tar -xOf "$ROOT/vendor/$1" data.tar.gz | tar -xzOf - "$2"
}
extract openssl_1.1.0h-4_armel.deb ./usr/bin/openssl > "$STAGE/tls/openssl"
extract libssl1.1_1.1.0h-4_armel.deb ./usr/lib/libcrypto.so.1.1 > "$STAGE/tls/libcrypto.so.1.1"
extract libssl1.1_1.1.0h-4_armel.deb ./usr/lib/libssl.so.1.1 > "$STAGE/tls/libssl.so.1.1"
install -m 644 "$ROOT/vendor/openssl-copyright" "$STAGE/openssl-copyright"
