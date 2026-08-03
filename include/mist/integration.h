#pragma once

#include "mist/client.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace mist::integration {

enum class RouteMode {
	P2P,
	Relay,
	Tor
};

struct ServiceOptions {
	std::string server_url = "https://pct.monster/mist-api";
	RouteMode route_mode = RouteMode::P2P;
	bool persistent_sessions = true;
	int session_ttl_ms = 600000;
	int max_messages = 20;
};

struct Message {
	std::string session_id;
	std::string message_id;
	std::string text;
	bool burn_after_read = false;
	int burn_after_seconds = 0;
	Json raw_payload = Json::object();
};

struct SessionInfo {
	std::string session_id;
	std::string peer_temp_id;
	bool persistent = false;
	int max_messages = 0;
	std::int64_t expires_at = 0;
};

struct Callbacks {
	std::function<void(const Json&)> on_event;
	std::function<void(const Message&)> on_message;
	std::function<void(const SessionInfo&)> on_session_ready;
	std::function<void(const std::string&, const std::string&)> on_session_offer;
	std::function<void(const std::string&)> on_error;
};

class SecureChannelService {
public:
	explicit SecureChannelService(ServiceOptions options = {}, Callbacks callbacks = {});
	~SecureChannelService();

	SecureChannelService(const SecureChannelService&) = delete;
	SecureChannelService& operator=(const SecureChannelService&) = delete;

	void start();
	void stop();

	bool authenticator_confirmed() const;
	std::string authenticator_setup_uri() const;
	bool confirm_authenticator(const std::string& code);
	void reset_authenticator();

	std::string client_id() const;
	std::string live_id() const;
	void rotate_live_id();

	Json create_invite();
	Json create_invite(bool persistent, int ttl_ms, int max_messages);
	Json connect_to_live_id(const std::string& live_id);
	Json connect_to_live_id(const std::string& live_id, bool persistent, int ttl_ms, int max_messages);
	Json connect_with_invite(const std::string& one_time_key);
	Json accept_session(const std::string& session_id);
	Json decline_session(const std::string& session_id);
	Json send_text(const std::string& session_id, const std::string& text);
	Json send_burn_after_read(const std::string& session_id, const std::string& text, int seconds = 0);
	Json close_session(const std::string& session_id, const std::string& reason = "product_closed");

	void set_route_mode(RouteMode mode);
	void set_server_url(const std::string& server_url);
	Json test_relay_server(const std::string& server_url = {});

	std::vector<SessionInfo> sessions() const;

private:
	void dispatch_event(const Json& event);

	ServiceOptions options_;
	Callbacks callbacks_;
	std::unique_ptr<Client> client_;
};

} // namespace mist::integration
