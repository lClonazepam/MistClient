# MIST Integration SDK

MIST Integration SDK packages the encrypted communication client as a product-facing C++ interface.
It is intended for apps that want to add temporary identity, one-time invite keys, encrypted sessions,
burn-after-read text messages, and relay/P2P/Tor routing without reimplementing the protocol.

## Build

```bash
cmake -S . -B out/mist-sdk -DMIST_BUILD_QT_UI=OFF
cmake --build out/mist-sdk --target mist_integration_sdk --config Release
```

The target links the existing end-to-end encrypted MIST client core:

- `mist_common`
- `mist_client_core`
- `mist_integration_sdk`

## Minimal Embed

```cpp
#include "mist/integration.h"

#include <iostream>

int main() {
  mist::integration::ServiceOptions options;
  options.server_url = "https://pct.monster/mist-api";
  options.route_mode = mist::integration::RouteMode::P2P;
  options.persistent_sessions = true;

  mist::integration::Callbacks callbacks;
  callbacks.on_message = [](const mist::integration::Message& message) {
    std::cout << "MIST message on " << message.session_id << ": " << message.text << "\n";
  };
  callbacks.on_session_offer = [](const std::string& session_id, const std::string& from) {
    std::cout << "Incoming MIST session " << session_id << " from " << from << "\n";
  };
  callbacks.on_error = [](const std::string& error) {
    std::cerr << "MIST error: " << error << "\n";
  };

  mist::integration::SecureChannelService mist(options, callbacks);
  if (!mist.authenticator_confirmed()) {
    std::cout << "Bind authenticator first: " << mist.authenticator_setup_uri() << "\n";
    return 0;
  }

  mist.start();
  const auto invite = mist.create_invite();
  std::cout << "Share this one-time key: " << invite["one_time_key"] << "\n";
}
```

## Product Flow

1. Create `SecureChannelService` with your MIST server URL.
2. Ask the user to bind the authenticator once with `authenticator_setup_uri()`.
3. Call `start()` and show `live_id()` or `create_invite()` inside your product.
4. Accept incoming sessions with `accept_session(session_id)`.
5. Send encrypted text through `send_text()` or burn-after-read content through `send_burn_after_read()`.
6. Listen for decrypted payloads through `Callbacks::on_message`.

The MIST relay still only sees temporary IDs, short-lived session metadata, and encrypted envelopes.
Application plaintext stays inside the embedding product process and the recipient process.
