#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace mist {

struct TotpBinding {
	std::string prefix;
	std::string secret_base32;
	bool confirmed = false;
};

std::string base32_encode(const std::vector<std::uint8_t>& bytes);
std::vector<std::uint8_t> base32_decode(const std::string& text);
TotpBinding create_totp_binding();
std::string totpcode(const std::string& secret_base32, std::int64_t unix_seconds, int digits = 6, int period = 30);
bool verify_totp_code(const std::string& secret_base32, const std::string& code, std::int64_t unix_seconds, int window = 1);
std::string totp_identity(const TotpBinding& binding, std::int64_t unix_seconds);
std::string totp_identity(const TotpBinding& binding, std::int64_t unix_seconds, char rotation_suffix);
bool validtotpidentity(const std::string& identity);
std::string totp_uri(const TotpBinding& binding);

}
