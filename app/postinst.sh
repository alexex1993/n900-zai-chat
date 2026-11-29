#!/bin/sh
set -eu
[ "${1:-}" = configure ] || exit 0

desktop=/usr/share/applications/hildon/zai-chat.desktop

# Let GTK notice the updated icon theme before Hildon rebuilds the menu.
touch /usr/share/icons/hicolor
sleep 6
temporary=$(mktemp /usr/share/applications/hildon/.zai-chat-refresh.XXXXXX)
trap 'rm -f "$temporary"' EXIT
cp "$desktop" "$temporary"
chmod 644 "$temporary"
mv "$temporary" "$desktop"
