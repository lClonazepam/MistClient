#include "mist/totp.h"

#include "mist/crypto.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <iomanip>
#include <sstream>
#include <stdexcept>

#include <openssl/crypto.h>
#include <openssl/hmac.h>

namespace mist {
namespace {

constexpr char kBase32Alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ234567";

int base32_value(char value) {
	if (value >= 'A' && value <= 'Z') return value - 'A';
	if (value >= 'a' && value <= 'z') return value - 'a';
	if (value >= '2' && value <= '7') return value - '2' + 26;
	return -1;
}

std::string urlencode(const std::string& value) {
	std::ostringstream output;
	output << std::uppercase << std::hex;
	for (const unsigned char ch : value) {
		if ((ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') ||
			(ch >= '0' && ch <= '9') || ch == '-' || ch == '_' || ch == '.' || ch == '~') {
			output << static_cast<char>(ch);
		}
		else {
			output << '%' << std::setw(2) << std::setfill('0') << static_cast<int>(ch);
		}
	}
	return output.str();
}

}

std::string base32_encode(const std::vector<std::uint8_t>& bytes) {
	std::string output;
	int buffer = 0;
	int bits = 0;
	for (const std::uint8_t byte : bytes) {
		buffer = (buffer << 8) | byte;
		bits += 8;
		while (bits >= 5) {
			bits -= 5;
			output.push_back(kBase32Alphabet[(buffer >> bits) & 31]);
		}
	}
	if (bits > 0) output.push_back(kBase32Alphabet[(buffer << (5 - bits)) & 31]);
	return output;
}

std::vector<std::uint8_t> base32_decode(const std::string& text) {
	std::vector<std::uint8_t> output;
	int buffer = 0;
	int bits = 0;
	for (const char ch : text) {
		if (ch == '=' || std::isspace(static_cast<unsigned char>(ch))) continue;
		const int value = base32_value(ch);
		if (value < 0) throw std::runtime_error("invalid_base32");
		buffer = (buffer << 5) | value;
		bits += 5;
		if (bits >= 8) {
			bits -= 8;
			output.push_back(static_cast<std::uint8_t>((buffer >> bits) & 0xff));
		}
	}
	return output;
}

TotpBinding create_totp_binding() {
	const auto secret = randombytes(20);
	const std::string prefix_source = base32_encode(randombytes(3));
	return TotpBinding{prefix_source.substr(0, 4), base32_encode(secret), false};
}

std::string totpcode(const std::string& secret_base32, std::int64_t unix_seconds, int digits, int period) {
	if (digits < 6 || digits > 8 || period <= 0) throw std::runtime_error("invalid_totp_parameters");
	const auto secret = base32_decode(secret_base32);
	const std::uint64_t counter = static_cast<std::uint64_t>(unix_seconds / period);
	std::array<unsigned char, 8> message{};
	for (int i = 7; i >= 0; --i) message[7 - i] = static_cast<unsigned char>((counter >> (i * 8)) & 0xff);

	std::array<unsigned char, EVP_MAX_MD_SIZE> digest{};
	unsigned int digest_size = 0;
	if (!HMAC(EVP_sha1(), secret.data(), static_cast<int>(secret.size()),
		message.data(), message.size(), digest.data(), &digest_size)) {
		throw std::runtime_error("totp_hmac_failed");
	}
	const int offset = digest[digest_size - 1] & 0x0f;
	const std::uint32_t binary =
		(static_cast<std::uint32_t>(digest[offset] & 0x7f) << 24) |
		(static_cast<std::uint32_t>(digest[offset + 1]) << 16) |
		(static_cast<std::uint32_t>(digest[offset + 2]) << 8) |
		static_cast<std::uint32_t>(digest[offset + 3]);
	std::uint32_t divisor = 1;
	for (int i = 0; i < digits; ++i) divisor *= 10;
	std::ostringstream output;
	output << std::setw(digits) << std::setfill('0') << binary % divisor;
	return output.str();
}

bool verify_totp_code(const std::string& secret_base32, const std::string& code,
	std::int64_t unix_seconds, int window) {
	std::string normalized;
	normalized.reserve(code.size());
	for (const unsigned char ch : code) {
		if (std::isdigit(ch)) {
			normalized.push_back(static_cast<char>(ch));
		}
		else if (std::isspace(ch) || ch == '-') {
			continue;
		}
		else {
			return false;
		}
	}
	if (normalized.size() != 6 || window < 0) {
		return false;
	}
	for (int offset = -window; offset <= window; ++offset) {
		const std::string expected = totpcode(secret_base32, unix_seconds + offset * 30);
		if (expected.size() == normalized.size() &&
			CRYPTO_memcmp(expected.data(), normalized.data(), normalized.size()) == 0) return true;
	}
	return false;
}

std::string totp_identity(const TotpBinding& binding, std::int64_t unix_seconds) {
	return "MIST-" + binding.prefix + "-" + totpcode(binding.secret_base32, unix_seconds);
}

std::string totp_identity(const TotpBinding& binding, std::int64_t unix_seconds, char rotation_suffix) {
	const auto value = static_cast<unsigned char>(rotation_suffix);
	if (!std::isalnum(value)) throw std::runtime_error("invalid_rotation_suffix");
	return totp_identity(binding, unix_seconds) + "-" + static_cast<char>(std::toupper(value));
}

bool validtotpidentity(const std::string& identity) {
	if ((identity.size() != 16 && identity.size() != 18) ||
		identity.compare(0, 5, "MIST-") != 0 || identity[9] != '-') return false;
	for (std::size_t i = 5; i < 9; ++i) {
		if (base32_value(identity[i]) < 0) return false;
	}
	if (!std::all_of(identity.begin() + 10, identity.begin() + 16,
		[](unsigned char ch) { return std::isdigit(ch); })) return false;
	return identity.size() == 16 ||
		(identity[16] == '-' && std::isalnum(static_cast<unsigned char>(identity[17])));
}

std::string totp_uri(const TotpBinding& binding) {
	const std::string account = "MIST-" + binding.prefix;
	return "otpauth://totp/" + urlencode("MIST:" + account) +
		"?secret=" + binding.secret_base32 +
		"&issuer=MIST&algorithm=SHA1&digits=6&period=30";
}

}
