#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include <openssl/evp.h>
#include <nlohmann/json.hpp>

namespace mist {

using Json = nlohmann::json;

struct EvpPkeyDeleter {
	void operator()(EVP_PKEY* key) const noexcept;
};

using PKeyPtr = std::unique_ptr<EVP_PKEY, EvpPkeyDeleter>;

struct KeyPair {
	PKeyPtr private_key;
	std::string public_key_base64;
};

std::vector<std::uint8_t> randombytes(std::size_t count);
std::string randombase64url(std::size_t count);
std::string sha256hex(const std::string& value);
std::vector<std::uint8_t> sha256_bytes(const std::vector<std::uint8_t>& value);
bool verify_ed25519(const std::string& public_key_base64, const std::string& message,
	const std::string& signature_base64);

KeyPair createx25519keypair();
std::vector<std::uint8_t> derive_x25519_secret(EVP_PKEY* private_key, const std::string& peer_public_key_base64);
std::vector<std::uint8_t> derive_aes_key(EVP_PKEY* private_key, const std::string& peer_public_key_base64);

Json encrypt_json(const std::vector<std::uint8_t>& key, const Json& payload);
Json decrypt_json(const std::vector<std::uint8_t>& key, const Json& envelope);
Json encrypt_bytes(const std::vector<std::uint8_t>& key,
	const std::vector<std::uint8_t>& plaintext, const std::string& aad = {});
std::vector<std::uint8_t> decrypt_bytes(const std::vector<std::uint8_t>& key,
	const Json& envelope, const std::string& aad = {});

}
