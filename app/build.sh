#!/bin/sh
set -eu
arch=$(dpkg --print-architecture)
version=$(cat VERSION)
qmake zai-chat.pro
make clean
make -j2

package="package-$arch"
mkdir -p "$package/DEBIAN" "$package/opt/zai-chat" \
  "$package/usr/share/applications/hildon" \
  "$package/usr/share/icons/hicolor/48x48/apps" "$package/usr/share/icons/hicolor/64x64/apps"
install -m 755 zai-chat "$package/opt/zai-chat/"
install -m 644 zai-chat.png "$package/opt/zai-chat/"
install -m 644 zai-chat.png "$package/usr/share/icons/hicolor/64x64/apps/zai-chat.png"
install -m 644 zai-chat-app-manager.png "$package/usr/share/icons/hicolor/48x48/apps/zai-chat.png"
install -m 644 zai-chat.desktop "$package/usr/share/applications/hildon/"
install -m 644 runtime/certs.pem "$package/opt/zai-chat/"

mkdir -p "$package/opt/zai-chat/tls" "$package/usr/share/doc/zai-chat"
install -m 644 runtime/tls/libcrypto.so.1.1 runtime/tls/libssl.so.1.1 "$package/opt/zai-chat/tls/"
install -m 644 runtime/openssl-copyright "$package/usr/share/doc/zai-chat/"
if [ "$arch" = armel ]; then
  install -m 755 runtime/tls/openssl "$package/opt/zai-chat/tls/"
else
  install -m 755 runtime/tls/openssl "$package/opt/zai-chat/tls/openssl-arm"
  cat > "$package/opt/zai-chat/tls/openssl" <<'WRAPPER'
#!/bin/sh
set -eu
directory=$(dirname "$0")
# The SDK's ARM emulator can miscompute accelerated RSA operations.
export OPENSSL_armcap=0
exec /scratchbox/devkits/qemu/bin/qemu-arm-sb -L /targets/FREMANTLE_ARMEL \
  "$directory/openssl-arm" "$@"
WRAPPER
  chmod 755 "$package/opt/zai-chat/tls/openssl"
fi

cat > "$package/DEBIAN/control" <<CONTROL
Package: zai-chat
Version: $version
Architecture: $arch
Maintainer: N900 Developer <developer@example.invalid>
Section: user/network
Priority: optional
Depends: libqt4-core (>= 4.7.0~), libqt4-gui (>= 4.7.0~), libqt4-script (>= 4.7.0~), libc6 (>= 2.5), libgcc1, libstdc++6
Maemo-Display-Name: Zai Chat
Description: Zai Chat for Nokia N900
 A compact Maemo 5 chat client with streamed replies, offline history and TXT export.
CONTROL
{
  printf '%s\n' 'Maemo-Icon-26:'
  cat runtime/zai-chat-app-manager.b64
} >> "$package/DEBIAN/control"
install -m 755 postinst.sh "$package/DEBIAN/postinst"
chmod 755 "$package/DEBIAN"
fakeroot /bin/sh -c 'chown -R 0:0 "$1" && dpkg-deb --build "$1" "$2"' \
  sh "$package" "zai-chat_${version}_${arch}.deb"
