# Mist C++ MVP

Mist is a short-lived identity and encrypted relay MVP.

The server is a C++ process designed to run inside Docker. It keeps only in-memory TTL state: current temporary IDs, one-time keys, pending offers, active sessions, and short inbox queues.

The client has a shared C++ protocol core, a cross-platform CLI, and a native Win32 MVP interface with runtime English/Chinese switching. It creates an ephemeral X25519 key pair for each run, derives session keys locally, encrypts messages with AES-256-GCM, and sends only ciphertext envelopes through the server.

## Authenticator binding

Before going online, the client creates a standard TOTP binding for Ente Auth, Google Authenticator, and compatible apps. The setup window provides both a QR code and a Base32 manual key. The binding is activated only after the user enters a valid current code.

- HMAC-SHA1
- 6 digits
- 30-second period
- Standard `otpauth://totp/` URI
- Live ID format: `MIST-<prefix>-<current-code>`

The TOTP secret stays on the client. Windows protects it with DPAPI; Linux stores it in a user-only `0600` file. The server receives only the current live ID and never receives the TOTP secret. Replacing the binding revokes the old route and creates a new prefix and secret.

## Build

```powershell
cmake -S . -B out/windows -DCMAKE_TOOLCHAIN_FILE=D:/vcpkg/scripts/buildsystems/vcpkg.cmake
cmake --build out/windows --config Release
```

The Windows build produces `mist_client_gui.exe` and `mist_client.exe`. OpenSSL can be installed with `vcpkg install openssl:x64-windows`.

On Linux:

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

OpenSSL development headers are required for local builds.

## Run

```bash
./mist_server --host 0.0.0.0 --port 18080
./mist_client --server http://127.0.0.1:18080
```

The Win32 client defaults to `http://93.127.141.226:10054`. Set `MIST_SERVER_URL` to override it.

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
- `burn <session-id> <text>`
- `sessions`
- `stop`
- `quit`
