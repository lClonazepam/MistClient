#!/usr/bin/env bash
set -euo pipefail

version="${1:-0.6.1}"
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
  "$package_root/usr/share/applications" \
  "$package_root/usr/share/doc/mist-desktop" \
  "$package_root/usr/share/icons/hicolor/256x256/apps"

cmake_args=(
  -S "$repo_root"
  -B "$build_dir"
  -DCMAKE_BUILD_TYPE=Release
  -DMIST_VERSION="$version"
  -DMIST_BUILD_QT_UI=ON
  -DBUILD_TESTING=OFF
)

if [[ -n "${MIST_FETCHCONTENT_ROOT:-}" ]]; then
  for dependency in httplib-src nlohmann_json-src qrcodegen-src; do
    if [[ ! -d "$MIST_FETCHCONTENT_ROOT/$dependency" ]]; then
      printf 'Missing dependency source: %s\n' "$MIST_FETCHCONTENT_ROOT/$dependency" >&2
      exit 1
    fi
  done
  cmake_args+=(
    -DFETCHCONTENT_SOURCE_DIR_HTTPLIB="$MIST_FETCHCONTENT_ROOT/httplib-src"
    -DFETCHCONTENT_SOURCE_DIR_NLOHMANN_JSON="$MIST_FETCHCONTENT_ROOT/nlohmann_json-src"
    -DFETCHCONTENT_SOURCE_DIR_QRCODEGEN="$MIST_FETCHCONTENT_ROOT/qrcodegen-src"
  )
fi

cmake "${cmake_args[@]}"
cmake --build "$build_dir" --target mist_client_qt --parallel

install -m 0755 "$build_dir/mist_client_qt" "$package_root/usr/bin/mist-desktop"
install -m 0755 "$build_dir/mist_client_qt" "$package_root/usr/bin/mist-lite"
install -m 0644 "$repo_root/src/client/mist.png" \
  "$package_root/usr/share/icons/hicolor/256x256/apps/mist.png"
install -m 0644 "$repo_root/LICENSE" "$package_root/usr/share/doc/mist-desktop/LICENSE"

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
(cd "$output_dir" && sha256sum "$deb_name" > "$deb_name.sha256")
printf 'DEB: %s\n' "$output_dir/$deb_name"
