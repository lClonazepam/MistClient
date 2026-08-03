#!/usr/bin/env bash
set -euo pipefail

version="${MIST_VERSION:-0.6.6}"
flavor="${1:-full}"
output_dir="${2:-$PWD/release}"
repo_root="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
build_dir="$output_dir/.mist-ios-$flavor"
qt_ios_root="${QT_IOS_ROOT:?QT_IOS_ROOT is required}"
qt_host_path="${QT_HOST_PATH:?QT_HOST_PATH is required}"
openssl_root="${OPENSSL_ROOT_DIR:?OPENSSL_ROOT_DIR is required}"
sdk="${MIST_IOS_SDK:-iphonesimulator}"
archs="${MIST_IOS_ARCHS:-arm64}"
code_signing_allowed="${MIST_IOS_CODE_SIGNING_ALLOWED:-NO}"
code_signing_required="${MIST_IOS_CODE_SIGNING_REQUIRED:-NO}"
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
cmake -S "$repo_root" -B "$build_dir" -G Xcode \
  -DCMAKE_SYSTEM_NAME=iOS \
  -DCMAKE_OSX_SYSROOT="$sdk" \
  -DCMAKE_OSX_ARCHITECTURES="$archs" \
  -DCMAKE_XCODE_ATTRIBUTE_CODE_SIGNING_ALLOWED="$code_signing_allowed" \
  -DCMAKE_XCODE_ATTRIBUTE_CODE_SIGNING_REQUIRED="$code_signing_required" \
  -DCMAKE_TOOLCHAIN_FILE="$qt_ios_root/lib/cmake/Qt6/qt.toolchain.cmake" \
  -DQT_HOST_PATH="$qt_host_path" \
  -DOPENSSL_ROOT_DIR="$openssl_root" \
  -DOPENSSL_USE_STATIC_LIBS=TRUE \
  -DMIST_VERSION="$version" \
  -DMIST_LITE_DEFAULT="$lite" \
  -DMIST_BUILD_QT_UI=ON \
  -DBUILD_TESTING=OFF
cmake --build "$build_dir" --config Release --target mist_client_qt --parallel

app="$(find "$build_dir" -type d -path '*/Release-*/*.app' -name 'mist_client_qt.app' -print -quit)"
if [[ -z "$app" || ! -d "$app" ]]; then
  printf 'iOS app bundle was not produced\n' >&2
  exit 1
fi

zip_path="$output_dir/MIST-iOS-$label-$version-simulator.zip"
rm -f "$zip_path" "$zip_path.sha256"
(cd "$(dirname "$app")" && ditto -c -k --sequesterRsrc --keepParent "$(basename "$app")" "$zip_path")
(cd "$output_dir" && shasum -a 256 "$(basename "$zip_path")" > "$(basename "$zip_path").sha256")
printf 'iOS simulator app: %s\n' "$zip_path"
