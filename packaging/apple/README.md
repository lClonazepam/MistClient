# MIST Apple builds

This folder contains the first Apple packaging lane for the shared Qt client.

## macOS

`build-macos.sh` builds `mist_client_qt.app`, runs `macdeployqt` when available, and packages:

```text
MIST-macOS-Full-<version>.zip
MIST-macOS-Lite-<version>.zip
```

Required environment:

```bash
QT_MACOS_ROOT=/path/to/Qt/<version>/macos
OPENSSL_ROOT_DIR=/path/to/openssl
MIST_VERSION=0.6.6
```

The produced ZIP is suitable for CI smoke testing and manual local testing. Public distribution still needs Developer ID signing and notarization.

## iOS

`build-ios.sh` builds an iOS simulator `.app` bundle by default and packages:

```text
MIST-iOS-Full-<version>-simulator.zip
MIST-iOS-Lite-<version>-simulator.zip
```

Required environment:

```bash
QT_IOS_ROOT=/path/to/Qt/<version>/ios
QT_HOST_PATH=/path/to/Qt/<version>/macos
OPENSSL_ROOT_DIR=/path/to/openssl-ios-sim
MIST_VERSION=0.6.6
```

The default build uses:

```bash
MIST_IOS_SDK=iphonesimulator
MIST_IOS_ARCHS=arm64
MIST_IOS_CODE_SIGNING_ALLOWED=NO
MIST_IOS_CODE_SIGNING_REQUIRED=NO
```

Device/TestFlight/App Store builds require Apple signing material and provisioning profiles. Do not force iOS clients through the existing direct-download updater; use App Store or TestFlight update delivery.
