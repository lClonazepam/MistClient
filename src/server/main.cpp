#include "mist/crypto.h"
#include "mist/base64.h"
#include "mist/totp.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <deque>
#include <filesystem>
#include <iostream>
#include <mutex>
#include <optional>
#include <sstream>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <httplib.h>

using mist::Json;

namespace {

#ifndef MIST_SERVER_VERSION
#define MIST_SERVER_VERSION "0.6.3"
#endif

using Clock = std::chrono::steady_clock;
using TimePoint = Clock::time_point;
constexpr int kMaxJsonDepth = 32;

struct Config {
	std::string host = "0.0.0.0";
	int port = 18080;
	std::chrono::milliseconds identity_ttl{120000};
	std::chrono::milliseconds temp_grace_ttl{20000};
	std::chrono::milliseconds key_ttl{300000};
	std::chrono::milliseconds default_session_ttl{1800000};
	std::chrono::milliseconds max_session_ttl{3600000};
	std::size_t max_messages = 200;
	std::size_t max_payload_bytes = 2 * 1024 * 1024;
	std::size_t max_inbox_events = 100;
	std::string minimum_client_version = MIST_SERVER_VERSION;
	std::string latest_client_version = MIST_SERVER_VERSION;
	std::string update_url;
	std::string update_sha256;
	std::string update_signature;
	std::string windows_update_url;
	std::string windows_update_sha256;
	std::string windows_update_signature;
	std::string windows_update_file;
	std::string linux_update_url;
	std::string linux_update_sha256;
	std::string linux_update_signature;
	std::string linux_update_file;
	std::string android_update_url;
	std::string android_update_sha256;
	std::string android_update_signature;
	std::string android_update_file;
	std::string android_lite_update_url;
	std::string android_lite_update_sha256;
	std::string android_lite_update_signature;
	std::string android_lite_update_file;
};

struct SessionPolicy {
	std::chrono::milliseconds ttl{120000};
	std::size_t max_messages = 1;
	bool keep_alive = false;
};

struct Identity {
	std::string client_id;
	std::string temp_id;
	Json public_key;
	TimePoint expires_at;
	SessionPolicy session_policy;
};

struct TempRoute {
	std::string client_id;
	TimePoint expires_at;
};

struct OneTimeKey {
	std::string client_id;
	TimePoint expires_at;
	SessionPolicy session_policy;
};

struct Session {
	std::string id;
	std::string initiator_client_id;
	std::string target_client_id;
	std::string status = "pending";
	Json preview;
	TimePoint created_at;
	TimePoint expires_at;
	std::size_t max_messages = 20;
	std::size_t message_count = 0;
	bool warned = false;
	bool keep_alive = false;
};

struct ServerState {
	// TODO: Break up this祖传大锁 before HA/multi-instance: rate buckets, identities, sessions, and inboxes need separate locks or external state.
	// TODO: Persist identities, one-time keys, and resumable session metadata before claiming crash-safe transfers.
	std::mutex mutex;
	std::unordered_map<std::string, Identity> identities;
	std::unordered_map<std::string, TempRoute> temp_routes;
	std::unordered_map<std::string, OneTimeKey> one_time_keys;
	std::unordered_map<std::string, OneTimeKey> used_one_time_keys;
	std::unordered_map<std::string, Session> sessions;
	std::unordered_map<std::string, std::deque<Json>> inboxes;
	std::unordered_map<std::string, std::pair<std::size_t, TimePoint>> rate;
};

Config config;
ServerState state;

TimePoint now() {
	return Clock::now();
}

std::int64_t steady_deadline_unix_ms(TimePoint point) {
	// Deadlines live on steady_clock so NTP cannot stretch TTLs; API timestamps are wall-clock display hints only.
	const auto delta = std::chrono::duration_cast<std::chrono::milliseconds>(point - Clock::now()).count();
	const auto system_now = std::chrono::duration_cast<std::chrono::milliseconds>(
		std::chrono::system_clock::now().time_since_epoch()).count();
	return system_now + delta;
}

std::string makeonetimekey() {
	const auto a = mist::randombase64url(4);
	const auto b = mist::randombase64url(4);
	const auto c = mist::randombase64url(4);
	return a.substr(0, 5) + "-" + b.substr(0, 5) + "-" + c.substr(0, 5);
}

std::string makesessionid() {
	return mist::randombase64url(18);
}

Json error_json(const std::string& error) {
	return Json{{"error", error}};
}

std::vector<int> version_parts(const std::string& version) {
	std::vector<int> parts;
	std::stringstream input(version);
	std::string part;
	while (std::getline(input, part, '.') && parts.size() < 4) {
		try { parts.push_back(std::stoi(part)); }
		catch (...) { parts.push_back(0); }
	}
	while (parts.size() < 3) parts.push_back(0);
	return parts;
}

bool version_less(const std::string& left, const std::string& right) {
	return version_parts(left) < version_parts(right);
}

Json version_policy(const Json& body) {
	const std::string client_version = body.value("client_version", "0.0.0");
	const std::string platform = body.value("client_platform", "windows");
	const std::string flavor = body.value("client_flavor", "full");
	std::string update_url = config.update_url;
	std::string update_sha256 = config.update_sha256;
	std::string update_signature = config.update_signature;
	if (platform == "windows" && !config.windows_update_url.empty()) {
		update_url = config.windows_update_url;
		update_sha256 = config.windows_update_sha256;
		update_signature = config.windows_update_signature;
	}
	else if (platform == "linux" && !config.linux_update_url.empty()) {
		update_url = config.linux_update_url;
		update_sha256 = config.linux_update_sha256;
		update_signature = config.linux_update_signature;
	}
	else if (platform == "android" && flavor == "lite" && !config.android_lite_update_url.empty()) {
		update_url = config.android_lite_update_url;
		update_sha256 = config.android_lite_update_sha256;
		update_signature = config.android_lite_update_signature;
	}
	else if (platform == "android" && !config.android_update_url.empty()) {
		update_url = config.android_update_url;
		update_sha256 = config.android_update_sha256;
		update_signature = config.android_update_signature;
	}
	return Json{
		{"current_version", client_version},
		{"minimum_version", config.minimum_client_version},
		{"latest_version", config.latest_client_version},
		{"update_required", version_less(client_version, config.minimum_client_version)},
		{"update_available", version_less(client_version, config.latest_client_version)},
		{"update_url", update_url},
		{"update_sha256", update_sha256},
		{"update_signature", update_signature}
	};
}

void respond(httplib::Response& res, int status, const Json& body) {
	res.status = status;
	res.set_header("Cache-Control", "no-store");
	res.set_header("X-Content-Type-Options", "nosniff");
	res.set_content(body.dump(), "application/json; charset=utf-8");
}

struct JsonDepthError final : public std::runtime_error {
	JsonDepthError() : std::runtime_error("json_too_deep") {}
};

Json parse_limited_json(const std::string& body) {
	// nlohmann/json is fine, but it will still walk a nesting bomb if we let it. Cap it here, idon't need that drama.
	return Json::parse(body, [](int depth, Json::parse_event_t event, Json&) {
		if ((event == Json::parse_event_t::object_start || event == Json::parse_event_t::array_start) &&
			depth > kMaxJsonDepth) {
			throw JsonDepthError();
		}
		return true;
	});
}

std::optional<Json> parse_body(const httplib::Request& req, httplib::Response& res) {
	try {
		if (req.body.size() > config.max_payload_bytes + 65536) {
			respond(res, 413, error_json("payload_too_large"));
			return std::nullopt;
		}
		if (req.body.empty()) return Json::object();
		return parse_limited_json(req.body);
	}
	catch (const JsonDepthError&) {
		respond(res, 400, error_json("json_too_deep"));
		return std::nullopt;
	}
	catch (...) {
		respond(res, 400, error_json("invalid_json"));
		return std::nullopt;
	}
}

std::string request_origin(const httplib::Request& req) {
	const std::string forwarded = req.get_header_value("X-Real-IP");
	if (!forwarded.empty() && forwarded.size() <= 64 && std::all_of(forwarded.begin(), forwarded.end(), [](unsigned char value) {
		return std::isxdigit(value) || value == '.' || value == ':';
	})) return forwarded;
	return req.remote_addr;
}

bool rate_limit(const httplib::Request& req, httplib::Response& res,
	const std::string& client_id, std::size_t limit = 180) {
	const auto t = now();
	std::lock_guard<std::mutex> lock(state.mutex);
	if (state.rate.size() > 8192) {
		// Sweep before rejecting. Old buckets piling up is boring; false 429s are worse.
		for (auto it = state.rate.begin(); it != state.rate.end();) {
			if (it->second.second <= t) it = state.rate.erase(it);
			else ++it;
		}
		if (state.rate.size() > 16384) {
			respond(res, 429, error_json("rate_limited"));
			return false;
		}
	}
	const auto take = [&](const std::string& key, std::size_t maximum) {
		auto& bucket = state.rate[key];
		if (bucket.second <= t) {
			bucket = {1, t + std::chrono::minutes(1)};
			return true;
		}
		return ++bucket.first <= maximum;
	};
	if (!take("ip:" + request_origin(req) + ":" + req.path, client_id.empty() ? limit : limit * 8) ||
		(!client_id.empty() && !take("client:" + client_id + ":" + req.path, limit))) {
		respond(res, 429, error_json("rate_limited"));
		return false;
	}
	return true;
}

bool authenticate(const httplib::Request& req, const Json& body, httplib::Response& res) {
	const std::string client_id = body.value("client_id", body.value("initiator_client_id", ""));
	const std::string authorization = req.get_header_value("Authorization");
	if (client_id.empty() || authorization.rfind("Bearer ", 0) != 0) {
		respond(res, 401, error_json("authentication_required"));
		return false;
	}
	const std::string token = authorization.substr(7);
	try {
		if (token.size() > 64 || mist::base64_decode(token).size() != 32 ||
			client_id != "m_" + mist::sha256hex(token)) {
			respond(res, 401, error_json("authentication_failed"));
			return false;
		}
	}
	catch (...) {
		respond(res, 401, error_json("authentication_failed"));
		return false;
	}
	return true;
}

void push_event_locked(const std::string& client_id, Json event) {
	auto& inbox = state.inboxes[client_id];
	event["server_time"] = steady_deadline_unix_ms(now());
	inbox.push_back(std::move(event));
	while (inbox.size() > config.max_inbox_events) inbox.pop_front();
}

void force_client_offline_locked(const std::string& client_id) {
	for (auto it = state.sessions.begin(); it != state.sessions.end();) {
		if (it->second.initiator_client_id != client_id && it->second.target_client_id != client_id) {
			++it;
			continue;
		}
		const auto peer = it->second.initiator_client_id == client_id
			? it->second.target_client_id : it->second.initiator_client_id;
		push_event_locked(peer, Json{
			{"type", "peer_update_required"},
			{"session_id", it->second.id},
			{"minimum_version", config.minimum_client_version}
		});
		push_event_locked(peer, Json{
			{"type", "session_closed"}, {"session_id", it->second.id}, {"reason", "peer_outdated"}
		});
		it = state.sessions.erase(it);
	}
	for (auto it = state.temp_routes.begin(); it != state.temp_routes.end();) {
		if (it->second.client_id == client_id) it = state.temp_routes.erase(it);
		else ++it;
	}
	state.identities.erase(client_id);
}

Json policy_public(const SessionPolicy& policy);

Json identity_public(const Identity& identity) {
	return Json{
		{"client_id", identity.client_id},
			{"temp_id", identity.temp_id},
			{"public_key", identity.public_key},
			{"expires_at", steady_deadline_unix_ms(identity.expires_at)},
			{"policy", policy_public(identity.session_policy)}
	};
}

Identity& require_identity_locked(const std::string& client_id) {
	auto it = state.identities.find(client_id);
	if (it == state.identities.end() || it->second.expires_at <= now()) {
		state.identities.erase(client_id);
		throw std::runtime_error("identity_offline");
	}
	return it->second;
}

Identity* find_identity_by_temp_locked(const std::string& temp_id) {
	auto route_it = state.temp_routes.find(temp_id);
	if (route_it == state.temp_routes.end() || route_it->second.expires_at <= now()) {
		state.temp_routes.erase(temp_id);
		return nullptr;
	}
	auto id_it = state.identities.find(route_it->second.client_id);
	if (id_it == state.identities.end() || id_it->second.expires_at <= now()) {
		state.temp_routes.erase(temp_id);
		return nullptr;
	}
	return &id_it->second;
}

SessionPolicy session_policy(const Json& body) {
	const Json policy = body.value("policy", Json::object());
	SessionPolicy result;
	result.keep_alive = policy.value("keep_alive", false);
	const int default_ttl = result.keep_alive
		? static_cast<int>(config.default_session_ttl.count())
		: 120000;
	const int default_messages = result.keep_alive ? 20 : 1;
	const auto ttl_ms = std::clamp(
		policy.value("ttl_ms", default_ttl),
		result.keep_alive ? 60000 : 10000,
		static_cast<int>(config.max_session_ttl.count()));
	const auto max_messages = std::clamp(
		policy.value("max_messages", default_messages),
		1,
		static_cast<int>(config.max_messages));
	result.ttl = std::chrono::milliseconds(ttl_ms);
	result.max_messages = static_cast<std::size_t>(max_messages);
	return result;
}

Json policy_public(const SessionPolicy& policy) {
	return Json{
		{"ttl_ms", policy.ttl.count()},
		{"max_messages", policy.max_messages},
		{"keep_alive", policy.keep_alive}
	};
}

Json refresh_identity(const Json& body) {
	const std::string client_id = body.value("client_id", "");
	if (client_id.empty()) throw std::runtime_error("client_id_required");
	const std::string client_version = body.value("client_version", "0.0.0");
	if (version_less(client_version, config.minimum_client_version)) {
		std::lock_guard<std::mutex> lock(state.mutex);
		force_client_offline_locked(client_id);
		throw std::runtime_error("client_update_required");
	}
	const std::string requested_temp_id = body.value("temp_id", "");
	if (!mist::validtotpidentity(requested_temp_id)) throw std::runtime_error("invalid_totp_identity");
	const Json public_key = body.value("public_key", Json::object());
	if (!public_key.is_object() || public_key.value("alg", "") != "X25519-A256GCM" ||
		!public_key.contains("key") || !public_key["key"].is_string()) {
		throw std::runtime_error("public_key_required");
	}
	try {
		if (mist::base64_decode(public_key["key"].get<std::string>()).size() != 32) {
			throw std::runtime_error("public_key_invalid");
		}
	}
	catch (const std::runtime_error&) {
		throw;
	}
	catch (...) {
		throw std::runtime_error("public_key_invalid");
	}

	std::lock_guard<std::mutex> lock(state.mutex);
	const auto t = now();
	auto existing = state.identities.find(client_id);
	const std::string next_temp_id = requested_temp_id;
	auto collision = state.temp_routes.find(next_temp_id);
	if (collision != state.temp_routes.end() && collision->second.expires_at > t &&
		collision->second.client_id != client_id) {
		throw std::runtime_error("temp_id_conflict");
	}
	if (existing != state.identities.end() && existing->second.temp_id != next_temp_id) {
		auto route_it = state.temp_routes.find(existing->second.temp_id);
		// Keep the old temp id warm for a tiny grace window, because packets and UI timers are not perfectly polite.
		if (route_it != state.temp_routes.end()) route_it->second.expires_at = t + config.temp_grace_ttl;
	}

	Identity identity{client_id, next_temp_id, public_key, t + config.identity_ttl, session_policy(body)};
	state.identities[client_id] = identity;
	state.temp_routes[next_temp_id] = TempRoute{client_id, identity.expires_at};
	return Json{{"identity", identity_public(state.identities.at(client_id))}};
}

Json generate_key(const Json& body) {
	const std::string client_id = body.value("client_id", "");
	std::lock_guard<std::mutex> lock(state.mutex);
	Identity& identity = require_identity_locked(client_id);
	const std::string key = makeonetimekey();
	const auto expires = now() + config.key_ttl;
	identity.session_policy = session_policy(body);
	state.one_time_keys[mist::sha256hex(key)] = OneTimeKey{client_id, expires, identity.session_policy};
	return Json{
		{"one_time_key", key},
		{"expires_at", steady_deadline_unix_ms(expires)},
		{"policy", policy_public(identity.session_policy)}
	};
}

Json redeem_key(const Json& body) {
	const std::string key = body.value("one_time_key", "");
	std::lock_guard<std::mutex> lock(state.mutex);
	const std::string hashed = mist::sha256hex(key);
	auto it = state.one_time_keys.find(hashed);
	if (it == state.one_time_keys.end()) {
		auto used = state.used_one_time_keys.find(hashed);
		if (used != state.used_one_time_keys.end() && used->second.expires_at > now()) {
			throw std::runtime_error("one_time_key_used");
		}
		state.used_one_time_keys.erase(hashed);
		throw std::runtime_error("key_invalid_or_expired");
	}
	if (it->second.expires_at <= now()) {
		state.one_time_keys.erase(hashed);
		throw std::runtime_error("key_invalid_or_expired");
	}
	const std::string client_id = it->second.client_id;
	const auto expires_at = it->second.expires_at;
	const auto policy = it->second.session_policy;
	state.one_time_keys.erase(it);
	state.used_one_time_keys[hashed] = OneTimeKey{client_id, expires_at, policy};
	push_event_locked(client_id, Json{{"type", "one_time_key_used"}});
	Identity& identity = require_identity_locked(client_id);
	return Json{{"identity", identity_public(identity)}, {"policy", policy_public(identity.session_policy)}};
}

Json create_session(const Json& body) {
	const std::string initiator_client_id = body.value("initiator_client_id", body.value("client_id", ""));
	const std::string target_temp_id = body.value("target_temp_id", "");
	if (target_temp_id.empty()) throw std::runtime_error("target_temp_id_required");

	std::lock_guard<std::mutex> lock(state.mutex);
	Identity& initiator = require_identity_locked(initiator_client_id);
	Identity* target = find_identity_by_temp_locked(target_temp_id);
	if (!target) throw std::runtime_error("target_offline");
	if (target->client_id == initiator.client_id) throw std::runtime_error("target_self");

	const auto policy = target->session_policy;
	Session session;
	session.id = makesessionid();
	session.initiator_client_id = initiator.client_id;
	session.target_client_id = target->client_id;
	session.preview = body.value("preview", Json::object());
	session.created_at = now();
	session.expires_at = session.created_at + policy.ttl;
	session.max_messages = policy.max_messages;
	session.keep_alive = policy.keep_alive;
	state.sessions[session.id] = session;

	push_event_locked(target->client_id, Json{
		{"type", "session_offer"},
		{"session_id", session.id},
		{"from_temp_id", initiator.temp_id},
		{"public_key", initiator.public_key},
		{"preview", session.preview},
		{"policy", policy_public(policy)}
	});

	return Json{{"session_id", session.id}, {"status", "pending"}, {"target_public_key", target->public_key}};
}

Json accept_session(const Json& body) {
	const std::string client_id = body.value("client_id", "");
	const std::string session_id = body.value("session_id", "");
	const bool accept = body.value("accept", false);

	std::lock_guard<std::mutex> lock(state.mutex);
	auto it = state.sessions.find(session_id);
	if (it == state.sessions.end() || it->second.expires_at <= now()) throw std::runtime_error("session_not_found");
	Session& session = it->second;
	if (session.target_client_id != client_id) throw std::runtime_error("not_session_target");
	if (session.status != "pending") throw std::runtime_error("session_already_answered");
	Identity& target = require_identity_locked(session.target_client_id);
	Identity& initiator = require_identity_locked(session.initiator_client_id);

	if (!accept) {
		push_event_locked(initiator.client_id, Json{{"type", "session_declined"}, {"session_id", session.id}});
		state.sessions.erase(session.id);
		return Json{{"session_id", session_id}, {"status", "declined"}};
	}

	session.status = "active";
	push_event_locked(initiator.client_id, Json{
		{"type", "session_accepted"},
		{"session_id", session.id},
		{"peer_temp_id", target.temp_id},
		{"public_key", target.public_key},
		{"expires_at", steady_deadline_unix_ms(session.expires_at)},
		{"max_messages", session.max_messages},
		{"keep_alive", session.keep_alive}
	});
	push_event_locked(target.client_id, Json{
		{"type", "session_ready"},
		{"session_id", session.id},
		{"peer_temp_id", initiator.temp_id},
		{"public_key", initiator.public_key},
		{"expires_at", steady_deadline_unix_ms(session.expires_at)},
		{"max_messages", session.max_messages},
		{"keep_alive", session.keep_alive}
	});
	return Json{
		{"session_id", session_id},
		{"status", "active"},
		{"peer_temp_id", initiator.temp_id},
		{"public_key", initiator.public_key},
		{"expires_at", steady_deadline_unix_ms(session.expires_at)},
		{"max_messages", session.max_messages},
		{"keep_alive", session.keep_alive}
	};
}

Session& require_active_session_locked(const std::string& session_id) {
	auto it = state.sessions.find(session_id);
	if (it == state.sessions.end() || it->second.expires_at <= now()) {
		state.sessions.erase(session_id);
		throw std::runtime_error("session_expired");
	}
	if (it->second.status != "active") throw std::runtime_error("session_not_active");
	if (it->second.message_count >= it->second.max_messages) throw std::runtime_error("session_limit_reached");
	return it->second;
}

Session& require_receiptable_session_locked(const std::string& session_id) {
	auto it = state.sessions.find(session_id);
	if (it == state.sessions.end() || it->second.expires_at <= now()) {
		state.sessions.erase(session_id);
		throw std::runtime_error("session_expired");
	}
	if (it->second.status != "active" && it->second.status != "exhausted") {
		throw std::runtime_error("session_not_active");
	}
	return it->second;
}

std::string peer_for_locked(const Session& session, const std::string& client_id) {
	if (session.initiator_client_id == client_id) return session.target_client_id;
	if (session.target_client_id == client_id) return session.initiator_client_id;
	throw std::runtime_error("not_session_participant");
}

void maybe_warn_locked(const Session& session) {
	const auto remaining = session.max_messages > session.message_count ? session.max_messages - session.message_count : 0;
	for (const auto& client_id : {session.initiator_client_id, session.target_client_id}) {
		push_event_locked(client_id, Json{
			{"type", "session_warning"},
				{"session_id", session.id},
				{"remaining_messages", remaining},
				{"expires_at", steady_deadline_unix_ms(session.expires_at)}
		});
	}
}

Json relay_message(const Json& body) {
	const std::string client_id = body.value("client_id", "");
	const std::string session_id = body.value("session_id", "");
	const Json envelope = body.value("envelope", Json::object());
	if (!envelope.is_object() || envelope.value("alg", "") != "X25519-A256GCM" ||
		!envelope.contains("iv") || !envelope["iv"].is_string() ||
		!envelope.contains("ciphertext") || !envelope["ciphertext"].is_string() ||
		!envelope.contains("tag") || !envelope["tag"].is_string()) {
		throw std::runtime_error("invalid_envelope");
	}
	if (envelope.dump().size() > config.max_payload_bytes ||
		envelope["iv"].get_ref<const std::string&>().size() > 32 ||
		envelope["tag"].get_ref<const std::string&>().size() > 32) {
		throw std::runtime_error("payload_too_large");
	}

	std::lock_guard<std::mutex> lock(state.mutex);
	Session& session = require_active_session_locked(session_id);
	const std::string peer = peer_for_locked(session, client_id);
	if (!session.keep_alive && client_id != session.initiator_client_id) {
		throw std::runtime_error("one_shot_sender_only");
	}
	require_identity_locked(peer);
	session.message_count += 1;
	const std::string message_id = mist::randombase64url(12);
	const auto remaining = session.max_messages > session.message_count ? session.max_messages - session.message_count : 0;
	push_event_locked(peer, Json{
		{"type", "message"},
			{"session_id", session_id},
			{"message_id", message_id},
			{"envelope", envelope},
			{"remaining_messages", remaining}
	});
	if (!session.warned && session.message_count * 5 >= session.max_messages * 4) {
		session.warned = true;
		maybe_warn_locked(session);
	}
	if (session.message_count >= session.max_messages) {
		session.status = "exhausted";
		for (const auto& participant : {session.initiator_client_id, session.target_client_id}) {
			push_event_locked(participant, Json{{"type", "session_closed"}, {"session_id", session_id}, {"reason", "limit_reached"}});
		}
	}
	return Json{{"message_id", message_id}, {"remaining_messages", remaining}};
}

Json read_receipt(const Json& body) {
	const std::string client_id = body.value("client_id", "");
	const std::string session_id = body.value("session_id", "");
	const std::string message_id = body.value("message_id", "");
	std::lock_guard<std::mutex> lock(state.mutex);
	Session& session = require_receiptable_session_locked(session_id);
	const std::string peer = peer_for_locked(session, client_id);
	push_event_locked(peer, Json{{"type", "message_read"}, {"session_id", session_id}, {"message_id", message_id}});
	return Json{{"ok", true}};
}

Json extend_session(const Json& body) {
	const std::string client_id = body.value("client_id", "");
	const std::string session_id = body.value("session_id", "");
	std::lock_guard<std::mutex> lock(state.mutex);
	Session& session = require_active_session_locked(session_id);
	peer_for_locked(session, client_id);
	if (client_id != session.target_client_id) throw std::runtime_error("not_policy_owner");
	const auto policy = require_identity_locked(session.target_client_id).session_policy;
	const auto hard_max = session.created_at + config.max_session_ttl;
	session.expires_at = std::min(hard_max, now() + policy.ttl);
	session.max_messages = std::min(config.max_messages, std::max(session.max_messages, policy.max_messages));
	session.keep_alive = session.keep_alive || policy.keep_alive;
	session.warned = false;
	for (const auto& participant : {session.initiator_client_id, session.target_client_id}) {
		push_event_locked(participant, Json{
			{"type", "session_extended"},
				{"session_id", session_id},
				{"expires_at", steady_deadline_unix_ms(session.expires_at)},
				{"max_messages", session.max_messages}
		});
	}
	return Json{{"session_id", session_id}, {"expires_at", steady_deadline_unix_ms(session.expires_at)}, {"max_messages", session.max_messages}};
}

Json close_session(const Json& body) {
	const std::string client_id = body.value("client_id", "");
	const std::string session_id = body.value("session_id", "");
	const std::string reason = body.value("reason", "closed");
	std::lock_guard<std::mutex> lock(state.mutex);
	auto it = state.sessions.find(session_id);
	if (it == state.sessions.end()) return Json{{"session_id", session_id}, {"status", "closed"}};
	if (!client_id.empty()) peer_for_locked(it->second, client_id);
	const auto a = it->second.initiator_client_id;
	const auto b = it->second.target_client_id;
	state.sessions.erase(it);
	push_event_locked(a, Json{{"type", "session_closed"}, {"session_id", session_id}, {"reason", reason}});
	push_event_locked(b, Json{{"type", "session_closed"}, {"session_id", session_id}, {"reason", reason}});
	return Json{{"session_id", session_id}, {"status", "closed"}};
}

Json poll_inbox(const Json& body) {
	const std::string client_id = body.value("client_id", "");
	std::lock_guard<std::mutex> lock(state.mutex);
	require_identity_locked(client_id);
	Json events = Json::array();
	auto& inbox = state.inboxes[client_id];
	while (!inbox.empty()) {
		events.push_back(std::move(inbox.front()));
		inbox.pop_front();
	}
	return Json{{"events", events}};
}

Json emergency_stop(const Json& body) {
	const std::string client_id = body.value("client_id", "");
	std::lock_guard<std::mutex> lock(state.mutex);
	if (auto id_it = state.identities.find(client_id); id_it != state.identities.end()) {
		state.temp_routes.erase(id_it->second.temp_id);
		state.identities.erase(id_it);
	}
	for (auto it = state.temp_routes.begin(); it != state.temp_routes.end();) {
		if (it->second.client_id == client_id) it = state.temp_routes.erase(it);
		else ++it;
	}
	for (auto it = state.sessions.begin(); it != state.sessions.end();) {
		if (it->second.initiator_client_id == client_id || it->second.target_client_id == client_id) {
			const auto peer = it->second.initiator_client_id == client_id ? it->second.target_client_id : it->second.initiator_client_id;
			push_event_locked(peer, Json{{"type", "session_closed"}, {"session_id", it->second.id}, {"reason", "emergency_stop"}});
			it = state.sessions.erase(it);
		}
		else {
			++it;
		}
	}
	for (auto it = state.one_time_keys.begin(); it != state.one_time_keys.end();) {
		if (it->second.client_id == client_id) it = state.one_time_keys.erase(it);
		else ++it;
	}
	state.inboxes.erase(client_id);
	return Json{{"stopped", true}};
}

void cleanup_loop() {
	while (true) {
		std::this_thread::sleep_for(std::chrono::seconds(5));
		std::lock_guard<std::mutex> lock(state.mutex);
		const auto t = now();
		for (auto it = state.identities.begin(); it != state.identities.end();) {
			if (it->second.expires_at <= t) it = state.identities.erase(it);
			else ++it;
		}
		for (auto it = state.temp_routes.begin(); it != state.temp_routes.end();) {
			if (it->second.expires_at <= t || !state.identities.count(it->second.client_id)) it = state.temp_routes.erase(it);
			else ++it;
		}
		for (auto it = state.one_time_keys.begin(); it != state.one_time_keys.end();) {
			if (it->second.expires_at <= t) it = state.one_time_keys.erase(it);
			else ++it;
		}
		for (auto it = state.used_one_time_keys.begin(); it != state.used_one_time_keys.end();) {
			if (it->second.expires_at <= t) it = state.used_one_time_keys.erase(it);
			else ++it;
		}
		for (auto it = state.sessions.begin(); it != state.sessions.end();) {
			if (it->second.expires_at <= t) {
				push_event_locked(it->second.initiator_client_id, Json{{"type", "session_closed"}, {"session_id", it->second.id}, {"reason", "expired"}});
				push_event_locked(it->second.target_client_id, Json{{"type", "session_closed"}, {"session_id", it->second.id}, {"reason", "expired"}});
				it = state.sessions.erase(it);
			}
			else {
				++it;
			}
		}
		for (auto it = state.rate.begin(); it != state.rate.end();) {
			if (it->second.second <= t) it = state.rate.erase(it);
			else ++it;
		}
	}
}

void post(httplib::Server& server, const std::string& path, Json (*handler)(const Json&), bool auth = true) {
	server.Post(path, [handler, auth](const httplib::Request& req, httplib::Response& res) {
		const auto body = parse_body(req, res);
		if (!body) return;
		if (auth && !authenticate(req, *body, res)) return;
		const std::string client_id = auth
			? body->value("client_id", body->value("initiator_client_id", "")) : std::string{};
		if (!rate_limit(req, res, client_id)) return;
		try {
			respond(res, 200, handler(*body));
		}
		catch (const std::exception& error) {
			respond(res, 422, error_json(error.what()));
		}
	});
}

void parse_args(int argc, char** argv) {
	for (int i = 1; i < argc; ++i) {
		const std::string arg = argv[i];
		auto next = [&]() -> std::string {
			if (i + 1 >= argc) throw std::runtime_error("missing_argument_for_" + arg);
			return argv[++i];
		};
		if (arg == "--host") config.host = next();
		else if (arg == "--port") config.port = std::stoi(next());
	}
	if (const char* port = std::getenv("PORT")) config.port = std::stoi(port);
	if (const char* host = std::getenv("HOST")) config.host = host;
	if (const char* value = std::getenv("MIST_MIN_CLIENT_VERSION")) config.minimum_client_version = value;
	if (const char* value = std::getenv("MIST_LATEST_CLIENT_VERSION")) config.latest_client_version = value;
	if (const char* value = std::getenv("MIST_UPDATE_URL")) config.update_url = value;
	if (const char* value = std::getenv("MIST_UPDATE_SHA256")) config.update_sha256 = value;
	if (const char* value = std::getenv("MIST_UPDATE_SIGNATURE")) config.update_signature = value;
	if (const char* value = std::getenv("MIST_UPDATE_URL_WINDOWS")) config.windows_update_url = value;
	if (const char* value = std::getenv("MIST_UPDATE_SHA256_WINDOWS")) config.windows_update_sha256 = value;
	if (const char* value = std::getenv("MIST_UPDATE_SIGNATURE_WINDOWS")) config.windows_update_signature = value;
	if (const char* value = std::getenv("MIST_UPDATE_FILE_WINDOWS")) config.windows_update_file = value;
	if (const char* value = std::getenv("MIST_UPDATE_URL_LINUX")) config.linux_update_url = value;
	if (const char* value = std::getenv("MIST_UPDATE_SHA256_LINUX")) config.linux_update_sha256 = value;
	if (const char* value = std::getenv("MIST_UPDATE_SIGNATURE_LINUX")) config.linux_update_signature = value;
	if (const char* value = std::getenv("MIST_UPDATE_FILE_LINUX")) config.linux_update_file = value;
	if (const char* value = std::getenv("MIST_UPDATE_URL_ANDROID")) config.android_update_url = value;
	if (const char* value = std::getenv("MIST_UPDATE_SHA256_ANDROID")) config.android_update_sha256 = value;
	if (const char* value = std::getenv("MIST_UPDATE_SIGNATURE_ANDROID")) config.android_update_signature = value;
	if (const char* value = std::getenv("MIST_UPDATE_FILE_ANDROID")) config.android_update_file = value;
	if (const char* value = std::getenv("MIST_UPDATE_URL_ANDROID_LITE")) config.android_lite_update_url = value;
	if (const char* value = std::getenv("MIST_UPDATE_SHA256_ANDROID_LITE")) config.android_lite_update_sha256 = value;
	if (const char* value = std::getenv("MIST_UPDATE_SIGNATURE_ANDROID_LITE")) config.android_lite_update_signature = value;
	if (const char* value = std::getenv("MIST_UPDATE_FILE_ANDROID_LITE")) config.android_lite_update_file = value;
}

void update_download(httplib::Server& server, const std::string& route,
	const std::string& path, const std::string& content_type) {
	server.Get(route, [path, content_type](const httplib::Request& req, httplib::Response& res) {
		if (!rate_limit(req, res, {}, 12)) return;
		if (path.empty() || !std::filesystem::is_regular_file(path)) {
			respond(res, 404, error_json("update_not_found"));
			return;
		}
		res.set_header("Cache-Control", "no-store");
		res.set_header("X-Content-Type-Options", "nosniff");
		res.set_file_content(path, content_type);
	});
}

}

int main(int argc, char** argv) {
	try {
		parse_args(argc, argv);
		httplib::Server server;
		server.set_payload_max_length(config.max_payload_bytes + 65536);
		server.set_read_timeout(15, 0);
		server.set_write_timeout(90, 0);

		server.Get("/health", [](const httplib::Request&, httplib::Response& res) {
			std::lock_guard<std::mutex> lock(state.mutex);
			respond(res, 200, Json{
				{"ok", true},
					{"identities", state.identities.size()},
					{"sessions", state.sessions.size()}
			});
		});

		post(server, "/identity/refresh", refresh_identity);
		post(server, "/version/check", version_policy, false);
		update_download(server, "/updates/windows", config.windows_update_file,
			"application/vnd.microsoft.portable-executable");
		update_download(server, "/updates/linux", config.linux_update_file,
			"application/vnd.debian.binary-package");
		update_download(server, "/updates/android", config.android_update_file,
			"application/vnd.android.package-archive");
		update_download(server, "/updates/android-lite", config.android_lite_update_file,
			"application/vnd.android.package-archive");
		post(server, "/key/generate", generate_key);
		post(server, "/key/redeem", redeem_key, false);
		post(server, "/session/create", create_session);
		post(server, "/session/accept", accept_session);
		post(server, "/session/relay", relay_message);
		post(server, "/message/read", read_receipt);
		post(server, "/session/extend", extend_session);
		post(server, "/session/close", close_session);
		post(server, "/inbox/poll", poll_inbox);
		post(server, "/emergency/stop", emergency_stop);

		std::thread(cleanup_loop).detach();
		std::cout << "mist server listening on " << config.host << ":" << config.port << std::endl;
		if (!server.listen(config.host, config.port)) {
			std::cerr << "failed to bind " << config.host << ":" << config.port << std::endl;
			return 2;
		}
		return 0;
	}
	catch (const std::exception& error) {
		std::cerr << error.what() << std::endl;
		return 1;
	}
}
