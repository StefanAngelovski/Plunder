#!/usr/bin/env bash
# Builds build/deb/plunder_<version>_<arch>.deb from the repo (run from its root, in the image
# from packaging/linux/Dockerfile.deb). Depends: is worked out by dpkg-shlibdeps from the binary;
# Recommends: the GStreamer codecs the built-in browser plays trailers with.
set -euo pipefail
cd "$(dirname "$0")/../.."
version=$(sed -n 's/^#define PLUNDER_VERSION "\(.*\)"/\1/p' src/Version.h)
arch=$(dpkg --print-architecture)
root=build/deb
pkg="$root/pkg"
rm -rf "$pkg"
# Its own build folder: objects from other images (the demo build) are not reused. libtorrent: the
# image's static one (Dockerfile.deb), so the package doesn't depend on the distro's.
torrent_pc="env PKG_CONFIG_PATH=/opt/libtorrent/lib/pkgconfig pkg-config --static"
make PLATFORM=linux BUILD_ROOT="$root" TORRENT_PKG_CONFIG="$torrent_pc" -j"${JOBS:-4}"
make PLATFORM=linux BUILD_ROOT="$root" TORRENT_PKG_CONFIG="$torrent_pc" install PREFIX=/usr DESTDIR="$pkg"

mkdir -p "$pkg/DEBIAN" "$root/shlibs/debian"
# dpkg-shlibdeps wants a debian/control beside it; a minimal one in a scratch folder.
printf 'Source: plunder\n\nPackage: plunder\nArchitecture: any\n' > "$root/shlibs/debian/control"
depends=$(cd "$root/shlibs" && dpkg-shlibdeps -O "$OLDPWD/$pkg/usr/bin/plunder" | sed -n 's/^shlibs:Depends=//p')
size=$(du -sk "$pkg/usr" | cut -f1)
cat > "$pkg/DEBIAN/control" <<EOF
Package: plunder
Version: $version
Architecture: $arch
Maintainer: Plunder <https://github.com/StefanAngelovski/Plunder>
Installed-Size: $size
Depends: $depends, ca-certificates
Recommends: gstreamer1.0-plugins-good, gstreamer1.0-plugins-bad, gstreamer1.0-libav
Section: games
Priority: optional
Homepage: https://github.com/StefanAngelovski/Plunder
Description: Find and download games for your emulators
 Plunder browses ROM sites, downloads games and files them in the right
 console folder (~/Emulation/roms, EmuDeck's layout), with cover art,
 screenshots and a game library. Made for controllers, mouse and touch.
EOF
out="$root/plunder_${version}_${arch}.deb"
dpkg-deb --root-owner-group --build "$pkg" "$out"
echo "$out"
