#include "mist/client.h"

#include "mist/base64.h"

#include <algorithm>
#include <chrono>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <optional>
#include <regex>
#include <sstream>
#include <stdexcept>
#include <utility>

#include <httplib.h>
#include <openssl/ssl.h>
#include <openssl/x509v3.h>

#ifdef _WIN32
#include <windows.h>
#include <wincrypt.h>
#else
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#endif

#ifdef __ANDROID__
#include <android/log.h>
#include <dirent.h>
#include <openssl/err.h>
#include <openssl/pem.h>
#include <openssl/x509_vfy.h>
#include <unistd.h>
#endif

#ifdef __APPLE__
#include <TargetConditionals.h>
#endif

namespace mist {
namespace {

#ifndef MIST_CLIENT_VERSION
#define MIST_CLIENT_VERSION "0.6.6"
#endif

constexpr const char* kUpdatePublicKey = "+JzZ+90h3g8N6D2KZhyAxqHzVuf2zngMQ2uYViyxhrQ=";
constexpr std::size_t kMaxUpdateBytes = 512ULL * 1024ULL * 1024ULL;

struct ProxyConfig {
	enum class Kind { Http, Socks5 };
	Kind kind = Kind::Http;
	std::string host;
	int port = -1;
	std::string username;
	std::string password;
};

struct HttpEndpoint {
	std::string scheme;
	std::string host;
	int port = 0;
};

struct HttpResponse {
	int status = 0;
	std::string body;
};

#ifdef __ANDROID__
X509_STORE* create_android_ca_store();
#endif

std::pair<std::string, std::string> split_server_url(const std::string& value) {
	const auto scheme = value.find("://");
	const auto path_start = value.find('/', scheme == std::string::npos ? 0 : scheme + 3);
	std::string origin = path_start == std::string::npos ? value : value.substr(0, path_start);
	std::string prefix = path_start == std::string::npos ? std::string{} : value.substr(path_start);
	if (origin.empty() || prefix.find_first_of("?#") != std::string::npos) {
		throw std::runtime_error("invalid_server_url");
	}
	while (prefix.size() > 1 && prefix.back() == '/') prefix.pop_back();
	if (prefix == "/") prefix.clear();
	return {std::move(origin), std::move(prefix)};
}

std::string lowercase(std::string value) {
	std::transform(value.begin(), value.end(), value.begin(), [](unsigned char ch) {
		return static_cast<char>(std::tolower(ch));
	});
	return value;
}

std::string trim_copy(std::string value) {
	const auto first = std::find_if_not(value.begin(), value.end(), [](unsigned char ch) {
		return std::isspace(ch) != 0;
	});
	const auto last = std::find_if_not(value.rbegin(), value.rend(), [](unsigned char ch) {
		return std::isspace(ch) != 0;
	}).base();
	if (first >= last) return {};
	return std::string(first, last);
}

std::optional<ProxyConfig> parse_proxy_url(std::string value) {
	value = trim_copy(std::move(value));
	if (value.empty()) return std::nullopt;
	std::string scheme;
	const auto scheme_pos = value.find("://");
	if (scheme_pos != std::string::npos) {
		scheme = lowercase(value.substr(0, scheme_pos));
		if (scheme != "http" && scheme != "https" && scheme != "socks5" && scheme != "socks5h") return std::nullopt;
		value.erase(0, scheme_pos + 3);
	}
	const auto path_pos = value.find_first_of("/?#");
	if (path_pos != std::string::npos) value.erase(path_pos);
	const auto at_pos = value.rfind('@');
	ProxyConfig proxy;
	if (scheme == "socks5" || scheme == "socks5h") proxy.kind = ProxyConfig::Kind::Socks5;
	if (at_pos != std::string::npos) {
		const std::string auth = value.substr(0, at_pos);
		value.erase(0, at_pos + 1);
		const auto colon = auth.find(':');
		proxy.username = colon == std::string::npos ? auth : auth.substr(0, colon);
		proxy.password = colon == std::string::npos ? std::string{} : auth.substr(colon + 1);
	}
	if (value.size() > 2 && value.front() == '[') {
		const auto end = value.find(']');
		if (end == std::string::npos || end + 2 > value.size() || value[end + 1] != ':') return std::nullopt;
		proxy.host = value.substr(1, end - 1);
		value.erase(0, end + 2);
	}
	else {
		const auto colon = value.rfind(':');
		if (colon == std::string::npos) return std::nullopt;
		proxy.host = value.substr(0, colon);
		value.erase(0, colon + 1);
	}
	if (proxy.host.empty() || value.empty()) return std::nullopt;
	try {
		const int port = std::stoi(value);
		if (port <= 0 || port > 65535) return std::nullopt;
		proxy.port = port;
	}
	catch (...) {
		return std::nullopt;
	}
	return proxy;
}

std::optional<HttpEndpoint> parse_origin_endpoint(const std::string& origin) {
	const auto scheme_end = origin.find("://");
	if (scheme_end == std::string::npos) return std::nullopt;
	HttpEndpoint endpoint;
	endpoint.scheme = lowercase(origin.substr(0, scheme_end));
	if (endpoint.scheme != "http" && endpoint.scheme != "https") return std::nullopt;
	std::string authority = origin.substr(scheme_end + 3);
	if (authority.empty() || authority.find_first_of("/?#") != std::string::npos) return std::nullopt;
	const auto at = authority.rfind('@');
	if (at != std::string::npos) authority.erase(0, at + 1);
	if (authority.size() > 2 && authority.front() == '[') {
		const auto end = authority.find(']');
		if (end == std::string::npos) return std::nullopt;
		endpoint.host = authority.substr(1, end - 1);
		if (end + 1 < authority.size()) {
			if (authority[end + 1] != ':') return std::nullopt;
			endpoint.port = std::stoi(authority.substr(end + 2));
		}
	}
	else {
		const auto colon = authority.rfind(':');
		if (colon != std::string::npos && authority.find(':') == colon) {
			endpoint.host = authority.substr(0, colon);
			endpoint.port = std::stoi(authority.substr(colon + 1));
		}
		else {
			endpoint.host = authority;
		}
	}
	if (endpoint.host.empty()) return std::nullopt;
	if (endpoint.port == 0) endpoint.port = endpoint.scheme == "https" ? 443 : 80;
	if (endpoint.port <= 0 || endpoint.port > 65535) return std::nullopt;
	return endpoint;
}

std::string normalize_server_url(std::string value) {
	value = trim_copy(std::move(value));
	if (value.empty()) throw std::runtime_error("server_url_empty");
	if (value.find("://") == std::string::npos) value = "http://" + value;
	auto endpoint = split_server_url(value);
	if (!parse_origin_endpoint(endpoint.first)) throw std::runtime_error("invalid_server_url");
	return endpoint.first + endpoint.second;
}

bool no_proxy_matches(const std::string& origin) {
	const char* raw = std::getenv("NO_PROXY");
	if (!raw) raw = std::getenv("no_proxy");
	if (!raw || !*raw) return false;
	std::string host = origin;
	const auto scheme = host.find("://");
	if (scheme != std::string::npos) host.erase(0, scheme + 3);
	const auto slash = host.find('/');
	if (slash != std::string::npos) host.erase(slash);
	const auto colon = host.rfind(':');
	if (colon != std::string::npos && host.find(']') == std::string::npos) host.erase(colon);
	host = lowercase(host);

	std::string list = raw;
	std::size_t start = 0;
	while (start <= list.size()) {
		const auto end = list.find(',', start);
		std::string item = trim_copy(list.substr(start, end == std::string::npos ? std::string::npos : end - start));
		item = lowercase(std::move(item));
		if (item == "*") return true;
		if (!item.empty()) {
			if (item.front() == '.') {
				if (host.size() >= item.size() && host.compare(host.size() - item.size(), item.size(), item) == 0) return true;
			}
			else if (host == item || (host.size() > item.size() &&
				host.compare(host.size() - item.size(), item.size(), item) == 0 &&
				host[host.size() - item.size() - 1] == '.')) {
				return true;
			}
		}
		if (end == std::string::npos) break;
		start = end + 1;
	}
	return false;
}

std::optional<ProxyConfig> configured_proxy(const std::string& origin) {
	const char* keys[] = {"MIST_PROXY_URL", "MIST_SYSTEM_PROXY_URL", "HTTPS_PROXY", "https_proxy", "HTTP_PROXY", "http_proxy", "ALL_PROXY", "all_proxy"};
	for (const char* key : keys) {
		const char* value = std::getenv(key);
		if (!value || !*value) continue;
		const std::string name = key;
		if (name != "MIST_PROXY_URL" && name != "MIST_SYSTEM_PROXY_URL" && no_proxy_matches(origin)) return std::nullopt;
		if (auto proxy = parse_proxy_url(value)) return proxy;
	}
	return std::nullopt;
}

std::optional<ProxyConfig> configured_http_proxy(const std::string& origin) {
	auto proxy = configured_proxy(origin);
	if (!proxy || proxy->kind != ProxyConfig::Kind::Http) return std::nullopt;
	return proxy;
}

ProxyConfig configured_tor_proxy() {
	const char* configured = std::getenv("MIST_TOR_PROXY_URL");
	if (configured && *configured) {
		if (auto proxy = parse_proxy_url(configured); proxy && proxy->kind == ProxyConfig::Kind::Socks5) return *proxy;
		throw std::runtime_error("tor_proxy_invalid");
	}
	ProxyConfig proxy;
	proxy.kind = ProxyConfig::Kind::Socks5;
	proxy.host = "127.0.0.1";
	proxy.port = 9050;
	return proxy;
}

bool send_all_socket(socket_t sock, const void* data, std::size_t size) {
	const auto* cursor = static_cast<const char*>(data);
	while (size > 0) {
		const auto sent = httplib::detail::send_socket(sock, cursor, size, CPPHTTPLIB_SEND_FLAGS);
		if (sent <= 0) return false;
		cursor += sent;
		size -= static_cast<std::size_t>(sent);
	}
	return true;
}

bool read_exact_socket(socket_t sock, void* data, std::size_t size) {
	auto* cursor = static_cast<char*>(data);
	while (size > 0) {
		const auto read = httplib::detail::read_socket(sock, cursor, size, CPPHTTPLIB_RECV_FLAGS);
		if (read <= 0) return false;
		cursor += read;
		size -= static_cast<std::size_t>(read);
	}
	return true;
}

socket_t connect_socks5(const ProxyConfig& proxy, const HttpEndpoint& target) {
	httplib::Error error = httplib::Error::Success;
	socket_t sock = httplib::detail::create_client_socket(
		proxy.host, std::string{}, proxy.port, AF_UNSPEC, true, false, nullptr,
		5, 0, 10, 0, 10, 0, std::string{}, error);
	if (sock == INVALID_SOCKET) throw std::runtime_error("tor_proxy_unreachable:" + httplib::to_string(error));

	auto fail = [&](const char* message) -> socket_t {
		httplib::detail::shutdown_socket(sock);
		httplib::detail::close_socket(sock);
		throw std::runtime_error(message);
	};

	if (!proxy.username.empty()) {
		if (proxy.username.size() > 255 || proxy.password.size() > 255) return fail("tor_proxy_auth_invalid");
		const unsigned char greeting[] = {0x05, 0x02, 0x00, 0x02};
		if (!send_all_socket(sock, greeting, sizeof(greeting))) return fail("tor_proxy_handshake_failed");
		unsigned char selected[2]{};
		if (!read_exact_socket(sock, selected, sizeof(selected)) || selected[0] != 0x05) {
			return fail("tor_proxy_handshake_failed");
		}
		if (selected[1] == 0x02) {
			std::vector<unsigned char> auth{0x01, static_cast<unsigned char>(proxy.username.size())};
			auth.insert(auth.end(), proxy.username.begin(), proxy.username.end());
			auth.push_back(static_cast<unsigned char>(proxy.password.size()));
			auth.insert(auth.end(), proxy.password.begin(), proxy.password.end());
			if (!send_all_socket(sock, auth.data(), auth.size())) return fail("tor_proxy_auth_failed");
			unsigned char result[2]{};
			if (!read_exact_socket(sock, result, sizeof(result)) || result[0] != 0x01 || result[1] != 0x00) {
				return fail("tor_proxy_auth_failed");
			}
		}
		else if (selected[1] != 0x00) {
			return fail("tor_proxy_auth_failed");
		}
	}
	else {
		const unsigned char greeting[] = {0x05, 0x01, 0x00};
		if (!send_all_socket(sock, greeting, sizeof(greeting))) return fail("tor_proxy_handshake_failed");
		unsigned char selected[2]{};
		if (!read_exact_socket(sock, selected, sizeof(selected)) || selected[0] != 0x05 || selected[1] != 0x00) {
			return fail("tor_proxy_handshake_failed");
		}
	}

	if (target.host.size() > 255) return fail("tor_target_host_too_long");
	std::vector<unsigned char> request{0x05, 0x01, 0x00, 0x03, static_cast<unsigned char>(target.host.size())};
	request.insert(request.end(), target.host.begin(), target.host.end());
	request.push_back(static_cast<unsigned char>((target.port >> 8) & 0xff));
	request.push_back(static_cast<unsigned char>(target.port & 0xff));
	if (!send_all_socket(sock, request.data(), request.size())) return fail("tor_proxy_connect_failed");

	unsigned char header[4]{};
	if (!read_exact_socket(sock, header, sizeof(header)) || header[0] != 0x05 || header[1] != 0x00) {
		return fail("tor_proxy_connect_failed");
	}
	std::size_t address_bytes = 0;
	if (header[3] == 0x01) address_bytes = 4;
	else if (header[3] == 0x04) address_bytes = 16;
	else if (header[3] == 0x03) {
		unsigned char length = 0;
		if (!read_exact_socket(sock, &length, 1)) return fail("tor_proxy_connect_failed");
		address_bytes = length;
	}
	else {
		return fail("tor_proxy_connect_failed");
	}
	std::vector<unsigned char> ignored(address_bytes + 2);
	if (!read_exact_socket(sock, ignored.data(), ignored.size())) return fail("tor_proxy_connect_failed");
	return sock;
}

std::string decode_chunked_body(const std::string& data) {
	std::string output;
	std::size_t pos = 0;
	while (true) {
		const auto line_end = data.find("\r\n", pos);
		if (line_end == std::string::npos) throw std::runtime_error("tor_response_chunk_invalid");
		std::string size_text = data.substr(pos, line_end - pos);
		const auto semicolon = size_text.find(';');
		if (semicolon != std::string::npos) size_text.erase(semicolon);
		std::uint64_t size = 0;
		std::stringstream input(size_text);
		input >> std::hex >> size;
		if (!input) throw std::runtime_error("tor_response_chunk_invalid");
		pos = line_end + 2;
		if (size == 0) return output;
		if (size > data.size() - pos || pos + static_cast<std::size_t>(size) + 2 > data.size()) {
			throw std::runtime_error("tor_response_chunk_truncated");
		}
		output.append(data.data() + pos, static_cast<std::size_t>(size));
		pos += static_cast<std::size_t>(size);
		if (data.compare(pos, 2, "\r\n") != 0) throw std::runtime_error("tor_response_chunk_invalid");
		pos += 2;
	}
}

HttpResponse parse_http_response(const std::string& raw) {
	const auto header_end = raw.find("\r\n\r\n");
	if (header_end == std::string::npos) throw std::runtime_error("tor_response_invalid");
	const std::string headers_text = raw.substr(0, header_end);
	const std::string body = raw.substr(header_end + 4);
	std::istringstream headers(headers_text);
	std::string status_line;
	std::getline(headers, status_line);
	if (!status_line.empty() && status_line.back() == '\r') status_line.pop_back();
	std::istringstream status_input(status_line);
	std::string http_version;
	HttpResponse response;
	status_input >> http_version >> response.status;
	if (response.status <= 0) throw std::runtime_error("tor_response_invalid");

	bool chunked = false;
	std::optional<std::size_t> content_length;
	std::string line;
	while (std::getline(headers, line)) {
		if (!line.empty() && line.back() == '\r') line.pop_back();
		const auto colon = line.find(':');
		if (colon == std::string::npos) continue;
		std::string key = lowercase(trim_copy(line.substr(0, colon)));
		std::string value = lowercase(trim_copy(line.substr(colon + 1)));
		if (key == "transfer-encoding" && value.find("chunked") != std::string::npos) chunked = true;
		else if (key == "content-length") content_length = static_cast<std::size_t>(std::stoull(value));
	}
	if (chunked) response.body = decode_chunked_body(body);
	else if (content_length) {
		if (*content_length > body.size()) throw std::runtime_error("tor_response_truncated");
		response.body = body.substr(0, *content_length);
	}
	else {
		response.body = body;
	}
	return response;
}

bool ssl_write_all(SSL* ssl, const std::string& data) {
	std::size_t offset = 0;
	while (offset < data.size()) {
		const int sent = SSL_write(ssl, data.data() + offset, static_cast<int>(std::min<std::size_t>(data.size() - offset, 16 * 1024)));
		if (sent <= 0) return false;
		offset += static_cast<std::size_t>(sent);
	}
	return true;
}

HttpResponse http_request_via_tor(const std::string& origin, const std::string& path,
	const std::string& method, const std::string& body, const httplib::Headers& headers) {
	const auto target = parse_origin_endpoint(origin);
	if (!target) throw std::runtime_error("tor_target_invalid");
	ProxyConfig proxy = configured_tor_proxy();
	socket_t sock = connect_socks5(proxy, *target);

	auto close_socket = [&] {
		httplib::detail::shutdown_socket(sock);
		httplib::detail::close_socket(sock);
	};

	std::ostringstream request;
	request << method << ' ' << (path.empty() ? "/" : path) << " HTTP/1.1\r\n";
	request << "Host: " << target->host;
	if (!((target->scheme == "https" && target->port == 443) ||
		(target->scheme == "http" && target->port == 80))) {
		request << ':' << target->port;
	}
	request << "\r\nUser-Agent: MIST/" << MIST_CLIENT_VERSION << "\r\nAccept: application/json\r\nConnection: close\r\n";
	for (const auto& header : headers) request << header.first << ": " << header.second << "\r\n";
	if (!body.empty()) {
		request << "Content-Type: application/json\r\nContent-Length: " << body.size() << "\r\n";
	}
	request << "\r\n" << body;
	const std::string request_text = request.str();

	std::string raw_response;
	if (target->scheme == "https") {
		SSL_CTX* ctx = SSL_CTX_new(TLS_client_method());
		if (!ctx) {
			close_socket();
			throw std::runtime_error("tor_tls_context_failed");
		}
		SSL_CTX_set_verify(ctx, SSL_VERIFY_PEER, nullptr);
#ifdef __ANDROID__
		if (auto* store = create_android_ca_store()) SSL_CTX_set_cert_store(ctx, store);
		else SSL_CTX_set_default_verify_paths(ctx);
#else
		SSL_CTX_set_default_verify_paths(ctx);
#endif
		SSL* ssl = SSL_new(ctx);
		if (!ssl) {
			SSL_CTX_free(ctx);
			close_socket();
			throw std::runtime_error("tor_tls_failed");
		}
		SSL_set_fd(ssl, static_cast<int>(sock));
		SSL_set_tlsext_host_name(ssl, target->host.c_str());
		X509_VERIFY_PARAM* param = SSL_get0_param(ssl);
		X509_VERIFY_PARAM_set_hostflags(param, X509_CHECK_FLAG_NO_PARTIAL_WILDCARDS);
		X509_VERIFY_PARAM_set1_host(param, target->host.c_str(), 0);
		if (SSL_connect(ssl) != 1 || SSL_get_verify_result(ssl) != X509_V_OK) {
			SSL_free(ssl);
			SSL_CTX_free(ctx);
			close_socket();
			throw std::runtime_error("tor_tls_verify_failed");
		}
		if (!ssl_write_all(ssl, request_text)) {
			SSL_free(ssl);
			SSL_CTX_free(ctx);
			close_socket();
			throw std::runtime_error("tor_request_write_failed");
		}
		char buffer[16 * 1024];
		while (true) {
			const int read = SSL_read(ssl, buffer, sizeof(buffer));
			if (read > 0) raw_response.append(buffer, read);
			else break;
		}
		SSL_shutdown(ssl);
		SSL_free(ssl);
		SSL_CTX_free(ctx);
	}
	else {
		if (!send_all_socket(sock, request_text.data(), request_text.size())) {
			close_socket();
			throw std::runtime_error("tor_request_write_failed");
		}
		char buffer[16 * 1024];
		while (true) {
			const auto read = httplib::detail::read_socket(sock, buffer, sizeof(buffer), CPPHTTPLIB_RECV_FLAGS);
			if (read > 0) raw_response.append(buffer, static_cast<std::size_t>(read));
			else break;
		}
	}
	close_socket();
	return parse_http_response(raw_response);
}

const char* client_platform() {
#if defined(_WIN32)
	return "windows";
#elif defined(__ANDROID__)
	return "android";
#elif defined(__APPLE__) && TARGET_OS_IPHONE
	return "ios";
#elif defined(__APPLE__) && TARGET_OS_MAC
	return "macos";
#else
	return "linux";
#endif
}

const char* client_flavor() {
#ifdef MIST_LITE_DEFAULT_BUILD
	return "lite";
#else
	return "full";
#endif
}

std::filesystem::path client_auth_path() {
	const char* home = std::getenv("USERPROFILE");
	if (!home) home = std::getenv("HOME");
	return std::filesystem::path(home ? home : ".") / ".mist_client_auth";
}

std::filesystem::path totp_binding_path() {
	const char* home = std::getenv("USERPROFILE");
	if (!home) home = std::getenv("HOME");
	return std::filesystem::path(home ? home : ".") / ".mist_totp_binding";
}

std::int64_t systemtimems() {
	return std::chrono::duration_cast<std::chrono::milliseconds>(
		std::chrono::system_clock::now().time_since_epoch()).count();
}

std::int64_t systemtimeseconds() {
	return std::chrono::duration_cast<std::chrono::seconds>(
		std::chrono::system_clock::now().time_since_epoch()).count();
}

bool trusted_update_url(const std::string& value, std::pair<std::string, std::string>& endpoint) {
	try {
		endpoint = split_server_url(value);
	}
	catch (...) {
		return false;
	}
	const std::string origin = endpoint.first;
	const auto scheme_end = origin.find("://");
	if (scheme_end == std::string::npos || lowercase(origin.substr(0, scheme_end)) != "https") return false;
	std::string authority = lowercase(origin.substr(scheme_end + 3));
	const auto at = authority.rfind('@');
	if (at != std::string::npos) authority.erase(0, at + 1);
	if (authority == "pct.monster" || authority == "www.pct.monster" ||
		authority == "pct.monster:443" || authority == "www.pct.monster:443") {
		const std::string& path = endpoint.second;
		return path.rfind("/mist-api/updates/", 0) == 0 || path.rfind("/release/mist/", 0) == 0;
	}
	return false;
}

std::string update_manifest(const Json& policy) {
	return "MIST-UPDATE-V1\n" + policy.value("latest_version", "") + "\n" +
		policy.value("client_platform", client_platform()) + "\n" +
		policy.value("client_flavor", client_flavor()) + "\n" +
		policy.value("update_url", "") + "\n" + lowercase(policy.value("update_sha256", ""));
}

std::vector<int> update_version_parts(const std::string& value) {
	std::vector<int> parts;
	std::size_t start = 0;
	while (start <= value.size() && parts.size() < 4) {
		const auto end = value.find('.', start);
		const std::string part = value.substr(start, end == std::string::npos ? std::string::npos : end - start);
		try { parts.push_back(std::stoi(part)); }
		catch (...) { parts.push_back(0); }
		if (end == std::string::npos) break;
		start = end + 1;
	}
	while (parts.size() < 3) parts.push_back(0);
	return parts;
}

bool update_version_less(const std::string& left, const std::string& right) {
	return update_version_parts(left) < update_version_parts(right);
}

std::filesystem::path update_suffix_path(const std::string& version) {
	std::string safe = version;
	for (char& ch : safe) {
		if (!std::isalnum(static_cast<unsigned char>(ch)) && ch != '.' && ch != '-' && ch != '_') ch = '_';
	}
#if defined(_WIN32)
	const char* suffix = ".exe";
#elif defined(__ANDROID__)
	const char* suffix = ".apk";
#elif defined(__APPLE__) && TARGET_OS_IPHONE
	const char* suffix = ".ipa";
#elif defined(__APPLE__) && TARGET_OS_MAC
	const char* suffix = ".dmg";
#else
	const char* suffix = ".deb";
#endif
	return std::filesystem::temp_directory_path() / ("MIST-Update-" + safe + suffix);
}

void log_android_request_failure(const std::string& path, httplib::Error error) {
#ifdef __ANDROID__
	__android_log_print(ANDROID_LOG_WARN, "MIST", "request failed: %s: %s",
		path.c_str(), httplib::to_string(error).c_str());
#else
	(void)path;
	(void)error;
#endif
}

#ifdef __ANDROID__
X509_STORE* create_android_ca_store() {
	static constexpr const char* kAndroidCaDirs[] = {
		"/system/etc/security/cacerts",
		"/apex/com.android.conscrypt/cacerts"
	};
	auto* store = X509_STORE_new();
	if (!store) return nullptr;
	int loaded = 0;
	for (const char* dir_path : kAndroidCaDirs) {
		DIR* dir = opendir(dir_path);
		if (!dir) continue;
		while (dirent* entry = readdir(dir)) {
			if (entry->d_name[0] == '.') continue;
			const std::string path = std::string(dir_path) + "/" + entry->d_name;
			BIO* bio = BIO_new_file(path.c_str(), "rb");
			if (!bio) continue;
			while (X509* cert = PEM_read_bio_X509(bio, nullptr, nullptr, nullptr)) {
				if (X509_STORE_add_cert(store, cert) == 1) ++loaded;
				X509_free(cert);
			}
			ERR_clear_error();
			BIO_free(bio);
		}
		closedir(dir);
	}
	if (loaded == 0) {
		X509_STORE_free(store);
		return nullptr;
	}
	return store;
}
#endif

void configure_http_client(httplib::Client& http, const std::string& origin) {
	if (auto proxy = configured_http_proxy(origin)) {
		http.set_proxy(proxy->host, proxy->port);
		if (!proxy->username.empty()) http.set_proxy_basic_auth(proxy->username, proxy->password);
	}
#ifdef __ANDROID__
	if (origin.rfind("https://", 0) != 0) return;
	if (auto* store = create_android_ca_store()) {
		http.set_ca_cert_store(store);
		return;
	}
	static constexpr const char* kAndroidCaDirs[] = {
		"/system/etc/security/cacerts"
	};
	for (const char* dir : kAndroidCaDirs) {
		if (access(dir, R_OK) == 0) {
			http.set_ca_cert_path(std::string{}, dir);
			return;
		}
	}
#else
	(void)origin;
#endif
}

Json post_json_request(const std::string& server, const std::string& path, const Json& body,
	const std::string& auth_token, ConnectionRouteMode mode) {
	const auto endpoint = split_server_url(server);
	httplib::Headers headers;
	if (!auth_token.empty()) headers.emplace("Authorization", "Bearer " + auth_token);
	if (mode == ConnectionRouteMode::Tor) {
		const auto response = http_request_via_tor(endpoint.first, endpoint.second + path, "POST", body.dump(), headers);
		if (response.body.size() > 4 * 1024 * 1024) throw std::runtime_error("response_too_large");
		Json parsed = Json::parse(response.body.empty() ? "{}" : response.body);
		if (response.status < 200 || response.status >= 300) {
			throw std::runtime_error(parsed.value("error", "http_" + std::to_string(response.status)));
		}
		return parsed;
	}
	httplib::Client http(endpoint.first);
	http.set_connection_timeout(5, 0);
	http.set_read_timeout(10, 0);
	http.set_write_timeout(10, 0);
	configure_http_client(http, endpoint.first);
	const auto response = http.Post(endpoint.second + path, headers, body.dump(), "application/json");
	if (!response) {
		log_android_request_failure(path, response.error());
		throw std::runtime_error("request_failed:" + path + ":" + httplib::to_string(response.error()));
	}
	if (response->body.size() > 4 * 1024 * 1024) throw std::runtime_error("response_too_large");
	Json parsed = Json::parse(response->body.empty() ? "{}" : response->body);
	if (response->status < 200 || response->status >= 300) {
		throw std::runtime_error(parsed.value("error", "http_" + std::to_string(response->status)));
	}
	return parsed;
}

std::string protect_secret(const std::string& value) {
#ifdef _WIN32
	DATA_BLOB input{static_cast<DWORD>(value.size()), reinterpret_cast<BYTE*>(const_cast<char*>(value.data()))};
	DATA_BLOB output{};
	if (!CryptProtectData(&input, L"MIST local secret", nullptr, nullptr, nullptr,
		CRYPTPROTECT_UI_FORBIDDEN, &output)) {
		throw std::runtime_error("totp_binding_protect_failed");
	}
	std::vector<std::uint8_t> bytes(output.pbData, output.pbData + output.cbData);
	LocalFree(output.pbData);
	return base64_encode(bytes);
#else
	return value;
#endif
}

std::string unprotect_secret(const std::string& value) {
#ifdef _WIN32
	const auto bytes = base64_decode(value);
	DATA_BLOB input{static_cast<DWORD>(bytes.size()), const_cast<BYTE*>(bytes.data())};
	DATA_BLOB output{};
	if (!CryptUnprotectData(&input, nullptr, nullptr, nullptr, nullptr,
		CRYPTPROTECT_UI_FORBIDDEN, &output)) {
		throw std::runtime_error("totp_binding_unprotect_failed");
	}
	std::string plain(reinterpret_cast<char*>(output.pbData), output.cbData);
	LocalFree(output.pbData);
	return plain;
#else
	return value;
#endif
}

std::string load_or_create_client_auth() {
	const auto path = client_auth_path();
	if (std::filesystem::exists(path)) {
		try {
			std::ifstream input(path, std::ios::binary);
			const std::string stored((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
			const std::string token = unprotect_secret(stored);
			if (base64_decode(token).size() != 32) throw std::runtime_error("client_auth_invalid");
			return token;
		}
		catch (...) {
			std::error_code error;
			std::filesystem::remove(path, error);
		}
	}
	const std::string token = randombase64url(32);
	const auto temporary = path.string() + ".tmp";
	{
		std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
		if (!output) throw std::runtime_error("client_auth_write_failed");
		output << protect_secret(token);
		if (!output.good()) throw std::runtime_error("client_auth_write_failed");
	}
	std::error_code error;
	std::filesystem::rename(temporary, path, error);
	if (error) {
		std::filesystem::remove(path, error);
		std::filesystem::rename(temporary, path, error);
		if (error) throw std::runtime_error("client_auth_write_failed");
	}
#ifndef _WIN32
	chmod(path.string().c_str(), S_IRUSR | S_IWUSR);
#endif
	return token;
}

std::string client_id_from_auth(const std::string& token) {
	return "m_" + sha256hex(token);
}

void save_totp_binding(const TotpBinding& binding) {
	const Json data{{"prefix", binding.prefix}, {"secret", binding.secret_base32}, {"confirmed", binding.confirmed}};
	const auto path = totp_binding_path();
	const auto temp_path = path.string() + ".tmp";
	const std::string protected_value = protect_secret(data.dump());
	{
		std::ofstream output(temp_path, std::ios::binary | std::ios::trunc);
		if (!output) throw std::runtime_error("totp_binding_write_failed");
		output << protected_value;
		if (!output.good()) throw std::runtime_error("totp_binding_write_failed");
	}
	std::error_code error;
	std::filesystem::rename(temp_path, path, error);
	if (error) {
		std::filesystem::remove(path, error);
		std::filesystem::rename(temp_path, path, error);
		if (error) throw std::runtime_error("totp_binding_write_failed");
	}
#ifndef _WIN32
	chmod(path.string().c_str(), S_IRUSR | S_IWUSR);
#endif
}

TotpBinding load_or_create_totp_binding() {
	const auto path = totp_binding_path();
	if (std::filesystem::exists(path)) {
		try {
			std::ifstream input(path, std::ios::binary);
			const std::string stored((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
			if (stored.empty()) throw std::runtime_error("totp_binding_empty");
			const Json data = Json::parse(unprotect_secret(stored));
			TotpBinding binding{
				data.at("prefix").get<std::string>(),
				data.at("secret").get<std::string>(),
				data.value("confirmed", false)
			};
			if (binding.prefix.size() != 4 || base32_decode(binding.secret_base32).size() < 20) {
				throw std::runtime_error("totp_binding_invalid");
			}
			return binding;
		}
		catch (...) {
			std::error_code error;
			std::filesystem::remove(path, error);
		}
	}
	TotpBinding binding = create_totp_binding();
	save_totp_binding(binding);
	return binding;
}

}

Client::Client(std::string server, EventHandler on_event, ErrorHandler on_error)
	: server_(normalize_server_url(std::move(server))),
		auth_token_(load_or_create_client_auth()),
		client_id_(client_id_from_auth(auth_token_)),
		keypair_(createx25519keypair()),
		totp_binding_(load_or_create_totp_binding()),
		on_event_(std::move(on_event)),
		on_error_(std::move(on_error)) {}

Client::~Client() {
	stop();
}

void Client::start() {
	if (running_) return;
	stopped_ = false;
	try {
		const Json policy = post_json("/version/check", Json{
			{"client_version", MIST_CLIENT_VERSION},
			{"client_platform", client_platform()},
			{"client_flavor", client_flavor()}
		});
		if (policy.value("update_required", false)) {
			if (!update_notified_.exchange(true)) emit_update_required(policy);
			return;
		}
	}
	catch (const std::exception& error) {
		emit_error(error.what());
	}
	running_ = true;
	if (totp_binding_.confirmed) {
		try {
			refresh_identity(true);
		}
		catch (const std::exception& error) {
			if (std::string(error.what()) == "client_update_required") {
				running_ = false;
				stopped_ = true;
				if (!update_notified_.exchange(true)) {
					try {
						emit_update_required(post_json("/version/check", Json{
							{"client_version", MIST_CLIENT_VERSION},
							{"client_platform", client_platform()},
							{"client_flavor", client_flavor()}
						}));
					}
					catch (const std::exception& update_error) {
						emit_error(update_error.what());
					}
				}
				return;
			}
			emit_error(error.what());
		}
	}
	poller_ = std::thread(&Client::poll_loop, this);
}

void Client::stop() {
	running_ = false;
	if (poller_.joinable()) poller_.join();
	file_transfers_.stop();
}

Json Client::post_json(const std::string& path, const Json& body) {
	std::string server;
	ConnectionRouteMode mode = ConnectionRouteMode::P2P;
	{
		std::lock_guard<std::mutex> lock(mutex_);
		server = server_;
		mode = route_mode_;
	}
	return post_json_request(server, path, body, auth_token_, mode);
}

void Client::refresh_identity(bool rotate) {
	if (stopped_) return;
	TotpBinding binding;
	std::string previous_temp_id;
	bool receive_keep_alive = false;
	int receive_ttl_ms = 120000;
	int receive_max_messages = 1;
	{
		std::lock_guard<std::mutex> lock(mutex_);
		if (!totp_binding_.confirmed) return;
		binding = totp_binding_;
		previous_temp_id = temp_id_;
		receive_keep_alive = receive_keep_alive_;
		receive_ttl_ms = receive_ttl_ms_;
		receive_max_messages = receive_max_messages_;
	}
	const auto seconds = systemtimeseconds();
	char suffix = 0;
	{
		std::lock_guard<std::mutex> lock(mutex_);
		const auto step = seconds / 30;
		if (rotate || identity_suffix_ == 0 || identity_step_ != step) {
			static constexpr char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
			identity_suffix_ = alphabet[randombytes(1).front() % (sizeof(alphabet) - 1)];
			identity_step_ = step;
		}
		suffix = identity_suffix_;
	}
	const std::string proposed_temp_id = totp_identity(binding, seconds, suffix);
	const Json result = post_json("/identity/refresh", Json{
		{"client_id", client_id_},
			{"client_version", MIST_CLIENT_VERSION},
			{"client_platform", client_platform()},
			{"client_flavor", client_flavor()},
			{"public_key", Json{{"alg", "X25519-A256GCM"}, {"key", keypair_.public_key_base64}}},
			{"temp_id", proposed_temp_id},
			{"rotate", rotate || proposed_temp_id != previous_temp_id},
			{"policy", Json{
				{"ttl_ms", receive_ttl_ms},
				{"max_messages", receive_max_messages},
				{"keep_alive", receive_keep_alive}
			}}
	});
	bool changed = false;
	{
		std::lock_guard<std::mutex> lock(mutex_);
		const std::string next = result["identity"]["temp_id"].get<std::string>();
		changed = temp_id_ != next;
		temp_id_ = next;
		temp_expires_at_ = result["identity"]["expires_at"].get<std::int64_t>();
	}
	if (changed) emit_event(Json{
		{"type", "identity_updated"}, {"temp_id", proposed_temp_id},
			{"expires_at", result["identity"]["expires_at"]}
	});
	update_notified_ = false;
}

void Client::rotate_identity() {
	refresh_identity(true);
}

void Client::emit_update_required(const Json& source_policy) {
	Json policy = source_policy;
	policy["type"] = "update_required";
	emit_event(policy);
}

Json Client::check_update_policy() {
	return post_json("/version/check", Json{
		{"client_version", MIST_CLIENT_VERSION},
		{"client_platform", client_platform()},
		{"client_flavor", client_flavor()}
	});
}

bool Client::install_update(const Json& policy, std::string& error) {
	const std::string url = policy.value("update_url", "");
	const std::string sha256 = lowercase(policy.value("update_sha256", ""));
	const std::string signature = policy.value("update_signature", "");
	if (!policy.value("update_required", false) && !policy.value("update_available", false) &&
		!update_version_less(policy.value("current_version", MIST_CLIENT_VERSION),
			policy.value("latest_version", MIST_CLIENT_VERSION))) {
		error = "update_not_required";
		return false;
	}
	if (!std::regex_match(sha256, std::regex("[0-9a-f]{64}"))) {
		error = "update_hash_invalid";
		return false;
	}
	std::pair<std::string, std::string> endpoint;
	if (!trusted_update_url(url, endpoint) ||
		!verify_ed25519(kUpdatePublicKey, update_manifest(policy), signature)) {
		error = "update_signature_invalid";
		return false;
	}
	httplib::Client http(endpoint.first);
	http.set_connection_timeout(10, 0);
	http.set_read_timeout(120, 0);
	http.set_write_timeout(30, 0);
	std::string update_body;
	ConnectionRouteMode mode = ConnectionRouteMode::P2P;
	{
		std::lock_guard<std::mutex> lock(mutex_);
		mode = route_mode_;
	}
	if (mode == ConnectionRouteMode::Tor) {
		try {
			const auto response = http_request_via_tor(endpoint.first, endpoint.second, "GET", std::string{}, {});
			if (response.status < 200 || response.status >= 300 || response.body.empty()) {
				error = "update_download_http_" + std::to_string(response.status);
				return false;
			}
			update_body = std::move(response.body);
		}
		catch (const std::exception& exception) {
			error = std::string("update_download_failed:") + exception.what();
			return false;
		}
	}
	else {
		configure_http_client(http, endpoint.first);
		const auto response = http.Get(endpoint.second);
		if (!response) {
			error = "update_download_failed:" + httplib::to_string(response.error());
			return false;
		}
		if (response->status < 200 || response->status >= 300 || response->body.empty()) {
			error = "update_download_http_" + std::to_string(response->status);
			return false;
		}
		update_body = std::move(response->body);
	}
	if (update_body.size() > kMaxUpdateBytes ||
		lowercase(sha256hex(update_body)) != sha256) {
		error = "update_hash_mismatch";
		return false;
	}
	const auto path = update_suffix_path(policy.value("latest_version", MIST_CLIENT_VERSION));
	{
		std::ofstream output(path, std::ios::binary | std::ios::trunc);
		if (!output) {
			error = "update_write_failed";
			return false;
		}
		output.write(update_body.data(), static_cast<std::streamsize>(update_body.size()));
		if (!output.good()) {
			error = "update_write_failed";
			return false;
		}
	}
#if defined(_WIN32)
	const auto result = reinterpret_cast<std::intptr_t>(ShellExecuteW(nullptr, L"open",
		path.wstring().c_str(), L"/SILENT /CLOSEAPPLICATIONS", nullptr, SW_SHOWNORMAL));
	if (result <= 32) {
		error = "update_launch_failed";
		return false;
	}
	return true;
#elif defined(__ANDROID__)
	error = "android_update_requires_qt";
	return false;
#elif defined(__APPLE__) && TARGET_OS_IPHONE
	error = "ios_update_requires_app_store";
	return false;
#elif defined(__APPLE__) && TARGET_OS_MAC
	const pid_t child = fork();
	if (child < 0) {
		error = "update_launch_failed";
		return false;
	}
	if (child == 0) {
		execlp("open", "open", path.c_str(), static_cast<char*>(nullptr));
		_exit(127);
	}
	return true;
#else
	const pid_t child = fork();
	if (child < 0) {
		error = "update_launch_failed";
		return false;
	}
	if (child == 0) {
		execlp("pkexec", "pkexec", "dpkg", "--install", path.c_str(), static_cast<char*>(nullptr));
		execlp("xdg-open", "xdg-open", path.c_str(), static_cast<char*>(nullptr));
		_exit(127);
	}
	return true;
#endif
}

Json Client::generate_key() {
	bool keep_alive = false;
	int ttl_ms = 120000;
	int max_messages = 1;
	{
		std::lock_guard<std::mutex> lock(mutex_);
		keep_alive = receive_keep_alive_;
		ttl_ms = receive_ttl_ms_;
		max_messages = receive_max_messages_;
	}
	return generate_key(keep_alive, ttl_ms, max_messages);
}

void Client::set_receive_policy(bool keep_alive, int ttl_ms, int max_messages) {
	if (max_messages <= 0) max_messages = keep_alive ? 20 : 1;
	if (ttl_ms <= 0) ttl_ms = keep_alive ? 600000 : 120000;
	std::lock_guard<std::mutex> lock(mutex_);
	receive_keep_alive_ = keep_alive;
	receive_ttl_ms_ = ttl_ms;
	receive_max_messages_ = max_messages;
}

Json Client::publish_receive_policy(bool keep_alive, int ttl_ms, int max_messages) {
	set_receive_policy(keep_alive, ttl_ms, max_messages);
	refresh_identity(false);
	return Json{{"ok", true}};
}

Json Client::generate_key(bool keep_alive, int ttl_ms, int max_messages) {
	if (max_messages <= 0) max_messages = keep_alive ? 20 : 1;
	if (ttl_ms <= 0) ttl_ms = keep_alive ? 600000 : 120000;
	set_receive_policy(keep_alive, ttl_ms, max_messages);
	return post_json("/key/generate", Json{
		{"client_id", client_id_},
		{"policy", Json{
			{"ttl_ms", ttl_ms},
			{"max_messages", max_messages},
			{"keep_alive", keep_alive}
		}}
	});
}

Json Client::redeem_key(const std::string& key) {
	return post_json("/key/redeem", Json{{"one_time_key", key}});
}

Json Client::request_session(const std::string& target_temp_id, bool keep_alive, int ttl_ms, int max_messages) {
	if (max_messages <= 0) max_messages = keep_alive ? 20 : 1;
	if (ttl_ms <= 0) ttl_ms = keep_alive ? 600000 : 120000;
	return post_json("/session/create", Json{
		{"client_id", client_id_},
		{"target_temp_id", target_temp_id},
		{"preview", Json{{"kind", "text"}, {"size", 0}}},
		{"policy", Json{
			{"ttl_ms", ttl_ms},
			{"max_messages", max_messages},
			{"keep_alive", keep_alive}
		}}
	});
}

void Client::activate_session_locked(const std::string& session_id, const std::string& peer_temp_id,
	const Json& peer_public_key, std::int64_t expires_at, int max_messages, bool keep_alive) {
	ClientSession session;
	session.id = session_id;
	session.peer_temp_id = peer_temp_id;
	session.aes_key = derive_aes_key(keypair_.private_key.get(), peer_public_key.at("key").get<std::string>());
	session.expires_at = expires_at;
	session.max_messages = max_messages;
	session.keep_alive = keep_alive;
	sessions_[session.id] = std::move(session);
}

Json Client::answer_session(const std::string& session_id, bool accept) {
	Json offer;
	if (accept) {
		std::lock_guard<std::mutex> lock(mutex_);
		const auto it = pending_offers_.find(session_id);
		if (it == pending_offers_.end()) throw std::runtime_error("unknown_offer");
		offer = it->second;
	}
	const Json result = post_json("/session/accept", Json{
		{"client_id", client_id_}, {"session_id", session_id}, {"accept", accept}
	});
	Json ready;
	bool emit_ready = false;
	{
		std::lock_guard<std::mutex> lock(mutex_);
		pending_offers_.erase(session_id);
		if (accept && result.value("status", "") == "active") {
			const Json peer_key = result.contains("public_key") ? result["public_key"] : offer.value("public_key", Json::object());
			const std::string peer_temp = result.value("peer_temp_id", offer.value("from_temp_id", ""));
			const bool keep_alive = result.value("keep_alive",
				offer.value("policy", Json::object()).value("keep_alive", false));
			activate_session_locked(
				session_id,
				peer_temp,
				peer_key,
				result.value("expires_at", 0LL),
				result.value("max_messages", offer.value("policy", Json::object()).value("max_messages", 1)),
				keep_alive);
			ready = result;
			ready["type"] = "session_ready";
			ready["session_id"] = session_id;
			ready["peer_temp_id"] = peer_temp;
			ready["public_key"] = peer_key;
			ready["keep_alive"] = keep_alive;
			emit_ready = true;
		}
	}
	if (emit_ready) emit_event(ready);
	return result;
}

Json Client::send_message(const std::string& session_id, const std::string& text,
	bool burn_after_read, int burn_after_seconds) {
	ClientSession session;
	{
		std::lock_guard<std::mutex> lock(mutex_);
		const auto it = sessions_.find(session_id);
		if (it == sessions_.end()) throw std::runtime_error("session_not_active");
		session = it->second;
	}
	if (burn_after_seconds < 0) burn_after_seconds = 0;
	if (burn_after_seconds > 3600) burn_after_seconds = 3600;
	const bool burn = burn_after_read || burn_after_seconds > 0;
	const Json payload{
		{"text", text},
		{"burn_after_read", burn},
		{"burn_after_seconds", burn_after_seconds},
		{"copy_disabled", burn},
		{"created_at", systemtimems()}
	};
	Json result = post_json("/session/relay", Json{
		{"client_id", client_id_},
		{"session_id", session_id},
		{"envelope", encrypt_json(session.aes_key, payload)}
	});
	if (!session.keep_alive) {
		try {
			close_session(session_id, "one_shot_complete");
		}
		catch (...) {
			clear_local_session(session_id);
		}
		result["session_closed"] = true;
		result["close_reason"] = "one_shot_complete";
		emit_event(Json{
			{"type", "session_closed"},
			{"session_id", session_id},
			{"reason", "one_shot_complete"}
		});
	}
	return result;
}

Json Client::offer_file(const std::string& session_id, const std::string& file_path) {
	ClientSession session;
	ConnectionRouteMode mode = ConnectionRouteMode::P2P;
	{
		std::lock_guard<std::mutex> lock(mutex_);
		const auto it = sessions_.find(session_id);
		if (it == sessions_.end()) throw std::runtime_error("session_not_active");
		if (!it->second.keep_alive) throw std::runtime_error("file_transfer_requires_persistent_session");
		session = it->second;
		mode = route_mode_;
	}
	Json offer = file_transfers_.provide(file_path, session.aes_key, session.expires_at);
	const std::string transfer_id = offer.at("transfer_id").get<std::string>();
	bool relay_ready = false;
	try {
		const Json created = post_json("/transfer/relay/create", Json{
			{"client_id", client_id_},
			{"session_id", session_id},
			{"offer", offer}
		});
		offer["relay"] = created.at("relay");
		const auto chunk_count = offer.at("chunk_count").get<std::uint64_t>();
		for (std::uint64_t index = 0; index < chunk_count; ++index) {
			post_json("/transfer/relay/chunk", Json{
				{"client_id", client_id_},
				{"session_id", session_id},
				{"transfer_id", transfer_id},
				{"index", index},
				{"envelope", file_transfers_.relay_chunk(transfer_id, index)}
			});
		}
		relay_ready = true;
		if (mode != ConnectionRouteMode::P2P) offer["endpoints"] = Json::array();
	}
	catch (const std::exception& error) {
		if (mode != ConnectionRouteMode::P2P) {
			file_transfers_.cancel(transfer_id);
			throw std::runtime_error(std::string("relay_unavailable:") + error.what());
		}
		if (!offer.contains("endpoints") || !offer["endpoints"].is_array() || offer["endpoints"].empty()) {
			file_transfers_.cancel(transfer_id);
			throw std::runtime_error(std::string("relay_unavailable:") + error.what());
		}
		offer.erase("relay");
	}
	try {
		Json payload = offer;
		payload["created_at"] = systemtimems();
		Json result = post_json("/session/relay", Json{
			{"client_id", client_id_},
			{"session_id", session_id},
			{"envelope", encrypt_json(session.aes_key, payload)}
		});
		{
			std::lock_guard<std::mutex> lock(mutex_);
			session_transfers_[session_id].push_back(offer.at("transfer_id").get<std::string>());
		}
		result["offer"] = std::move(offer);
		result["relay_ready"] = relay_ready;
		return result;
	}
	catch (...) {
		file_transfers_.cancel(transfer_id);
		throw;
	}
}

Json Client::download_file(const std::string& session_id, const Json& offer,
	const std::string& destination_directory, TransferProgress progress) {
	ClientSession session;
	ConnectionRouteMode mode = ConnectionRouteMode::P2P;
	{
		std::lock_guard<std::mutex> lock(mutex_);
		const auto it = sessions_.find(session_id);
		if (it == sessions_.end()) throw std::runtime_error("session_not_active");
		session = it->second;
		mode = route_mode_;
	}
	Json effective_offer = offer;
	RelayChunkFetcher relay_fetcher;
	if (offer.contains("relay") && offer["relay"].is_object() &&
		offer["relay"].value("mode", "") == "server") {
		const std::string transfer_id = offer["relay"].value("transfer_id", offer.value("transfer_id", ""));
		relay_fetcher = [this, session_id, transfer_id](std::uint64_t index) {
			const Json result = post_json("/transfer/relay/fetch", Json{
				{"client_id", client_id_},
				{"session_id", session_id},
				{"transfer_id", transfer_id},
				{"index", index}
			});
			return result.at("envelope");
		};
	}
	if (mode != ConnectionRouteMode::P2P) {
		if (!relay_fetcher) throw std::runtime_error("relay_unavailable");
		effective_offer["endpoints"] = Json::array();
	}
	return file_transfers_.download(effective_offer, session.aes_key, destination_directory,
		std::move(progress), std::move(relay_fetcher));
}

void Client::acknowledge_message(const std::string& session_id, const std::string& message_id) {
	post_json("/message/read", Json{
		{"client_id", client_id_}, {"session_id", session_id}, {"message_id", message_id}
	});
}

Json Client::close_session(const std::string& session_id, const std::string& reason) {
	Json result{{"session_id", session_id}, {"status", "closed"}};
	try {
		result = post_json("/session/close", Json{
			{"client_id", client_id_}, {"session_id", session_id}, {"reason", reason}
		});
	}
	catch (...) {
	}
	clear_local_session(session_id);
	return result;
}

void Client::clear_local_session(const std::string& session_id) {
	std::vector<std::string> transfers;
	std::lock_guard<std::mutex> lock(mutex_);
	if (session_id.empty()) {
		for (const auto& [id, values] : session_transfers_) transfers.insert(transfers.end(), values.begin(), values.end());
		pending_offers_.clear();
		sessions_.clear();
		session_transfers_.clear();
		for (const auto& transfer : transfers) file_transfers_.cancel(transfer);
		return;
	}
	const auto transfer_it = session_transfers_.find(session_id);
	if (transfer_it != session_transfers_.end()) transfers = transfer_it->second;
	pending_offers_.erase(session_id);
	sessions_.erase(session_id);
	session_transfers_.erase(session_id);
	for (const auto& transfer : transfers) file_transfers_.cancel(transfer);
}

void Client::set_route_mode(ConnectionRouteMode mode) {
	std::lock_guard<std::mutex> lock(mutex_);
	route_mode_ = mode;
}

ConnectionRouteMode Client::route_mode() const {
	std::lock_guard<std::mutex> lock(mutex_);
	return route_mode_;
}

void Client::set_server_url(const std::string& server) {
	const std::string normalized = normalize_server_url(server);
	std::vector<std::string> transfers;
	{
		std::lock_guard<std::mutex> lock(mutex_);
		if (server_ == normalized) return;
		server_ = normalized;
		temp_id_.clear();
		temp_expires_at_ = 0;
		identity_step_ = -1;
		identity_suffix_ = 0;
		pending_offers_.clear();
		sessions_.clear();
		for (const auto& [id, values] : session_transfers_) {
			transfers.insert(transfers.end(), values.begin(), values.end());
		}
		session_transfers_.clear();
		update_notified_ = false;
		stopped_ = false;
	}
	for (const auto& transfer : transfers) file_transfers_.cancel(transfer);
}

std::string Client::server_url() const {
	std::lock_guard<std::mutex> lock(mutex_);
	return server_;
}

Json Client::test_relay_server(const std::string& server) {
	std::string target;
	ConnectionRouteMode mode = ConnectionRouteMode::P2P;
	{
		std::lock_guard<std::mutex> lock(mutex_);
		target = server.empty() ? server_ : normalize_server_url(server);
		mode = route_mode_;
	}
	const auto key = randombytes(32);
	const Json packet = encrypt_json(key, Json{
		{"kind", "mist_relay_probe"},
		{"version", 1},
		{"client_id", client_id_},
		{"nonce", randombase64url(18)},
		{"created_at", systemtimems()}
	});
	return post_json_request(target, "/relay/handshake", Json{
		{"client_id", client_id_},
		{"client_version", MIST_CLIENT_VERSION},
		{"client_platform", client_platform()},
		{"packet", packet}
	}, auth_token_, mode);
}

TotpBinding Client::totp_binding() const {
	std::lock_guard<std::mutex> lock(mutex_);
	return totp_binding_;
}

std::string Client::totp_setup_uri() const {
	return totp_uri(totp_binding());
}

bool Client::confirm_totp_binding(const std::string& code) {
	TotpBinding binding;
	{
		std::lock_guard<std::mutex> lock(mutex_);
		binding = totp_binding_;
	}
	if (!verify_totp_code(binding.secret_base32, code, systemtimeseconds(), 2)) return false;
	binding.confirmed = true;
	save_totp_binding(binding);
	{
		std::lock_guard<std::mutex> lock(mutex_);
		totp_binding_ = binding;
	}
	stopped_ = false;
	emit_event(Json{{"type", "totp_confirmed"}, {"prefix", binding.prefix}});
	try {
		refresh_identity(true);
	}
	catch (const std::exception& error) {
		emit_error(error.what());
	}
	return true;
}

void Client::reset_totp_binding() {
	try {
		post_json("/emergency/stop", Json{{"client_id", client_id_}});
	}
	catch (...) {
	}
	TotpBinding binding = create_totp_binding();
	save_totp_binding(binding);
	{
		std::lock_guard<std::mutex> lock(mutex_);
		totp_binding_ = binding;
		temp_id_.clear();
	}
	clear_local_session();
	file_transfers_.stop();
	stopped_ = false;
	emit_event(Json{{"type", "totp_binding_required"}, {"prefix", binding.prefix}});
}

void Client::emergency_stop() {
	post_json("/emergency/stop", Json{{"client_id", client_id_}});
	{
		std::lock_guard<std::mutex> lock(mutex_);
		temp_id_.clear();
	}
	clear_local_session();
	file_transfers_.stop();
	stopped_ = true;
}

ClientIdentity Client::identity() const {
	std::lock_guard<std::mutex> lock(mutex_);
	return ClientIdentity{client_id_, temp_id_, temp_expires_at_};
}

std::vector<ClientSession> Client::sessions() const {
	std::lock_guard<std::mutex> lock(mutex_);
	std::vector<ClientSession> result;
	result.reserve(sessions_.size());
	for (const auto& [id, session] : sessions_) result.push_back(session);
	return result;
}

void Client::emit_event(const Json& event) const {
	if (on_event_) on_event_(event);
}

void Client::emit_error(const std::string& error) const {
	if (on_error_) on_error_(error);
}

void Client::handle_event(Json event) {
	const std::string type = event.value("type", "");
	if (type == "session_offer") {
		std::lock_guard<std::mutex> lock(mutex_);
		pending_offers_[event["session_id"].get<std::string>()] = event;
	}
	else if (type == "session_accepted" || type == "session_ready") {
		std::lock_guard<std::mutex> lock(mutex_);
		if (!sessions_.count(event["session_id"].get<std::string>())) {
			const bool keep_alive = event.value("keep_alive",
				event.value("policy", Json::object()).value("keep_alive", false));
			activate_session_locked(
				event["session_id"].get<std::string>(),
				event.value("peer_temp_id", ""),
				event.at("public_key"),
				event.value("expires_at", 0LL),
				event.value("max_messages", 1),
				keep_alive);
		}
	}
	else if (type == "message") {
		ClientSession session;
		{
			std::lock_guard<std::mutex> lock(mutex_);
			const auto it = sessions_.find(event["session_id"].get<std::string>());
			if (it == sessions_.end()) {
				emit_error("message_for_unknown_session:" + event.value("session_id", ""));
				return;
			}
			session = it->second;
		}
		try {
			event["payload"] = decrypt_json(session.aes_key, event["envelope"]);
			event.erase("envelope");
		}
		catch (const std::exception& error) {
			emit_error(std::string("message_decrypt_failed:") + error.what());
			return;
		}
		emit_event(event);
		return;
	}
	else if (type == "session_closed") {
		clear_local_session(event.value("session_id", ""));
	}
	else if (type == "session_extended") {
		std::lock_guard<std::mutex> lock(mutex_);
		const auto it = sessions_.find(event.value("session_id", ""));
		if (it != sessions_.end()) {
			it->second.expires_at = event.value("expires_at", 0LL);
			it->second.max_messages = event.value("max_messages", 0);
		}
	}
	emit_event(event);
}

void Client::poll_loop() {
	while (running_) {
		try {
			if (!stopped_) {
				if (totp_binding().confirmed) {
					refresh_identity(false);
					const Json events = post_json("/inbox/poll", Json{{"client_id", client_id_}})["events"];
					for (auto event : events) handle_event(std::move(event));
				}
			}
		}
		catch (const std::exception& error) {
			if (running_ && std::string(error.what()) == "client_update_required") {
				running_ = false;
				stopped_ = true;
				if (!update_notified_.exchange(true)) {
					try {
						emit_update_required(post_json("/version/check", Json{
							{"client_version", MIST_CLIENT_VERSION},
							{"client_platform", client_platform()},
							{"client_flavor", client_flavor()}
						}));
					}
					catch (const std::exception& update_error) {
						emit_error(update_error.what());
					}
				}
				break;
			}
			else if (running_) emit_error(error.what());
		}
		for (int i = 0; i < 10 && running_; ++i) {
			std::this_thread::sleep_for(std::chrono::milliseconds(100));
		}
	}
}

}
