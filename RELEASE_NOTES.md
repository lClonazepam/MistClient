# MIST Client 0.6.1 Public Beta

This is the first public beta source and binary release of MIST Client.

中文: 这是 MIST Client 第一个 public beta 源码和二进制发布版本。

## Highlights

- Windows Qt desktop installer
- Ubuntu 24.04 amd64 DEB package with bundled Qt runtime
- Android Full and Lite APKs for arm64
- Local TOTP authenticator binding and rotating Live ID
- Encrypted relay messaging with X25519 and AES-256-GCM
- One-shot and persistent chat modes
- Burn-after-read protected messages
- Direct file offers for reachable IPv4 peers
- HTTPS update policy with SHA-256 and Ed25519 signed manifests
- Android HTTPS trust fix for system CA loading
- Android mobile bottom navigation layout fix

中文:

- Windows Qt 桌面安装包
- Ubuntu 24.04 amd64 DEB 包，内置 Qt runtime
- Android Full 和 Lite arm64 APK
- 本地 TOTP 验证器绑定和轮换 Live ID
- 基于 X25519 和 AES-256-GCM 的加密中继消息
- 一次性会话和持续会话
- 阅后即焚受保护消息
- 面向可直连 IPv4 端点的直接文件提供
- HTTPS 更新策略，包含 SHA-256 和 Ed25519 签名清单
- 修复 Android 系统 CA 加载导致的 HTTPS 连接问题
- 修复 Android 手机端底部导航布局问题

## Release Assets

SHA-256:

```text
8106b4b20f02055477a3708d34ba010ac79c54e4c1c716a43d4aadf5afc60ef6  MIST-Desktop-0.6.1-Setup-x64.exe
ed5eb56f5c553f46844f332859c578cae3425d049d4832864ef43f5b2b44cf79  mist-desktop_0.6.1_amd64.deb
0aa4e7a5230e9fcb82c6ba8cb608df51fb7fe6e05effb7690a887b9fd28b481c  MIST-Android-Full-0.6.1.apk
3bcb940565b2d5d140c974c561ec4f0f85caf1c9638c31980a1534e1a30e640a  MIST-Android-Lite-0.6.1.apk
```

## Beta Limitations

- Android UI has remaining polish work.
- Direct file transfer does not yet include automatic cross-NAT traversal.
- Public website/download pages have not been updated for this release yet.

中文:

- Android UI 仍有后续打磨空间。
- 直接文件传输暂未包含自动跨 NAT。
- 官网和下载页暂未同步本次发布。
