#include "mist/file_transfer.h"
#include "mist/base64.h"

#include <httplib.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <map>
#include <mutex>
#include <regex>
#include <sstream>
#include <stdexcept>
#include <thread>
#include <tuple>

#include <openssl/evp.h>

#ifdef _WIN32
#include <winsock2.h>
#include <iphlpapi.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <sys/socket.h>
#endif

namespace mist {
namespace {

constexpr std::uint64_t kMaxFileSize = 4ULL * 1024 * 1024 * 1024;
constexpr std::uint64_t kChunkSize = 256 * 1024;
constexpr std::size_t kMaxTransfers = 8;
constexpr std::size_t kMaxEndpoints = 8;
constexpr std::size_t kMaxChunkResponse = 2 * 1024 * 1024;

std::int64_t now_ms() {
	return std::chrono::duration_cast<std::chrono::milliseconds>(
		std::chrono::system_clock::now().time_since_epoch()).count();
}

bool constant_equal(const std::string& left, const std::string& right) {
	if (left.size() != right.size()) return false;
	unsigned char difference = 0;
	for (std::size_t i = 0; i < left.size(); ++i) {
		difference |= static_cast<unsigned char>(left[i] ^ right[i]);
	}
	return difference == 0;
}

std::string sha256_file(const std::filesystem::path& path) {
	std::ifstream input(path, std::ios::binary);
	if (!input) throw std::runtime_error("file_open_failed");
	std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)> context(EVP_MD_CTX_new(), EVP_MD_CTX_free);
	if (!context || EVP_DigestInit_ex(context.get(), EVP_sha256(), nullptr) != 1) {
		throw std::runtime_error("file_hash_init_failed");
	}
	std::vector<char> buffer(1024 * 1024);
	while (input) {
		input.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
		const auto count = input.gcount();
		if (count > 0 && EVP_DigestUpdate(context.get(), buffer.data(), static_cast<std::size_t>(count)) != 1) {
			throw std::runtime_error("file_hash_failed");
		}
	}
	if (!input.eof()) throw std::runtime_error("file_read_failed");
	std::array<unsigned char, EVP_MAX_MD_SIZE> digest{};
	unsigned int length = 0;
	if (EVP_DigestFinal_ex(context.get(), digest.data(), &length) != 1) {
		throw std::runtime_error("file_hash_final_failed");
	}
	std::ostringstream result;
	for (unsigned int i = 0; i < length; ++i) {
		result << std::hex << std::setw(2) << std::setfill('0') << static_cast<int>(digest[i]);
	}
	return result.str();
}

struct LocalAddress {
	std::string value;
	bool ipv6 = false;
};

std::vector<LocalAddress> local_ip_addresses() {
	std::vector<LocalAddress> addresses;
#ifdef _WIN32
	ULONG size = 16 * 1024;
	std::vector<unsigned char> storage(size);
	auto* adapters = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(storage.data());
	ULONG result = GetAdaptersAddresses(AF_UNSPEC, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST |
		GAA_FLAG_SKIP_DNS_SERVER, nullptr, adapters, &size);
	if (result == ERROR_BUFFER_OVERFLOW) {
		storage.resize(size);
		adapters = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(storage.data());
		result = GetAdaptersAddresses(AF_UNSPEC, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST |
			GAA_FLAG_SKIP_DNS_SERVER, nullptr, adapters, &size);
	}
	if (result == NO_ERROR) {
		for (auto* adapter = adapters; adapter; adapter = adapter->Next) {
			if (adapter->OperStatus != IfOperStatusUp || adapter->IfType == IF_TYPE_SOFTWARE_LOOPBACK) continue;
			for (auto* item = adapter->FirstUnicastAddress; item; item = item->Next) {
				if (item->Address.lpSockaddr->sa_family == AF_INET) {
					char buffer[INET_ADDRSTRLEN]{};
					auto* address = reinterpret_cast<sockaddr_in*>(item->Address.lpSockaddr);
					if (inet_ntop(AF_INET, &address->sin_addr, buffer, sizeof(buffer))) addresses.push_back({buffer, false});
				}
				else if (item->Address.lpSockaddr->sa_family == AF_INET6) {
					char buffer[INET6_ADDRSTRLEN]{};
					auto* address = reinterpret_cast<sockaddr_in6*>(item->Address.lpSockaddr);
					if (inet_ntop(AF_INET6, &address->sin6_addr, buffer, sizeof(buffer))) addresses.push_back({buffer, true});
				}
			}
		}
	}
#else
	ifaddrs* interfaces = nullptr;
	if (getifaddrs(&interfaces) == 0) {
		for (auto* item = interfaces; item; item = item->ifa_next) {
			if (!item->ifa_addr || !(item->ifa_flags & IFF_UP) || (item->ifa_flags & IFF_LOOPBACK)) continue;
			if (item->ifa_addr->sa_family == AF_INET) {
				char buffer[INET_ADDRSTRLEN]{};
				auto* address = reinterpret_cast<sockaddr_in*>(item->ifa_addr);
				if (inet_ntop(AF_INET, &address->sin_addr, buffer, sizeof(buffer))) addresses.push_back({buffer, false});
			}
			else if (item->ifa_addr->sa_family == AF_INET6) {
				char buffer[INET6_ADDRSTRLEN]{};
				auto* address = reinterpret_cast<sockaddr_in6*>(item->ifa_addr);
				if (inet_ntop(AF_INET6, &address->sin6_addr, buffer, sizeof(buffer))) addresses.push_back({buffer, true});
			}
		}
		freeifaddrs(interfaces);
	}
#endif
	std::sort(addresses.begin(), addresses.end(), [](const LocalAddress& left, const LocalAddress& right) {
		return std::tie(left.ipv6, left.value) < std::tie(right.ipv6, right.value);
	});
	addresses.erase(std::unique(addresses.begin(), addresses.end(), [](const LocalAddress& left, const LocalAddress& right) {
		return left.ipv6 == right.ipv6 && left.value == right.value;
	}), addresses.end());
	return addresses;
}

std::string chunk_aad(const Json& offer, std::uint64_t index) {
	return "MIST-FILE-V1\n" + offer.at("transfer_id").get<std::string>() + "\n" +
		std::to_string(index) + "\n" + offer.at("sha256").get<std::string>();
}

std::filesystem::path available_path(const std::filesystem::path& directory, const std::string& name) {
	const std::filesystem::path requested = directory / std::filesystem::u8path(name);
	auto requested_part = requested;
	requested_part += ".part";
	// Do not be clever and overwrite someone's file. The .part check is the annoying bit that saves real users.
	if (!std::filesystem::exists(requested) && !std::filesystem::exists(requested_part)) return requested;
	const auto stem = requested.stem().u8string();
	const auto extension = requested.extension().u8string();
	for (int index = 1; index < 10000; ++index) {
		const auto candidate = directory / std::filesystem::u8path(stem + " (" + std::to_string(index) + ")" + extension);
		auto candidate_part = candidate;
		candidate_part += ".part";
		if (!std::filesystem::exists(candidate) && !std::filesystem::exists(candidate_part)) return candidate;
	}
	throw std::runtime_error("destination_name_unavailable");
}

struct Endpoint {
	std::string host;
	int port = 0;
	bool ipv6 = false;
};

Endpoint parse_endpoint(const std::string& value) {
	static const std::regex ipv4_pattern(R"(^http://([0-9.]+):([0-9]{1,5})$)");
	static const std::regex ipv6_pattern(R"(^http://\[([0-9A-Fa-f:.]+)\]:([0-9]{1,5})$)");
	std::smatch match;
	const bool ipv6 = std::regex_match(value, match, ipv6_pattern);
	if (!ipv6 && !std::regex_match(value, match, ipv4_pattern)) throw std::runtime_error("invalid_transfer_endpoint");
	const int port = std::stoi(match[2].str());
	if (port < 1 || port > 65535) throw std::runtime_error("invalid_transfer_endpoint");
	const std::string host = match[1].str();
	if (ipv6) {
		in6_addr address{};
		if (inet_pton(AF_INET6, host.c_str(), &address) != 1) throw std::runtime_error("invalid_transfer_endpoint");
		const auto first = address.s6_addr[0];
		const auto second = address.s6_addr[1];
		bool all_zero = true;
		for (const auto byte : address.s6_addr) all_zero = all_zero && byte == 0;
		if (all_zero || (address.s6_addr[15] == 1 && std::all_of(address.s6_addr, address.s6_addr + 15,
			[](unsigned char byte) { return byte == 0; })) ||
			first == 0xff || (first == 0xfe && (second & 0xc0) == 0x80)) {
			throw std::runtime_error("unsafe_transfer_endpoint");
		}
		return {host, port, true};
	}
	in_addr address{};
	if (inet_pton(AF_INET, host.c_str(), &address) != 1) throw std::runtime_error("invalid_transfer_endpoint");
	const std::uint32_t ipv4 = ntohl(address.s_addr);
	const std::uint8_t first = static_cast<std::uint8_t>(ipv4 >> 24);
	const std::uint8_t second = static_cast<std::uint8_t>((ipv4 >> 16) & 0xff);
	// Loopback/link-local/multicast are rejected on received offers to avoid turning peer fetches into an SSRF gadget.
	if (first == 0 || first == 127 || (first == 169 && second == 254) || first >= 224 || ipv4 == 0xffffffffU) {
		throw std::runtime_error("unsafe_transfer_endpoint");
	}
	return {host, port, false};
}

}

std::string sanitize_file_name(const std::string& name) {
	std::string result = std::filesystem::u8path(name).filename().u8string();
	for (char& character : result) {
		const auto value = static_cast<unsigned char>(character);
		if (value < 32 || character == '<' || character == '>' || character == ':' ||
			character == '"' || character == '/' || character == '\\' || character == '|' ||
			character == '?' || character == '*') character = '_';
	}
	while (!result.empty() && (result.back() == ' ' || result.back() == '.')) result.pop_back();
	if (result.empty() || result == "." || result == "..") result = "MIST file";
	if (result.size() > 240) throw std::runtime_error("file_name_too_long");
	std::string stem = std::filesystem::u8path(result).stem().u8string();
	std::transform(stem.begin(), stem.end(), stem.begin(),
		[](unsigned char character) { return static_cast<char>(std::toupper(character)); });
	static const std::regex reserved(R"(^(CON|PRN|AUX|NUL|COM[1-9]|LPT[1-9])$)");
	if (std::regex_match(stem, reserved)) result.insert(result.begin(), '_');
	return result;
}

void validate_file_offer(const Json& offer) {
	if (!offer.is_object() || offer.value("kind", "") != "file_offer" || offer.value("version", 0) != 1) {
		throw std::runtime_error("invalid_file_offer");
	}
	const std::string transfer_id = offer.value("transfer_id", "");
	const std::string token = offer.value("token", "");
	const std::string hash = offer.value("sha256", "");
	const std::string name = offer.value("name", "");
	const auto size = offer.value("size", kMaxFileSize + 1);
	const auto chunk_size = offer.value("chunk_size", 0ULL);
	const auto chunk_count = offer.value("chunk_count", 0ULL);
	const auto expires_at = offer.value("expires_at", 0LL);
	bool valid_token = false;
	try { valid_token = base64_decode(token).size() == 32; }
	catch (...) {}
	if (!std::regex_match(transfer_id, std::regex("[A-Za-z0-9_-]{20,128}")) || !valid_token) {
		throw std::runtime_error("invalid_file_identity");
	}
	if (sanitize_file_name(name) != name || size > kMaxFileSize || chunk_size < 64 * 1024 || chunk_size > 1024 * 1024) {
		throw std::runtime_error("invalid_file_metadata");
	}
	const std::uint64_t expected_count = size == 0 ? 0 : (size + chunk_size - 1) / chunk_size;
	if (chunk_count != expected_count || !std::regex_match(hash, std::regex("[0-9a-f]{64}"))) {
		throw std::runtime_error("invalid_file_integrity_metadata");
	}
	if (expires_at <= now_ms() || expires_at > now_ms() + 24LL * 60 * 60 * 1000) {
		throw std::runtime_error("file_offer_expired");
	}
	const bool has_relay = offer.contains("relay") && offer["relay"].is_object() &&
		offer["relay"].value("mode", "") == "server" &&
		offer["relay"].value("transfer_id", transfer_id) == transfer_id;
	if (offer.contains("relay") && !has_relay) throw std::runtime_error("invalid_transfer_relay");
	if (!offer.contains("endpoints") || !offer["endpoints"].is_array() ||
		offer["endpoints"].size() > kMaxEndpoints) {
		throw std::runtime_error("invalid_transfer_endpoints");
	}
	if (offer["endpoints"].empty() && !has_relay) throw std::runtime_error("invalid_transfer_endpoints");
	for (const auto& endpoint : offer["endpoints"]) {
		if (!endpoint.is_string()) throw std::runtime_error("invalid_transfer_endpoint");
		parse_endpoint(endpoint.get<std::string>());
	}
}

class FileTransferManager::Impl {
public:
	struct Transfer {
		std::filesystem::path path;
		std::string token;
		std::string hash;
		std::vector<std::uint8_t> key;
		std::uint64_t size = 0;
		std::uint64_t chunk_size = 0;
		std::int64_t expires_at = 0;
	};

	Impl() {
		server_.set_payload_max_length(2 * 1024 * 1024);
		server_.Get(R"(/mist/v1/transfers/([A-Za-z0-9_-]+)/chunks/([0-9]{1,10}))",
			[this](const httplib::Request& request, httplib::Response& response) { serve_chunk(request, response); });
	}

	~Impl() { stop(); }

	void ensure_server() {
		std::lock_guard<std::mutex> lock(server_mutex_);
		if (port_ > 0) return;
		port_ = server_.bind_to_any_port("0.0.0.0");
		if (port_ <= 0) throw std::runtime_error("p2p_listen_failed");
		server_thread_ = std::thread([this] { server_.listen_after_bind(); });
	}

	void stop() {
		cancel_generation_.fetch_add(1);
		{
			std::lock_guard<std::mutex> lock(server_mutex_);
			server_.stop();
		}
		if (server_thread_.joinable()) server_thread_.join();
		std::lock_guard<std::mutex> lock(transfers_mutex_);
		transfers_.clear();
		port_ = 0;
	}

	void serve_chunk(const httplib::Request& request, httplib::Response& response) {
		const std::string transfer_id = request.matches[1].str();
		const std::string authorization = request.get_header_value("Authorization");
		Transfer transfer;
		{
			std::lock_guard<std::mutex> lock(transfers_mutex_);
			const auto found = transfers_.find(transfer_id);
			if (found == transfers_.end()) {
				response.status = 404;
				return;
			}
			transfer = found->second;
		}
		if (!constant_equal(authorization, "Bearer " + transfer.token)) {
			response.status = 401;
			return;
		}
		if (transfer.expires_at <= now_ms()) {
			response.status = 410;
			return;
		}
		const std::uint64_t index = std::stoull(request.matches[2].str());
		const std::uint64_t count = transfer.size == 0 ? 0 : (transfer.size + transfer.chunk_size - 1) / transfer.chunk_size;
		if (index >= count) {
			response.status = 416;
			return;
		}
		if (!std::filesystem::exists(transfer.path) || std::filesystem::file_size(transfer.path) != transfer.size) {
			response.status = 409;
			return;
		}
		const std::uint64_t offset = index * transfer.chunk_size;
		const std::uint64_t wanted = std::min(transfer.chunk_size, transfer.size - offset);
		std::ifstream input(transfer.path, std::ios::binary);
		if (!input) {
			response.status = 500;
			return;
		}
		input.seekg(static_cast<std::streamoff>(offset));
		std::vector<std::uint8_t> bytes(static_cast<std::size_t>(wanted));
		input.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
		if (input.gcount() != static_cast<std::streamsize>(bytes.size())) {
			response.status = 500;
			return;
		}
		Json identity{{"transfer_id", transfer_id}, {"sha256", transfer.hash}};
		const Json envelope = encrypt_bytes(transfer.key, bytes, chunk_aad(identity, index));
		response.set_content(envelope.dump(), "application/json");
		response.set_header("Cache-Control", "no-store");
	}

	std::mutex server_mutex_;
	std::mutex transfers_mutex_;
	httplib::Server server_;
	std::thread server_thread_;
	std::map<std::string, Transfer> transfers_;
	std::atomic<std::uint64_t> cancel_generation_{0};
	int port_ = 0;
};

FileTransferManager::FileTransferManager() : impl_(std::make_unique<Impl>()) {}
FileTransferManager::~FileTransferManager() = default;

Json FileTransferManager::provide(const std::string& file_path, const std::vector<std::uint8_t>& session_key,
	std::int64_t session_expires_at) {
	const auto path = std::filesystem::absolute(std::filesystem::u8path(file_path));
	if (!std::filesystem::is_regular_file(path)) throw std::runtime_error("file_not_found");
	const auto size = std::filesystem::file_size(path);
	if (size > kMaxFileSize) throw std::runtime_error("file_too_large");
	if (session_key.size() != 32) throw std::runtime_error("invalid_session_key");
	impl_->ensure_server();
	const std::string transfer_id = randombase64url(24);
	const std::string token = randombase64url(32);
	const std::string hash = sha256_file(path);
	const std::int64_t maximum_expiry = now_ms() + 30LL * 60 * 1000;
	const std::int64_t expires_at = session_expires_at > now_ms()
		? std::min(maximum_expiry, session_expires_at) : maximum_expiry;
	{
		std::lock_guard<std::mutex> lock(impl_->transfers_mutex_);
		for (auto item = impl_->transfers_.begin(); item != impl_->transfers_.end();) {
			if (item->second.expires_at <= now_ms()) item = impl_->transfers_.erase(item);
			else ++item;
		}
		if (impl_->transfers_.size() >= kMaxTransfers) throw std::runtime_error("too_many_active_transfers");
		impl_->transfers_[transfer_id] = {path, token, hash, session_key, size, kChunkSize, expires_at};
	}
	Json endpoints = Json::array();
	for (const auto& address : local_ip_addresses()) {
		const std::string endpoint = address.ipv6
			? "http://[" + address.value + "]:" + std::to_string(impl_->port_)
			: "http://" + address.value + ":" + std::to_string(impl_->port_);
		try {
			parse_endpoint(endpoint);
			if (endpoints.size() < kMaxEndpoints) endpoints.push_back(endpoint);
		}
		catch (...) {}
	}
	return Json{
		{"kind", "file_offer"}, {"version", 1}, {"transfer_id", transfer_id},
		{"name", sanitize_file_name(path.filename().u8string())}, {"size", size}, {"sha256", hash},
		{"chunk_size", kChunkSize}, {"chunk_count", size == 0 ? 0 : (size + kChunkSize - 1) / kChunkSize},
		{"expires_at", expires_at}, {"endpoints", endpoints}, {"token", token}
	};
}

Json FileTransferManager::relay_chunk(const std::string& transfer_id, std::uint64_t index) {
	Impl::Transfer transfer;
	{
		std::lock_guard<std::mutex> lock(impl_->transfers_mutex_);
		const auto found = impl_->transfers_.find(transfer_id);
		if (found == impl_->transfers_.end()) throw std::runtime_error("transfer_not_found");
		transfer = found->second;
	}
	if (transfer.expires_at <= now_ms()) throw std::runtime_error("file_offer_expired");
	const std::uint64_t count = transfer.size == 0 ? 0 : (transfer.size + transfer.chunk_size - 1) / transfer.chunk_size;
	if (index >= count) throw std::runtime_error("chunk_out_of_range");
	const std::uint64_t offset = index * transfer.chunk_size;
	const std::uint64_t wanted = std::min(transfer.chunk_size, transfer.size - offset);
	std::ifstream input(transfer.path, std::ios::binary);
	if (!input) throw std::runtime_error("file_open_failed");
	input.seekg(static_cast<std::streamoff>(offset));
	std::vector<std::uint8_t> bytes(static_cast<std::size_t>(wanted));
	input.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
	if (input.gcount() != static_cast<std::streamsize>(bytes.size())) throw std::runtime_error("file_read_failed");
	Json identity{{"transfer_id", transfer_id}, {"sha256", transfer.hash}};
	return encrypt_bytes(transfer.key, bytes, chunk_aad(identity, index));
}

Json FileTransferManager::download(const Json& offer, const std::vector<std::uint8_t>& session_key,
	const std::string& destination_directory, TransferProgress progress, RelayChunkFetcher relay_fetcher) {
	validate_file_offer(offer);
	if (session_key.size() != 32) throw std::runtime_error("invalid_session_key");
	const auto directory = std::filesystem::absolute(std::filesystem::u8path(destination_directory));
	if (!std::filesystem::is_directory(directory)) throw std::runtime_error("destination_not_found");
	const auto destination = available_path(directory, offer.at("name").get<std::string>());
	auto partial = destination;
	partial += ".part";
	std::ofstream output(partial, std::ios::binary | std::ios::trunc);
	if (!output) throw std::runtime_error("destination_open_failed");

	const auto size = offer.at("size").get<std::uint64_t>();
	const auto count = offer.at("chunk_count").get<std::uint64_t>();
	const auto& endpoints = offer.at("endpoints");
	std::size_t preferred_endpoint = endpoints.size();
	bool relay_only = endpoints.empty();
	const auto cancel_generation = impl_->cancel_generation_.load();
	std::uint64_t written = 0;
	try {
		for (std::uint64_t index = 0; index < count; ++index) {
			if (impl_->cancel_generation_.load() != cancel_generation) throw std::runtime_error("file_transfer_cancelled");
			bool received = false;
			std::string last_error = "p2p_peer_unreachable";
			const auto write_chunk = [&](const Json& envelope) {
				const auto bytes = decrypt_bytes(session_key, envelope, chunk_aad(offer, index));
				const auto expected = std::min(offer.at("chunk_size").get<std::uint64_t>(), size - written);
				if (bytes.size() != expected) throw std::runtime_error("chunk_size_mismatch");
				output.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
				if (!output) throw std::runtime_error("destination_write_failed");
				written += bytes.size();
				if (progress) progress(written, size);
			};
			for (std::size_t attempt = 0; !relay_only && attempt < endpoints.size(); ++attempt) {
				try {
					// Once one peer address works, keep leaning on it; hotspot/VPN address order can be pure chaos.
					const std::size_t endpoint_index = preferred_endpoint < endpoints.size()
						? (preferred_endpoint + attempt) % endpoints.size() : attempt;
					const auto& endpoint_value = endpoints[endpoint_index];
					const Endpoint endpoint = parse_endpoint(endpoint_value.get<std::string>());
					httplib::Client client(endpoint.host, endpoint.port);
					client.set_connection_timeout(2, 0);
					client.set_read_timeout(15, 0);
					const std::string path = "/mist/v1/transfers/" + offer.at("transfer_id").get<std::string>() +
						"/chunks/" + std::to_string(index);
					auto response = client.Get(path, httplib::Headers{{"Authorization", "Bearer " + offer.at("token").get<std::string>()}});
					if (!response) throw std::runtime_error("peer_connection_failed");
					if (response->status != 200) throw std::runtime_error("peer_response_" + std::to_string(response->status));
					if (response->body.size() > kMaxChunkResponse ||
						response->get_header_value("Content-Type").find("application/json") != 0) {
						throw std::runtime_error("peer_response_invalid");
					}
					write_chunk(Json::parse(response->body));
					received = true;
					preferred_endpoint = endpoint_index;
					break;
				}
				catch (const std::exception& error) {
					last_error = error.what();
				}
			}
			if (!received && relay_fetcher) {
				try {
					write_chunk(relay_fetcher(index));
					relay_only = true;
					received = true;
				}
				catch (const std::exception& error) {
					last_error = error.what();
				}
			}
			if (!received) throw std::runtime_error(last_error);
		}
		output.close();
		if (written != size || sha256_file(partial) != offer.at("sha256").get<std::string>()) {
			throw std::runtime_error("file_integrity_failed");
		}
		std::filesystem::rename(partial, destination);
	}
	catch (...) {
		output.close();
		std::error_code ignored;
		std::filesystem::remove(partial, ignored);
		throw;
	}
	if (progress) progress(size, size);
	return Json{{"status", "complete"}, {"path", destination.u8string()}, {"size", size},
		{"sha256", offer.at("sha256")}};
}

void FileTransferManager::cancel(const std::string& transfer_id) {
	std::lock_guard<std::mutex> lock(impl_->transfers_mutex_);
	impl_->transfers_.erase(transfer_id);
}

void FileTransferManager::stop() {
	impl_->stop();
}

}
