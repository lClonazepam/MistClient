# Mist C++ MVP

MIST is licensed under the GNU Affero General Public License, version 3. See `LICENSE`.

Mist is a short-lived identity and encrypted relay MVP.

The server is a C++ process designed to run inside Docker. It keeps TTL state for
current temporary IDs, one-time keys, pending offers, active sessions, short inbox
queues, and encrypted relay chunks for file transfers that cannot connect peer to
peer.

The client has a shared C++ protocol core, a cross-platform CLI, a native Win32 GUI, and a Linux GTK GUI. It creates an ephemeral X25519 key pair for each run, derives session keys locally, encrypts messages with AES-256-GCM, and sends only ciphertext envelopes through the server.

## Authenticator binding

Before going online, the client creates a standard TOTP binding for Ente Auth, Google Authenticator, and compatible apps. The setup window provides both a QR code and a Base32 manual key. The binding is activated only after the user enters a valid current code.

- HMAC-SHA1
- 6 digits
- 30-second period
- Standard `otpauth://totp/` URI
- Live ID format: `MIST-<prefix>-<current-code>`

The TOTP secret stays on the client. Windows protects it with DPAPI; Linux stores it in a user-only `0600` file. The server receives only the current live ID and never receives the TOTP secret. Replacing the binding revokes the old route and creates a new prefix and secret.

Each installation also keeps a random device credential in the same protected location. Stateful API calls bind the credential to the client ID and production traffic uses `https://pct.monster/mist-api`.

## Build

Windows:

```powershell
cmake -S . -B out/windows -DCMAKE_TOOLCHAIN_FILE=D:/vcpkg/scripts/buildsystems/vcpkg.cmake
cmake --build out/windows --config Release
```

The Windows build produces `mist_client_gui.exe` and `mist_client.exe`.

Linux:

```bash
sudo apt install build-essential cmake libssl-dev libgtk-3-dev pkg-config git
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

This produces `mist_client`, `mist_client_gui` (GTK3), and `mist_server`.

## Qt Quick desktop client

When Qt 6.5 or newer with Quick, Quick Controls 2, Quick Dialogs 2, and Concurrent is available,
CMake also builds `mist_client_qt`. It is the shared Windows and Ubuntu desktop
interface with light/dark themes, English/Chinese switching, reduced motion,
particle feedback, animated identity rotation, and ephemeral chat transitions.

```bash
cmake -S . -B out/qt -DMIST_BUILD_QT_UI=ON
cmake --build out/qt --config Release --target mist_client_qt
```

The existing `mist_client_gui` target remains available when Qt is not installed.

### Windows installer

The packaging script builds the Qt client, deploys its platform and QML runtime,
verifies the standalone application with development paths removed, and creates
an Inno Setup installer plus SHA-256 checksum. Intermediate files are removed
after a successful or failed run.

```powershell
powershell -ExecutionPolicy Bypass -File packaging/windows/Build-WindowsInstaller.ps1
```

The default release destination is `E:\Mistrelease`.

## P2P file extraction with relay fallback

The Qt desktop client can offer a file during a persistent encrypted session. The
receiver sees the file name and size before choosing whether and where to download
it. File bytes are encrypted in 256 KiB chunks. Each chunk is bound to the transfer
ID and index with AES-256-GCM, and the completed `.part` file is renamed only after
its SHA-256 hash is verified.

Receivers first try every direct peer candidate, including LAN/VPN IPv4 and usable
IPv6 addresses. If those P2P attempts fail, the same already-encrypted chunk is
fetched from the authenticated server relay. The relay is session-bound, stores only
ciphertext envelopes, and is cleaned up when the session or transfer TTL expires.

## Run

```bash
./mist_server --host 0.0.0.0 --port 18080
./mist_client --server http://127.0.0.1:18080
./mist_client_gui
```

GUI defaults to `https://pct.monster/mist-api`. Set `MIST_SERVER_URL` to override it.

Mandatory updates use HTTPS, a size-limited download, SHA-256, and an Ed25519 release signature.

Useful client commands:

- `id`
- `2fa`
- `verify <6-digit-code>`
- `reset-2fa CONFIRM`
- `rotate`
- `key`
- `redeem <one-time-key>`
- `connect <temp-id>`
- `accept <session-id>`
- `decline <session-id>`
- `send <session-id> <text>`
- `burn <session-id> [seconds] <text>`
- `close [session-id]`
- `clear [session-id]`
- `sessions`
- `stop`
- `quit`

## GUI notes

- Live ID auto-syncs every second while online
- Burn send supports an optional timer in seconds
- Clear/Close ends the current session so the next request can be accepted
- Incoming messages are shown in the log; burn messages also pop a dialog

## Ubuntu release package

The x86_64 DEB targets Ubuntu 24.04 or newer and carries its Qt 6.10 desktop runtime.

Prebuilt Linux binaries can be placed in `~/mist_release`:

```bash
~/mist_release/mist_client_gui
~/mist_release/mist_client --server https://pct.monster/mist-api
```

Requires system packages such as `libgtk-3-0` and OpenSSL 3.
