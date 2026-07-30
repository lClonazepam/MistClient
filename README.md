# MIST Client

MIST is a short-lived identity client for encrypted relay messaging and direct file offers. It is designed for temporary, device-to-device communication: each installation binds a local authenticator, publishes a rotating Live ID, and exchanges only encrypted envelopes through the relay service.

This repository is the public beta source release for the MIST desktop, Android, Linux, and protocol client code.

中文: MIST 是一个面向临时安全通信的客户端。每个安装会在本地绑定验证器，生成会轮换的 Live ID，通过中继服务只传递加密后的消息封包。这个仓库是 MIST 客户端 public beta 版源码发布仓库。

## Status

- Version: `0.6.1 public beta`
- License: GNU Affero General Public License v3.0, see `LICENSE`
- Default production API: `https://pct.monster/mist-api`
- Platforms: Windows, Android arm64, Ubuntu 24.04 amd64, CLI, Win32 GUI, GTK GUI, Qt Quick UI
- Website publishing: not updated from this release yet

中文:

- 版本: `0.6.1 public beta`
- 许可证: GNU Affero General Public License v3.0, 见 `LICENSE`
- 默认生产 API: `https://pct.monster/mist-api`
- 平台: Windows, Android arm64, Ubuntu 24.04 amd64, CLI, Win32 GUI, GTK GUI, Qt Quick UI
- 官网暂未同步本次发布

## What It Does

- Rotating Live ID based on local TOTP binding
- Device credential bound API calls
- X25519 session key agreement
- AES-256-GCM encrypted messages
- One-shot and persistent chat modes
- Burn-after-read messages
- Read receipts for protected messages
- Direct file offers over reachable peer IPv4 endpoints
- Android and Windows capture protection for protected content
- HTTPS update checks with SHA-256 and Ed25519 manifest signatures

中文:

- 基于本地 TOTP 绑定生成轮换 Live ID
- API 调用绑定本机随机设备凭据
- 使用 X25519 建立会话密钥
- 使用 AES-256-GCM 加密消息
- 支持一次性会话和持续会话
- 支持阅后即焚消息
- 支持受保护消息的已读回执
- 支持可直连 IPv4 端点之间的直接文件提供
- Android 和 Windows 上启用内容防截图保护
- 使用 HTTPS、SHA-256 和 Ed25519 签名清单做更新检查

## Beta Notes

This public beta is functional but still intentionally conservative:

- Direct file transfer currently works for LAN, VPN, and otherwise directly reachable IPv4 peers.
- Automatic cross-NAT traversal is not included yet. ICE/STUN/TURN transport is planned for a later release.
- The Android UI is usable but still has polish work remaining.
- The relay server keeps short-lived in-memory state only.

中文:

- 当前直接文件传输适用于 LAN、VPN 或其它能直接到达的 IPv4 端点。
- 自动跨 NAT 传输暂未包含，后续会加入 ICE/STUN/TURN。
- Android 界面已经可用，但仍有细节打磨空间。
- 中继服务端只保存短生命周期的内存状态。

## Repository Layout

```text
include/mist/                 Public C++ headers
src/common/                   Base64, crypto, TOTP helpers
src/client/                   Shared client core, CLI, Win32, GTK, Qt UI
src/server/                   C++ relay/API server
packaging/android/            Android build scripts and manifest resources
packaging/linux/              Ubuntu DEB packaging
packaging/windows/            Windows installer packaging
deploy/server/                Docker deployment files for the relay server
tests/                        API, crypto, file transfer, and TOTP tests
```

中文:

```text
include/mist/                 公共 C++ 头文件
src/common/                   Base64、密码学、TOTP 辅助逻辑
src/client/                   共享客户端核心、CLI、Win32、GTK、Qt UI
src/server/                   C++ 中继/API 服务端
packaging/android/            Android 构建脚本和资源
packaging/linux/              Ubuntu DEB 打包
packaging/windows/            Windows 安装包打包
deploy/server/                中继服务端 Docker 部署文件
tests/                        API、密码学、文件传输、TOTP 测试
```

## Build

Windows with vcpkg:

```powershell
cmake -S . -B out/windows -DCMAKE_TOOLCHAIN_FILE=D:/vcpkg/scripts/buildsystems/vcpkg.cmake
cmake --build out/windows --config Release
```

Qt Quick client:

```powershell
cmake -S . -B out/qt -DMIST_BUILD_QT_UI=ON -DCMAKE_TOOLCHAIN_FILE=D:/vcpkg/scripts/buildsystems/vcpkg.cmake
cmake --build out/qt --config Release --target mist_client_qt
```

Linux:

```bash
sudo apt install build-essential cmake git libssl-dev libgtk-3-dev pkg-config
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

Ubuntu DEB:

```bash
bash packaging/linux/build-deb.sh 0.6.1 ./release
```

Android packages are built with Qt for Android, Android NDK, OpenSSL for Android, and a release keystore:

```bash
bash packaging/android/build-android.sh full ./release
bash packaging/android/build-android.sh lite ./release
```

中文:

- Windows 推荐使用 vcpkg 和 CMake。
- Qt Quick 客户端需要 Qt 6.5 或更新版本，包含 Quick、Quick Controls 2、Quick Dialogs 2、Concurrent。
- Android 包需要 Qt Android、Android NDK、Android OpenSSL 和发布签名证书。
- 发布签名证书不包含在仓库内。

## Run

Local server and CLI:

```bash
./mist_server --host 0.0.0.0 --port 18080
./mist_client --server http://127.0.0.1:18080
```

Qt/GUI builds default to:

```text
https://pct.monster/mist-api
```

Override it with:

```bash
MIST_SERVER_URL=https://your-host.example/mist-api
```

中文:

GUI 默认连接生产 API。自建服务端或审计测试时，可以通过 `MIST_SERVER_URL` 指向自己的服务。

## Authenticator Binding

Before going online, the client creates a standard TOTP binding compatible with Ente Auth, Google Authenticator, and similar apps. The client shows both a QR code and a Base32 manual key. The server never receives the TOTP secret.

- HMAC-SHA1
- 6 digits
- 30-second period
- Standard `otpauth://totp/` URI
- Live ID format: `MIST-<prefix>-<current-code>-<suffix>`

中文:

客户端上线前会先创建标准 TOTP 绑定，兼容 Ente Auth、Google Authenticator 等应用。绑定窗口会显示二维码和 Base32 手动密钥。TOTP 密钥只保存在本机，服务端不会收到该密钥。

## Security Model

MIST is designed to reduce durable server-side state. The relay can route encrypted envelopes and short-lived identity/session metadata, but message plaintext and file plaintext stay outside the relay.

Device authentication uses a random local credential. Windows protects local secrets with DPAPI. Other platforms store user-local secret files with restrictive permissions where supported.

中文:

MIST 的目标是减少服务端持久状态。中继只负责转发加密封包和短生命周期身份/会话元数据，不接触消息明文或文件明文。

设备认证使用本机随机凭据。Windows 使用 DPAPI 保护本地秘密；其它平台在支持时使用仅当前用户可读写的本地文件。

## License

MIST is free software under the GNU Affero General Public License v3.0.

中文: MIST 使用 GNU Affero General Public License v3.0 开源。
