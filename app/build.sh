#!/bin/sh
set -eu
arch=$(dpkg --print-architecture)
version=$(cat VERSION)
qmake mobile-chat.pro
make clean
make -j2

package="package-$arch"
mkdir -p "$package/DEBIAN" "$package/opt/mobile-chat" \
  "$package/usr/share/applications/hildon" "$package/usr/share/icons/hicolor/64x64/apps"
install -m 755 mobile-chat "$package/opt/mobile-chat/"
install -m 644 icon.png "$package/opt/mobile-chat/"
install -m 644 icon.png "$package/usr/share/icons/hicolor/64x64/apps/mobile-chat.png"
install -m 644 mobile-chat.desktop "$package/usr/share/applications/hildon/"
install -m 644 runtime/certs.pem "$package/opt/mobile-chat/"

mkdir -p "$package/opt/mobile-chat/tls" "$package/usr/share/doc/mobile-chat"
install -m 644 runtime/tls/libcrypto.so.1.1 runtime/tls/libssl.so.1.1 "$package/opt/mobile-chat/tls/"
install -m 644 runtime/openssl-copyright "$package/usr/share/doc/mobile-chat/"
if [ "$arch" = armel ]; then
  install -m 755 runtime/tls/openssl "$package/opt/mobile-chat/tls/"
else
  install -m 755 runtime/tls/openssl "$package/opt/mobile-chat/tls/openssl-arm"
  cat > "$package/opt/mobile-chat/tls/openssl" <<'WRAPPER'
#!/bin/sh
set -eu
directory=$(dirname "$0")
# The SDK's ARM emulator can miscompute accelerated RSA operations.
export OPENSSL_armcap=0
exec /scratchbox/devkits/qemu/bin/qemu-arm-sb -L /targets/FREMANTLE_ARMEL \
  "$directory/openssl-arm" "$@"
WRAPPER
  chmod 755 "$package/opt/mobile-chat/tls/openssl"
fi

cat > "$package/DEBIAN/control" <<CONTROL
Package: mobile-chat
Version: $version
Architecture: $arch
Maintainer: N900 Developer <developer@example.invalid>
Section: user/network
Priority: optional
Depends: libqt4-core (>= 4.7.0~), libqt4-gui (>= 4.7.0~), libqt4-script (>= 4.7.0~), libc6 (>= 2.5), libgcc1, libstdc++6
Description: Zai Chat for Nokia N900
 A compact Maemo 5 chat client with streamed replies, offline history and TXT export.
CONTROL
chmod 755 "$package/DEBIAN"
fakeroot /bin/sh -c 'chown -R 0:0 "$1" && dpkg-deb --build "$1" "$2"' \
  sh "$package" "mobile-chat_${version}_${arch}.deb"
