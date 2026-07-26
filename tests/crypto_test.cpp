#include "mist/base64.h"
#include "mist/crypto.h"

#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

void require(bool condition, const std::string& message) {
	if (!condition) throw std::runtime_error(message);
}

}

int main() {
	try {
		const std::vector<std::uint8_t> bytes{0, 1, 2, 127, 128, 254, 255};
		require(mist::base64_decode(mist::base64_encode(bytes)) == bytes, "base64_roundtrip_failed");
		require(mist::base64_decode(mist::base64url_encode(bytes)) == bytes, "base64url_roundtrip_failed");

		auto alice = mist::createx25519keypair();
		auto bob = mist::createx25519keypair();
		const auto alice_key = mist::derive_aes_key(alice.private_key.get(), bob.public_key_base64);
		const auto bob_key = mist::derive_aes_key(bob.private_key.get(), alice.public_key_base64);
		require(alice_key == bob_key, "x25519_key_mismatch");

		const mist::Json payload{{"text", "mist-test"}, {"burn_after_read", true}};
		const mist::Json envelope = mist::encrypt_json(alice_key, payload);
		require(mist::decrypt_json(bob_key, envelope) == payload, "aes_gcm_roundtrip_failed");

		mist::Json tampered = envelope;
		std::string ciphertext = tampered["ciphertext"].get<std::string>();
		require(!ciphertext.empty(), "ciphertext_empty");
		ciphertext.front() = ciphertext.front() == 'A' ? 'B' : 'A';
		tampered["ciphertext"] = ciphertext;
		bool rejected = false;
		try {
			static_cast<void>(mist::decrypt_json(bob_key, tampered));
		}
		catch (...) {
			rejected = true;
		}
		require(rejected, "tampered_ciphertext_accepted");

		std::cout << "crypto tests passed\n";
		return 0;
	}
	catch (const std::exception& error) {
		std::cerr << error.what() << '\n';
		return 1;
	}
}
