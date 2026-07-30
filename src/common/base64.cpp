#include "mist/base64.h"

#include <array>
#include <stdexcept>

namespace mist {
namespace {

const char kAlphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

int decodechar(char c) {
	if (c >= 'A' && c <= 'Z') return c - 'A';
	if (c >= 'a' && c <= 'z') return c - 'a' + 26;
	if (c >= '0' && c <= '9') return c - '0' + 52;
	if (c == '+') return 62;
	if (c == '/') return 63;
	return -1;
}

}

std::string base64_encode(const std::vector<std::uint8_t>& bytes) {
	std::string out;
	out.reserve(((bytes.size() + 2) / 3) * 4);
	for (std::size_t i = 0; i < bytes.size(); i += 3) {
		const std::uint32_t b0 = bytes[i];
		const std::uint32_t b1 = i + 1 < bytes.size() ? bytes[i + 1] : 0;
		const std::uint32_t b2 = i + 2 < bytes.size() ? bytes[i + 2] : 0;
		const std::uint32_t triple = (b0 << 16) | (b1 << 8) | b2;
		out.push_back(kAlphabet[(triple >> 18) & 0x3f]);
		out.push_back(kAlphabet[(triple >> 12) & 0x3f]);
		out.push_back(i + 1 < bytes.size() ? kAlphabet[(triple >> 6) & 0x3f] : '=');
		out.push_back(i + 2 < bytes.size() ? kAlphabet[triple & 0x3f] : '=');
	}
	return out;
}

std::vector<std::uint8_t> base64_decode(const std::string& text) {
	std::string normalized = text;
	for (char& c : normalized) {
		if (c == '-') c = '+';
		if (c == '_') c = '/';
	}
	while (normalized.size() % 4 != 0) normalized.push_back('=');

	std::vector<std::uint8_t> out;
	out.reserve((normalized.size() / 4) * 3);
	for (std::size_t i = 0; i < normalized.size(); i += 4) {
		const int a = decodechar(normalized[i]);
		const int b = decodechar(normalized[i + 1]);
		const int c = normalized[i + 2] == '=' ? 0 : decodechar(normalized[i + 2]);
		const int d = normalized[i + 3] == '=' ? 0 : decodechar(normalized[i + 3]);
		if (a < 0 || b < 0 || c < 0 || d < 0) throw std::runtime_error("invalid_base64");
		const std::uint32_t triple = (static_cast<std::uint32_t>(a) << 18) |
			(static_cast<std::uint32_t>(b) << 12) |
			(static_cast<std::uint32_t>(c) << 6) |
			static_cast<std::uint32_t>(d);
		out.push_back((triple >> 16) & 0xff);
		if (normalized[i + 2] != '=') out.push_back((triple >> 8) & 0xff);
		if (normalized[i + 3] != '=') out.push_back(triple & 0xff);
	}
	return out;
}

std::string base64url_encode(const std::vector<std::uint8_t>& bytes) {
	std::string out = base64_encode(bytes);
	while (!out.empty() && out.back() == '=') out.pop_back();
	for (char& c : out) {
		if (c == '+') c = '-';
		if (c == '/') c = '_';
	}
	return out;
}

}
