#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace mist {

std::string base64_encode(const std::vector<std::uint8_t>& bytes);
std::vector<std::uint8_t> base64_decode(const std::string& text);
std::string base64url_encode(const std::vector<std::uint8_t>& bytes);

}
