#!/usr/bin/env bash
set -euo pipefail

version="${1:-0.5.0}"
output_dir="${2:-$PWD/release}"
repo_root="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
work_root="$output_dir/.mist-deb-work"
build_dir="$work_root/build"
package_root="$work_root/package"
arch="$(dpkg --print-architecture)"
deb_name="mist-desktop_${version}_${arch}.deb"

cleanup() {
  rm -rf "$work_root"
}
trap cleanup EXIT

mkdir -p "$output_dir" "$package_root/DEBIAN" "$package_root/usr/bin" \
  "$package_root/usr/share/applications" "$package_root/usr/share/pixmaps"

cmake -S "$repo_root" -B "$build_dir" -DCMAKE_BUILD_TYPE=Release \
  -DMIST_VERSION="$version" -DMIST_BUILD_QT_UI=ON -DBUILD_TESTING=OFF
cmake --build "$build_dir" --target mist_client_qt --parallel

install -m 0755 "$build_dir/mist_client_qt" "$package_root/usr/bin/mist-desktop"
install -m 0755 "$build_dir/mist_client_qt" "$package_root/usr/bin/mist-lite"
install -m 0644 "$repo_root/src/client/mist.ico" "$package_root/usr/share/pixmaps/mist.ico"

printf '%s\n' \
  'Package: mist-desktop' \
  "Version: $version" \
  'Section: net' \
  'Priority: optional' \
  "Architecture: $arch" \
  'Maintainer: MIST' \
  'Depends: libssl3, libqt6core6, libqt6gui6, libqt6network6, libqt6qml6, libqt6quick6, libqt6quickcontrols2-6, qml6-module-qtquick, qml6-module-qtquick-controls, qml6-module-qtquick-dialogs, qml6-module-qtquick-layouts' \
  'Description: MIST end-to-end encrypted temporary communication client' \
  > "$package_root/DEBIAN/control"

printf '%s\n' \
  '[Desktop Entry]' \
  'Type=Application' \
  'Name=MIST Desktop' \
  'Exec=mist-desktop' \
  'Icon=mist' \
  'Categories=Network;InstantMessaging;' \
  > "$package_root/usr/share/applications/mist-desktop.desktop"

printf '%s\n' \
  '[Desktop Entry]' \
  'Type=Application' \
  'Name=MIST Lite' \
  'Exec=mist-lite' \
  'Icon=mist' \
  'Categories=Network;InstantMessaging;' \
  > "$package_root/usr/share/applications/mist-lite.desktop"

dpkg-deb --root-owner-group --build "$package_root" "$output_dir/$deb_name"
sha256sum "$output_dir/$deb_name" > "$output_dir/$deb_name.sha256"
printf 'DEB: %s\n' "$output_dir/$deb_name"
