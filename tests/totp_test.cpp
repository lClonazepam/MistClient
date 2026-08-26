#include "mist/totp.h"

#include <iostream>
#include <stdexcept>
#include <string>

namespace {

void require(bool condition, const std::string& message) {
	if (!condition) throw std::runtime_error(message);
}

}

int main() {
	try {
		const std::string secret = "GEZDGNBVGY3TQOJQGEZDGNBVGY3TQOJQ";
		require(mist::totpcode(secret, 59, 8) == "94287082", "rfc_vector_59_failed");
		require(mist::totpcode(secret, 1111111109, 8) == "07081804", "rfc_vector_1111111109_failed");
		require(mist::totpcode(secret, 1234567890, 8) == "89005924", "rfc_vector_1234567890_failed");

		mist::TotpBinding binding{"AB7K", secret, true};
		const auto code = mist::totpcode(secret, 1234567890);
		require(code.size() == 6, "six_digit_code_required");
		require(mist::verify_totp_code(secret, code, 1234567890), "totp_verify_failed");
		require(mist::verify_totp_code(secret, code.substr(0, 3) + "-" + code.substr(3), 1234567890),
			"totp_formatted_verify_failed");
		require(mist::verify_totp_code(secret, code, 1234567890 + 60, 2), "totp_binding_window_failed");
		require(!mist::verify_totp_code(secret, code, 1234567890 + 90, 2), "totp_far_window_accepted");
		require(mist::validtotpidentity(mist::totp_identity(binding, 1234567890)), "identity_format_failed");
		require(mist::totp_identity(binding, 1234567890, 'g') == "MIST-AB7K-005924-G",
			"rotating_identity_format_failed");
		require(mist::validtotpidentity(mist::totp_identity(binding, 1234567890, 'G')),
			"rotating_identity_validation_failed");
		require(!mist::validtotpidentity("MIST-AB7K-005924-!"), "invalid_suffix_accepted");

		const std::string uri = mist::totp_uri(binding);
		require(uri.find("otpauth://totp/MIST%3AMIST-AB7K") == 0, "otpauth_label_failed");
		require(uri.find("algorithm=SHA1&digits=6&period=30") != std::string::npos, "otpauth_parameters_failed");
		std::cout << "totp tests passed\n";
		return 0;
	}
	catch (const std::exception& error) {
		std::cerr << error.what() << '\n';
		return 1;
	}
}
