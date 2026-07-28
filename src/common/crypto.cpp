#include "mist/crypto.h"

#include "mist/base64.h"

#include <array>
#include <iomanip>
#include <sstream>
#include <stdexcept>

#include <openssl/err.h>
#include <openssl/rand.h>
#include <openssl/sha.h>

namespace mist {
namespace {

constexpr std::size_t kMaxCiphertextBytes = 4 * 1024 * 1024;

std::runtime_error openssl_error(const std::string& message) {
	const unsigned long code = ERR_get_error();
	if (!code) return std::runtime_error(message);
	std::array<char, 256> buffer{};
	ERR_error_string_n(code, buffer.data(), buffer.size());
	return std::runtime_error(message + ": " + buffer.data());
}

std::vector<std::uint8_t> raw_public_key(EVP_PKEY* key) {
	std::size_t size = 0;
	if (EVP_PKEY_get_raw_public_key(key, nullptr, &size) != 1) throw openssl_error("public_key_size_failed");
	std::vector<std::uint8_t> out(size);
	if (EVP_PKEY_get_raw_public_key(key, out.data(), &size) != 1) throw openssl_error("public_key_export_failed");
	out.resize(size);
	return out;
}

}

void EvpPkeyDeleter::operator()(EVP_PKEY* key) const noexcept {
	EVP_PKEY_free(key);
}

std::vector<std::uint8_t> randombytes(std::size_t count) {
	std::vector<std::uint8_t> out(count);
	if (RAND_bytes(out.data(), static_cast<int>(out.size())) != 1) throw openssl_error("random_failed");
	return out;
}

std::string randombase64url(std::size_t count) {
	return base64url_encode(randombytes(count));
}

std::string sha256hex(const std::string& value) {
	std::array<unsigned char, SHA256_DIGEST_LENGTH> digest{};
	SHA256(reinterpret_cast<const unsigned char*>(value.data()), value.size(), digest.data());
	std::ostringstream out;
	for (unsigned char byte : digest) out << std::hex << std::setw(2) << std::setfill('0') << static_cast<int>(byte);
	return out.str();
}

std::vector<std::uint8_t> sha256_bytes(const std::vector<std::uint8_t>& value) {
	std::vector<std::uint8_t> digest(SHA256_DIGEST_LENGTH);
	SHA256(value.data(), value.size(), digest.data());
	return digest;
}

bool verify_ed25519(const std::string& public_key_base64, const std::string& message,
	const std::string& signature_base64) {
	try {
		const auto public_key = base64_decode(public_key_base64);
		const auto signature = base64_decode(signature_base64);
		if (public_key.size() != 32 || signature.size() != 64) return false;
		PKeyPtr key(EVP_PKEY_new_raw_public_key(
			EVP_PKEY_ED25519, nullptr, public_key.data(), public_key.size()));
		if (!key) return false;
		std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)> context(EVP_MD_CTX_new(), EVP_MD_CTX_free);
		if (!context || EVP_DigestVerifyInit(context.get(), nullptr, nullptr, nullptr, key.get()) != 1) return false;
		return EVP_DigestVerify(context.get(), signature.data(), signature.size(),
			reinterpret_cast<const unsigned char*>(message.data()), message.size()) == 1;
	}
	catch (...) {
		return false;
	}
}

KeyPair createx25519keypair() {
	EVP_PKEY_CTX* raw_ctx = EVP_PKEY_CTX_new_id(EVP_PKEY_X25519, nullptr);
	if (!raw_ctx) throw openssl_error("x25519_context_failed");
	std::unique_ptr<EVP_PKEY_CTX, decltype(&EVP_PKEY_CTX_free)> ctx(raw_ctx, EVP_PKEY_CTX_free);
	if (EVP_PKEY_keygen_init(ctx.get()) != 1) throw openssl_error("x25519_init_failed");
	EVP_PKEY* raw_key = nullptr;
	if (EVP_PKEY_keygen(ctx.get(), &raw_key) != 1) throw openssl_error("x25519_keygen_failed");
	PKeyPtr key(raw_key);
	return {std::move(key), base64_encode(raw_public_key(raw_key))};
}

std::vector<std::uint8_t> derive_x25519_secret(EVP_PKEY* private_key, const std::string& peer_public_key_base64) {
	const auto peer_public = base64_decode(peer_public_key_base64);
	if (peer_public.size() != 32) throw std::runtime_error("peer_key_invalid");
	EVP_PKEY* raw_peer = EVP_PKEY_new_raw_public_key(EVP_PKEY_X25519, nullptr, peer_public.data(), peer_public.size());
	if (!raw_peer) throw openssl_error("peer_key_import_failed");
	PKeyPtr peer(raw_peer);

	EVP_PKEY_CTX* raw_ctx = EVP_PKEY_CTX_new(private_key, nullptr);
	if (!raw_ctx) throw openssl_error("derive_context_failed");
	std::unique_ptr<EVP_PKEY_CTX, decltype(&EVP_PKEY_CTX_free)> ctx(raw_ctx, EVP_PKEY_CTX_free);
	if (EVP_PKEY_derive_init(ctx.get()) != 1) throw openssl_error("derive_init_failed");
	if (EVP_PKEY_derive_set_peer(ctx.get(), peer.get()) != 1) throw openssl_error("derive_peer_failed");
	std::size_t size = 0;
	if (EVP_PKEY_derive(ctx.get(), nullptr, &size) != 1) throw openssl_error("derive_size_failed");
	std::vector<std::uint8_t> secret(size);
	if (EVP_PKEY_derive(ctx.get(), secret.data(), &size) != 1) throw openssl_error("derive_failed");
	secret.resize(size);
	return secret;
}

std::vector<std::uint8_t> derive_aes_key(EVP_PKEY* private_key, const std::string& peer_public_key_base64) {
	return sha256_bytes(derive_x25519_secret(private_key, peer_public_key_base64));
}

Json encrypt_json(const std::vector<std::uint8_t>& key, const Json& payload) {
	const std::string encoded = payload.dump();
	return encrypt_bytes(key,
		std::vector<std::uint8_t>(encoded.begin(), encoded.end()));
}

Json encrypt_bytes(const std::vector<std::uint8_t>& key,
	const std::vector<std::uint8_t>& plaintext, const std::string& aad) {
	if (key.size() != 32) throw std::runtime_error("aes_key_must_be_32_bytes");
	const auto iv = randombytes(12);
	std::vector<std::uint8_t> ciphertext(plaintext.size() + 16);
	std::array<std::uint8_t, 16> tag{};
	int len = 0;
	int ciphertext_len = 0;

	std::unique_ptr<EVP_CIPHER_CTX, decltype(&EVP_CIPHER_CTX_free)> ctx(EVP_CIPHER_CTX_new(), EVP_CIPHER_CTX_free);
	if (!ctx) throw openssl_error("aes_context_failed");
	if (EVP_EncryptInit_ex(ctx.get(), EVP_aes_256_gcm(), nullptr, nullptr, nullptr) != 1) throw openssl_error("aes_init_failed");
	if (EVP_CIPHER_CTX_ctrl(ctx.get(), EVP_CTRL_GCM_SET_IVLEN, static_cast<int>(iv.size()), nullptr) != 1) throw openssl_error("aes_iv_failed");
	if (EVP_EncryptInit_ex(ctx.get(), nullptr, nullptr, key.data(), iv.data()) != 1) throw openssl_error("aes_key_failed");
	if (!aad.empty() && EVP_EncryptUpdate(ctx.get(), nullptr, &len,
		reinterpret_cast<const unsigned char*>(aad.data()), static_cast<int>(aad.size())) != 1) {
		throw openssl_error("aes_aad_failed");
	}
	len = 0;
	if (!plaintext.empty() && EVP_EncryptUpdate(ctx.get(), ciphertext.data(), &len,
		plaintext.data(), static_cast<int>(plaintext.size())) != 1) throw openssl_error("aes_encrypt_failed");
	ciphertext_len = len;
	if (EVP_EncryptFinal_ex(ctx.get(), ciphertext.data() + len, &len) != 1) throw openssl_error("aes_final_failed");
	ciphertext_len += len;
	if (EVP_CIPHER_CTX_ctrl(ctx.get(), EVP_CTRL_GCM_GET_TAG, static_cast<int>(tag.size()), tag.data()) != 1) throw openssl_error("aes_tag_failed");
	ciphertext.resize(ciphertext_len);

	return Json{
		{"alg", "X25519-A256GCM"},
			{"iv", base64_encode(iv)},
			{"ciphertext", base64_encode(ciphertext)},
			{"tag", base64_encode(std::vector<std::uint8_t>(tag.begin(), tag.end()))}
	};
}

Json decrypt_json(const std::vector<std::uint8_t>& key, const Json& envelope) {
	const auto plaintext = decrypt_bytes(key, envelope);
	return Json::parse(std::string(reinterpret_cast<const char*>(plaintext.data()), plaintext.size()));
}

std::vector<std::uint8_t> decrypt_bytes(const std::vector<std::uint8_t>& key,
	const Json& envelope, const std::string& aad) {
	if (key.size() != 32) throw std::runtime_error("aes_key_must_be_32_bytes");
	if (!envelope.is_object() || envelope.value("alg", "") != "X25519-A256GCM" ||
		!envelope.contains("iv") || !envelope["iv"].is_string() ||
		!envelope.contains("ciphertext") || !envelope["ciphertext"].is_string() ||
		!envelope.contains("tag") || !envelope["tag"].is_string()) {
		throw std::runtime_error("invalid_envelope");
	}
	if (envelope["ciphertext"].get_ref<const std::string&>().size() >
		((kMaxCiphertextBytes + 2) / 3) * 4 + 4) {
		throw std::runtime_error("ciphertext_too_large");
	}
	const auto iv = base64_decode(envelope.at("iv").get<std::string>());
	const auto ciphertext = base64_decode(envelope.at("ciphertext").get<std::string>());
	const auto tag = base64_decode(envelope.at("tag").get<std::string>());
	if (iv.size() != 12 || tag.size() != 16 || ciphertext.size() > kMaxCiphertextBytes) {
		throw std::runtime_error("invalid_envelope");
	}
	std::vector<std::uint8_t> plaintext(ciphertext.size() + 16);
	int len = 0;
	int plaintext_len = 0;

	std::unique_ptr<EVP_CIPHER_CTX, decltype(&EVP_CIPHER_CTX_free)> ctx(EVP_CIPHER_CTX_new(), EVP_CIPHER_CTX_free);
	if (!ctx) throw openssl_error("aes_context_failed");
	if (EVP_DecryptInit_ex(ctx.get(), EVP_aes_256_gcm(), nullptr, nullptr, nullptr) != 1) throw openssl_error("aes_init_failed");
	if (EVP_CIPHER_CTX_ctrl(ctx.get(), EVP_CTRL_GCM_SET_IVLEN, static_cast<int>(iv.size()), nullptr) != 1) throw openssl_error("aes_iv_failed");
	if (EVP_DecryptInit_ex(ctx.get(), nullptr, nullptr, key.data(), iv.data()) != 1) throw openssl_error("aes_key_failed");
	if (!aad.empty() && EVP_DecryptUpdate(ctx.get(), nullptr, &len,
		reinterpret_cast<const unsigned char*>(aad.data()), static_cast<int>(aad.size())) != 1) {
		throw openssl_error("aes_aad_failed");
	}
	len = 0;
	if (!ciphertext.empty() && EVP_DecryptUpdate(ctx.get(), plaintext.data(), &len,
		ciphertext.data(), static_cast<int>(ciphertext.size())) != 1) throw openssl_error("aes_decrypt_failed");
	plaintext_len = len;
	if (EVP_CIPHER_CTX_ctrl(ctx.get(), EVP_CTRL_GCM_SET_TAG, static_cast<int>(tag.size()), const_cast<std::uint8_t*>(tag.data())) != 1) throw openssl_error("aes_tag_failed");
	if (EVP_DecryptFinal_ex(ctx.get(), plaintext.data() + len, &len) != 1) throw std::runtime_error("decrypt_auth_failed");
	plaintext_len += len;
	plaintext.resize(plaintext_len);
	return plaintext;
}

}
