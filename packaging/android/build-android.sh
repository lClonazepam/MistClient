#!/usr/bin/env bash
set -euo pipefail

qt_android_root="${QT_ANDROID_ROOT:?QT_ANDROID_ROOT is required}"
qt_host_path="${QT_HOST_PATH:?QT_HOST_PATH is required}"
android_sdk_root="${ANDROID_SDK_ROOT:?ANDROID_SDK_ROOT is required}"
android_ndk_root="${ANDROID_NDK_ROOT:?ANDROID_NDK_ROOT is required}"
openssl_root="${OPENSSL_ROOT_DIR:?OPENSSL_ROOT_DIR is required}"
keystore_path="${QT_ANDROID_KEYSTORE_PATH:?QT_ANDROID_KEYSTORE_PATH is required}"
keystore_alias="${QT_ANDROID_KEYSTORE_ALIAS:?QT_ANDROID_KEYSTORE_ALIAS is required}"
keystore_store_pass="${QT_ANDROID_KEYSTORE_STORE_PASS:?QT_ANDROID_KEYSTORE_STORE_PASS is required}"
keystore_key_pass="${QT_ANDROID_KEYSTORE_KEY_PASS:?QT_ANDROID_KEYSTORE_KEY_PASS is required}"
version="${MIST_VERSION:-0.6.0}"
flavor="${1:-full}"
output_dir="${2:-$PWD/release}"
repo_root="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
build_dir="$output_dir/.mist-android-$flavor"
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
openssl_crypto_library="$(find "$openssl_root" -type f -name 'libcrypto.a' -print -quit)"
openssl_ssl_library="$(find "$openssl_root" -type f -name 'libssl.a' -print -quit)"
openssl_include_dir="$openssl_root/include"

if [[ -z "$openssl_crypto_library" || -z "$openssl_ssl_library" || ! -d "$openssl_include_dir" ]]; then
  printf 'Android OpenSSL installation is incomplete: %s\n' "$openssl_root" >&2
  exit 1
fi
if [[ ! -f "$keystore_path" ]]; then
  printf 'Android release keystore was not found: %s\n' "$keystore_path" >&2
  exit 1
fi

cmake -S "$repo_root" -B "$build_dir" -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_TOOLCHAIN_FILE="$qt_android_root/lib/cmake/Qt6/qt.toolchain.cmake" \
  -DQT_HOST_PATH="$qt_host_path" \
  -DANDROID_SDK_ROOT="$android_sdk_root" \
  -DANDROID_NDK="$android_ndk_root" \
  -DOPENSSL_ROOT_DIR="$openssl_root" \
  -DOPENSSL_INCLUDE_DIR="$openssl_include_dir" \
  -DOPENSSL_CRYPTO_LIBRARY="$openssl_crypto_library" \
  -DOPENSSL_SSL_LIBRARY="$openssl_ssl_library" \
  -DOPENSSL_USE_STATIC_LIBS=TRUE \
  -DMIST_VERSION="$version" \
  -DMIST_LITE_DEFAULT="$lite" \
  -DQT_ANDROID_SIGN_APK=ON \
  -DMIST_BUILD_QT_UI=ON \
  -DBUILD_TESTING=OFF
cmake --build "$build_dir" --target mist_client_qt_make_apk --parallel

apk="$(find "$build_dir" -type f -name '*.apk' ! -name '*unaligned*' -printf '%T@ %p\n' | sort -nr | head -n 1 | cut -d' ' -f2-)"
if [[ -z "$apk" ]]; then
  printf 'Android APK was not produced\n' >&2
  exit 1
fi

destination="$output_dir/MIST-Android-$label-$version.apk"
cp "$apk" "$destination"
(cd "$output_dir" && sha256sum "$(basename "$destination")" > "$(basename "$destination").sha256")
printf 'APK: %s\n' "$destination"
