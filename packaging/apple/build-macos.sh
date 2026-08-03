#!/usr/bin/env bash
set -euo pipefail

version="${MIST_VERSION:-0.6.6}"
flavor="${1:-full}"
output_dir="${2:-$PWD/release}"
repo_root="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
build_dir="$output_dir/.mist-macos-$flavor"
qt_root="${QT_MACOS_ROOT:?QT_MACOS_ROOT is required}"
openssl_root="${OPENSSL_ROOT_DIR:?OPENSSL_ROOT_DIR is required}"
lite=OFF
label=Full

if [[ "$flavor" == "lite" ]]; then
  lite=ON
  label=Lite
fi

cleanup() {
  rm -rf "$build_dir"
}
trap cleanup EXIT

mkdir -p "$output_dir"
cmake -S "$repo_root" -B "$build_dir" -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_PREFIX_PATH="$qt_root" \
  -DOPENSSL_ROOT_DIR="$openssl_root" \
  -DMIST_VERSION="$version" \
  -DMIST_LITE_DEFAULT="$lite" \
  -DMIST_BUILD_QT_UI=ON \
  -DBUILD_TESTING=OFF
cmake --build "$build_dir" --target mist_client_qt --parallel

app="$build_dir/mist_client_qt.app"
if [[ ! -d "$app" ]]; then
  app="$(find "$build_dir" -type d -name 'mist_client_qt.app' -print -quit)"
fi
if [[ -z "${app:-}" || ! -d "$app" ]]; then
  printf 'macOS app bundle was not produced\n' >&2
  exit 1
fi

macdeployqt="$qt_root/bin/macdeployqt"
if [[ -x "$macdeployqt" ]]; then
  "$macdeployqt" "$app" -always-overwrite
fi

zip_path="$output_dir/MIST-macOS-$label-$version.zip"
rm -f "$zip_path" "$zip_path.sha256"
(cd "$(dirname "$app")" && ditto -c -k --sequesterRsrc --keepParent "$(basename "$app")" "$zip_path")
(cd "$output_dir" && shasum -a 256 "$(basename "$zip_path")" > "$(basename "$zip_path").sha256")
printf 'macOS app: %s\n' "$zip_path"
