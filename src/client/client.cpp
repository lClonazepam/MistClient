#include "mist/client.h"

#include "mist/base64.h"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <utility>

#include <httplib.h>

#ifdef _WIN32
#include <windows.h>
#include <wincrypt.h>
#else
#include <sys/stat.h>
#endif

namespace mist {
namespace {

std::filesystem::path client_id_path() {
	const char* home = std::getenv("USERPROFILE");
	if (!home) home = std::getenv("HOME");
	return std::filesystem::path(home ? home : ".") / ".mist_client_id";
}

std::filesystem::path totp_binding_path() {
	const char* home = std::getenv("USERPROFILE");
	if (!home) home = std::getenv("HOME");
	return std::filesystem::path(home ? home : ".") / ".mist_totp_binding";
}

std::string load_or_create_client_id() {
	std::ifstream input(client_id_path());
	std::string value;
	if (input >> value) return value;
	value = randombase64url(24);
	std::ofstream output(client_id_path());
	output << value << '\n';
	return value;
}

std::int64_t systemtimems() {
	return std::chrono::duration_cast<std::chrono::milliseconds>(
		std::chrono::system_clock::now().time_since_epoch()).count();
}

std::int64_t systemtimeseconds() {
	return std::chrono::duration_cast<std::chrono::seconds>(
		std::chrono::system_clock::now().time_since_epoch()).count();
}

std::string protect_binding(const std::string& value) {
#ifdef _WIN32
	DATA_BLOB input{static_cast<DWORD>(value.size()), reinterpret_cast<BYTE*>(const_cast<char*>(value.data()))};
	DATA_BLOB output{};
	if (!CryptProtectData(&input, L"MIST TOTP binding", nullptr, nullptr, nullptr,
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

std::string unprotect_binding(const std::string& value) {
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

void save_totp_binding(const TotpBinding& binding) {
	const Json data{{"prefix", binding.prefix}, {"secret", binding.secret_base32}, {"confirmed", binding.confirmed}};
	const auto path = totp_binding_path();
	std::ofstream output(path, std::ios::binary | std::ios::trunc);
	if (!output) throw std::runtime_error("totp_binding_write_failed");
	output << protect_binding(data.dump());
	output.close();
#ifndef _WIN32
	chmod(path.string().c_str(), S_IRUSR | S_IWUSR);
#endif
}

TotpBinding load_or_create_totp_binding() {
	const auto path = totp_binding_path();
	if (std::filesystem::exists(path)) {
		std::ifstream input(path, std::ios::binary);
		const std::string stored((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
		const Json data = Json::parse(unprotect_binding(stored));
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
	TotpBinding binding = create_totp_binding();
	save_totp_binding(binding);
	return binding;
}

}

Client::Client(std::string server, EventHandler on_event, ErrorHandler on_error)
	: server_(std::move(server)),
		client_id_(load_or_create_client_id()),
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
	running_ = true;
	if (totp_binding_.confirmed) refresh_identity(true);
	poller_ = std::thread(&Client::poll_loop, this);
}

void Client::stop() {
	running_ = false;
	if (poller_.joinable()) poller_.join();
}

Json Client::post_json(const std::string& path, const Json& body) {
	httplib::Client http(server_);
	http.set_connection_timeout(5, 0);
	http.set_read_timeout(10, 0);
	http.set_write_timeout(10, 0);
	const auto response = http.Post(path, body.dump(), "application/json");
	if (!response) throw std::runtime_error("request_failed:" + path);
	Json parsed = Json::parse(response->body.empty() ? "{}" : response->body);
	if (response->status < 200 || response->status >= 300) {
		throw std::runtime_error(parsed.value("error", "http_" + std::to_string(response->status)));
	}
	return parsed;
}

void Client::refresh_identity(bool rotate) {
	if (stopped_) return;
	TotpBinding binding;
	std::string previous_temp_id;
	{
		std::lock_guard<std::mutex> lock(mutex_);
		if (!totp_binding_.confirmed) return;
		binding = totp_binding_;
		previous_temp_id = temp_id_;
	}
	const std::string proposed_temp_id = totp_identity(binding, systemtimeseconds());
	const Json result = post_json("/identity/refresh", Json{
		{"client_id", client_id_},
			{"public_key", Json{{"alg", "X25519-A256GCM"}, {"key", keypair_.public_key_base64}}},
			{"temp_id", proposed_temp_id},
			{"rotate", rotate || proposed_temp_id != previous_temp_id}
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
}

void Client::rotate_identity() {
	refresh_identity(true);
}

Json Client::generate_key() {
	return post_json("/key/generate", Json{{"client_id", client_id_}});
}

Json Client::redeem_key(const std::string& key) {
	return post_json("/key/redeem", Json{{"one_time_key", key}});
}

Json Client::request_session(const std::string& target_temp_id, int ttl_ms, int max_messages) {
	return post_json("/session/create", Json{
		{"client_id", client_id_},
			{"target_temp_id", target_temp_id},
			{"preview", Json{{"kind", "text"}, {"size", 0}}},
			{"policy", Json{{"ttl_ms", ttl_ms}, {"max_messages", max_messages}}}
	});
}

Json Client::answer_session(const std::string& session_id, bool accept) {
	if (accept) {
		std::lock_guard<std::mutex> lock(mutex_);
		if (!pending_offers_.count(session_id)) throw std::runtime_error("unknown_offer");
	}
	const Json result = post_json("/session/accept", Json{
		{"client_id", client_id_}, {"session_id", session_id}, {"accept", accept}
	});
	std::lock_guard<std::mutex> lock(mutex_);
	pending_offers_.erase(session_id);
	return result;
}

Json Client::send_message(const std::string& session_id, const std::string& text, bool burn_after_read) {
	ClientSession session;
	{
		std::lock_guard<std::mutex> lock(mutex_);
		const auto it = sessions_.find(session_id);
		if (it == sessions_.end()) throw std::runtime_error("session_not_active");
		session = it->second;
	}
	const Json payload{
		{"text", text},
			{"burn_after_read", burn_after_read},
			{"copy_disabled", burn_after_read},
			{"created_at", systemtimems()}
	};
	return post_json("/session/relay", Json{
		{"client_id", client_id_},
			{"session_id", session_id},
			{"envelope", encrypt_json(session.aes_key, payload)}
	});
}

void Client::acknowledge_message(const std::string& session_id, const std::string& message_id) {
	post_json("/message/read", Json{
		{"client_id", client_id_}, {"session_id", session_id}, {"message_id", message_id}
	});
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
	if (!verify_totp_code(binding.secret_base32, code, systemtimeseconds())) return false;
	binding.confirmed = true;
	save_totp_binding(binding);
	{
		std::lock_guard<std::mutex> lock(mutex_);
		totp_binding_ = binding;
	}
	stopped_ = false;
	refresh_identity(true);
	emit_event(Json{{"type", "totp_confirmed"}, {"prefix", binding.prefix}});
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
		pending_offers_.clear();
		sessions_.clear();
	}
	stopped_ = false;
	emit_event(Json{{"type", "totp_binding_required"}, {"prefix", binding.prefix}});
}

void Client::emergency_stop() {
	post_json("/emergency/stop", Json{{"client_id", client_id_}});
	{
		std::lock_guard<std::mutex> lock(mutex_);
		temp_id_.clear();
		pending_offers_.clear();
		sessions_.clear();
	}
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
		ClientSession session;
		session.id = event["session_id"].get<std::string>();
		session.peer_temp_id = event.value("peer_temp_id", "");
		session.aes_key = derive_aes_key(keypair_.private_key.get(), event["public_key"]["key"]);
		session.expires_at = event.value("expires_at", 0LL);
		session.max_messages = event.value("max_messages", 0);
		std::lock_guard<std::mutex> lock(mutex_);
		sessions_[session.id] = std::move(session);
	}
	else if (type == "message") {
		ClientSession session;
		{
			std::lock_guard<std::mutex> lock(mutex_);
			const auto it = sessions_.find(event["session_id"].get<std::string>());
			if (it == sessions_.end()) return;
			session = it->second;
		}
		event["payload"] = decrypt_json(session.aes_key, event["envelope"]);
		event.erase("envelope");
		emit_event(event);
		return;
	}
	else if (type == "session_closed") {
		std::lock_guard<std::mutex> lock(mutex_);
		sessions_.erase(event.value("session_id", ""));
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
			if (running_) emit_error(error.what());
		}
		for (int i = 0; i < 10 && running_; ++i) {
			std::this_thread::sleep_for(std::chrono::milliseconds(100));
		}
	}
}

}
