#pragma once

#include "mist/crypto.h"
#include "mist/file_transfer.h"
#include "mist/totp.h"

#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace mist {

enum class ConnectionRouteMode {
	P2P,
	Relay,
	Tor
};

struct ClientSession {
	std::string id;
	std::string peer_temp_id;
	std::vector<std::uint8_t> aes_key;
	std::int64_t expires_at = 0;
	int max_messages = 0;
	bool keep_alive = false;
};

struct ClientIdentity {
	std::string client_id;
	std::string temp_id;
	std::int64_t expires_at = 0;
};

class Client {
public:
	using EventHandler = std::function<void(const Json&)>;
	using ErrorHandler = std::function<void(const std::string&)>;

	Client(std::string server, EventHandler on_event = {}, ErrorHandler on_error = {});
	~Client();

	Client(const Client&) = delete;
	Client& operator=(const Client&) = delete;

	void start();
	void stop();
	void rotate_identity();
	void set_receive_policy(bool keep_alive, int ttl_ms, int max_messages);
	Json publish_receive_policy(bool keep_alive, int ttl_ms, int max_messages);
	Json generate_key();
	Json generate_key(bool keep_alive, int ttl_ms, int max_messages);
	Json redeem_key(const std::string& key);
	Json request_session(const std::string& target_temp_id, bool keep_alive = false,
		int ttl_ms = 600000, int max_messages = 0);
	Json answer_session(const std::string& session_id, bool accept);
	Json send_message(const std::string& session_id, const std::string& text,
		bool burn_after_read = false, int burn_after_seconds = 0);
	Json offer_file(const std::string& session_id, const std::string& file_path);
	Json download_file(const std::string& session_id, const Json& offer,
		const std::string& destination_directory, TransferProgress progress = {});
	void acknowledge_message(const std::string& session_id, const std::string& message_id);
	Json close_session(const std::string& session_id, const std::string& reason = "closed");
	void clear_local_session(const std::string& session_id = {});
	void set_route_mode(ConnectionRouteMode mode);
	ConnectionRouteMode route_mode() const;
	void set_server_url(const std::string& server);
	std::string server_url() const;
	Json test_relay_server(const std::string& server = {});
	TotpBinding totp_binding() const;
	std::string totp_setup_uri() const;
	bool confirm_totp_binding(const std::string& code);
	void reset_totp_binding();
	void emergency_stop();
	Json check_update_policy();
	bool install_update(const Json& policy, std::string& error);

	ClientIdentity identity() const;
	std::vector<ClientSession> sessions() const;

private:
	Json post_json(const std::string& path, const Json& body);
	void refresh_identity(bool rotate);
	void poll_loop();
	void handle_event(Json event);
	void activate_session_locked(const std::string& session_id, const std::string& peer_temp_id,
		const Json& peer_public_key, std::int64_t expires_at, int max_messages, bool keep_alive);
	void emit_event(const Json& event) const;
	void emit_error(const std::string& error) const;
	void emit_update_required(const Json& policy);

	mutable std::mutex mutex_;
	std::string server_;
	std::string auth_token_;
	std::string client_id_;
	KeyPair keypair_;
	TotpBinding totp_binding_;
	std::string temp_id_;
	std::int64_t temp_expires_at_ = 0;
	std::int64_t identity_step_ = -1;
	char identity_suffix_ = 0;
	bool receive_keep_alive_ = false;
	int receive_ttl_ms_ = 120000;
	int receive_max_messages_ = 1;
	std::map<std::string, Json> pending_offers_;
	std::map<std::string, ClientSession> sessions_;
	std::map<std::string, std::vector<std::string>> session_transfers_;
	ConnectionRouteMode route_mode_ = ConnectionRouteMode::P2P;
	FileTransferManager file_transfers_;
	EventHandler on_event_;
	ErrorHandler on_error_;
	std::atomic<bool> running_{false};
	std::atomic<bool> stopped_{false};
	std::atomic<bool> update_notified_{false};
	std::thread poller_;
};

}
