#include "mist/integration.h"

#include <stdexcept>
#include <utility>

namespace mist::integration {
namespace {

ConnectionRouteMode to_client_route(RouteMode mode) {
	switch (mode) {
	case RouteMode::P2P: return ConnectionRouteMode::P2P;
	case RouteMode::Relay: return ConnectionRouteMode::Relay;
	case RouteMode::Tor: return ConnectionRouteMode::Tor;
	}
	return ConnectionRouteMode::P2P;
}

SessionInfo to_session_info(const ClientSession& session) {
	return SessionInfo{
		session.id,
		session.peer_temp_id,
		session.keep_alive,
		session.max_messages,
		session.expires_at
	};
}

} // namespace

SecureChannelService::SecureChannelService(ServiceOptions options, Callbacks callbacks)
	: options_(std::move(options)),
		callbacks_(std::move(callbacks)) {
	client_ = std::make_unique<Client>(
		options_.server_url,
		[this](const Json& event) { dispatch_event(event); },
		[this](const std::string& error) {
			if (callbacks_.on_error) callbacks_.on_error(error);
		});
	client_->set_route_mode(to_client_route(options_.route_mode));
	client_->set_receive_policy(options_.persistent_sessions, options_.session_ttl_ms, options_.max_messages);
}

SecureChannelService::~SecureChannelService() = default;

void SecureChannelService::start() {
	client_->start();
}

void SecureChannelService::stop() {
	client_->stop();
}

bool SecureChannelService::authenticator_confirmed() const {
	return client_->totp_binding().confirmed;
}

std::string SecureChannelService::authenticator_setup_uri() const {
	return client_->totp_setup_uri();
}

bool SecureChannelService::confirm_authenticator(const std::string& code) {
	return client_->confirm_totp_binding(code);
}

void SecureChannelService::reset_authenticator() {
	client_->reset_totp_binding();
}

std::string SecureChannelService::client_id() const {
	return client_->identity().client_id;
}

std::string SecureChannelService::live_id() const {
	return client_->identity().temp_id;
}

void SecureChannelService::rotate_live_id() {
	client_->rotate_identity();
}

Json SecureChannelService::create_invite() {
	return create_invite(options_.persistent_sessions, options_.session_ttl_ms, options_.max_messages);
}

Json SecureChannelService::create_invite(bool persistent, int ttl_ms, int max_messages) {
	return client_->generate_key(persistent, ttl_ms, max_messages);
}

Json SecureChannelService::connect_to_live_id(const std::string& live_id) {
	return connect_to_live_id(live_id, options_.persistent_sessions, options_.session_ttl_ms, options_.max_messages);
}

Json SecureChannelService::connect_to_live_id(
	const std::string& live_id, bool persistent, int ttl_ms, int max_messages) {
	return client_->request_session(live_id, persistent, ttl_ms, max_messages);
}

Json SecureChannelService::connect_with_invite(const std::string& one_time_key) {
	const Json redeemed = client_->redeem_key(one_time_key);
	const std::string target = redeemed.at("identity").at("temp_id").get<std::string>();
	Json created = connect_to_live_id(target);
	created["redeemed_identity"] = redeemed.at("identity");
	return created;
}

Json SecureChannelService::accept_session(const std::string& session_id) {
	return client_->answer_session(session_id, true);
}

Json SecureChannelService::decline_session(const std::string& session_id) {
	return client_->answer_session(session_id, false);
}

Json SecureChannelService::send_text(const std::string& session_id, const std::string& text) {
	return client_->send_message(session_id, text, false, 0);
}

Json SecureChannelService::send_burn_after_read(
	const std::string& session_id, const std::string& text, int seconds) {
	return client_->send_message(session_id, text, true, seconds);
}

Json SecureChannelService::close_session(const std::string& session_id, const std::string& reason) {
	return client_->close_session(session_id, reason);
}

void SecureChannelService::set_route_mode(RouteMode mode) {
	options_.route_mode = mode;
	client_->set_route_mode(to_client_route(mode));
}

void SecureChannelService::set_server_url(const std::string& server_url) {
	options_.server_url = server_url;
	client_->set_server_url(server_url);
}

Json SecureChannelService::test_relay_server(const std::string& server_url) {
	return client_->test_relay_server(server_url);
}

std::vector<SessionInfo> SecureChannelService::sessions() const {
	const auto client_sessions = client_->sessions();
	std::vector<SessionInfo> result;
	result.reserve(client_sessions.size());
	for (const auto& session : client_sessions) result.push_back(to_session_info(session));
	return result;
}

void SecureChannelService::dispatch_event(const Json& event) {
	const std::string type = event.value("type", "");
	if (type == "message" && event.contains("payload")) {
		const Json& payload = event.at("payload");
		Message message;
		message.session_id = event.value("session_id", "");
		message.message_id = event.value("message_id", "");
		message.text = payload.value("text", "");
		message.burn_after_read = payload.value("burn_after_read", false);
		message.burn_after_seconds = payload.value("burn_after_seconds", 0);
		message.raw_payload = payload;
		if (callbacks_.on_message) callbacks_.on_message(message);
		if (!message.session_id.empty() && !message.message_id.empty()) {
			try {
				client_->acknowledge_message(message.session_id, message.message_id);
			}
			catch (const std::exception& error) {
				if (callbacks_.on_error) callbacks_.on_error(error.what());
			}
		}
	}
	else if (type == "session_offer") {
		if (callbacks_.on_session_offer) {
			callbacks_.on_session_offer(event.value("session_id", ""), event.value("from_temp_id", ""));
		}
	}
	else if (type == "session_accepted" || type == "session_ready") {
		if (callbacks_.on_session_ready) {
			SessionInfo session;
			session.session_id = event.value("session_id", "");
			session.peer_temp_id = event.value("peer_temp_id", event.value("from_temp_id", ""));
			session.persistent = event.value("keep_alive", false);
			session.max_messages = event.value("max_messages", 0);
			session.expires_at = event.value("expires_at", 0LL);
			callbacks_.on_session_ready(session);
		}
	}
	if (callbacks_.on_event) callbacks_.on_event(event);
}

} // namespace mist::integration
