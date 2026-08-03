#include "mist/crypto.h"
#include "mist/totp.h"

#include <chrono>
#include <iostream>
#include <map>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>

#include <httplib.h>

namespace {

using mist::Json;

void require(bool condition, const std::string& message) {
	if (!condition) throw std::runtime_error(message);
}

std::pair<std::string, std::string> split_server_url(const std::string& value) {
	const auto scheme = value.find("://");
	const auto path_start = value.find('/', scheme == std::string::npos ? 0 : scheme + 3);
	return {
		path_start == std::string::npos ? value : value.substr(0, path_start),
		path_start == std::string::npos ? std::string{} : value.substr(path_start)
	};
}

class Api {
public:
	explicit Api(std::string server) {
		auto endpoint = split_server_url(server);
		server_ = std::move(endpoint.first);
		path_prefix_ = std::move(endpoint.second);
		while (path_prefix_.size() > 1 && path_prefix_.back() == '/') path_prefix_.pop_back();
	}

	std::string add_client() {
		const std::string token = mist::randombase64url(32);
		const std::string id = "m_" + mist::sha256hex(token);
		auth_[id] = token;
		return id;
	}

	Json post(const std::string& path, const Json& body, int expected_status = 200) const {
		httplib::Client client(server_);
		client.set_connection_timeout(2, 0);
		client.set_read_timeout(5, 0);
		httplib::Headers headers;
		const std::string client_id = body.value("client_id", body.value("initiator_client_id", ""));
		if (const auto found = auth_.find(client_id); found != auth_.end()) {
			headers.emplace("Authorization", "Bearer " + found->second);
		}
		const auto response = client.Post(path_prefix_ + path, headers, body.dump(), "application/json");
		if (!response) throw std::runtime_error("request_failed:" + path);
		if (response->status != expected_status) {
			throw std::runtime_error("unexpected_status:" + path + ":" + std::to_string(response->status));
		}
		return Json::parse(response->body.empty() ? "{}" : response->body);
	}

	void wait_until_ready() const {
		for (int attempt = 0; attempt < 10; ++attempt) {
			httplib::Client client(server_);
			client.set_connection_timeout(2, 0);
			if (const auto response = client.Get(path_prefix_ + "/health"); response && response->status == 200) return;
			std::this_thread::sleep_for(std::chrono::milliseconds(100));
		}
		throw std::runtime_error("server_not_ready");
	}

private:
	std::string server_;
	std::string path_prefix_;
	std::map<std::string, std::string> auth_;
};

Json public_key(const mist::KeyPair& pair) {
	return Json{{"alg", "X25519-A256GCM"}, {"key", pair.public_key_base64}};
}

bool has_event(const Json& events, const std::string& type) {
	for (const auto& event : events) {
		if (event.value("type", "") == type) return true;
	}
	return false;
}

Json event_of_type(const Json& events, const std::string& type) {
	for (const auto& event : events) {
		if (event.value("type", "") == type) return event;
	}
	throw std::runtime_error("event_missing:" + type);
}

}

int main(int argc, char** argv) {
	try {
		Api api(argc > 1 ? argv[1] : "http://127.0.0.1:18080");
		api.wait_until_ready();
		const auto old_policy = api.post("/version/check", Json{{"client_version", "0.4.0"}});
		require(old_policy.value("update_required", false), "minimum_version_not_enforced");
		const auto current_policy = api.post("/version/check", Json{{"client_version", "0.6.6"}});
		require(!current_policy.value("update_required", true), "current_version_rejected");

		const std::string probe_id = api.add_client();
		const auto probe_packet = mist::encrypt_json(mist::randombytes(32), Json{
			{"kind", "mist_relay_probe"}, {"nonce", mist::randombase64url(18)}
		});
		const auto probe_result = api.post("/relay/handshake", Json{
			{"client_id", probe_id}, {"packet", probe_packet}, {"client_version", "0.6.6"}
		});
		require(probe_result.value("ok", false), "relay_handshake_failed");
		api.post("/relay/handshake", Json{{"client_id", probe_id}, {"packet", Json{{"alg", "none"}}}}, 422);

		const std::string alice_id = api.add_client();
		const std::string bob_id = api.add_client();
		auto alice_pair = mist::createx25519keypair();
		auto bob_pair = mist::createx25519keypair();
		auto alice_totp = mist::create_totp_binding();
		auto bob_totp = mist::create_totp_binding();
		const auto current_seconds = std::chrono::duration_cast<std::chrono::seconds>(
			std::chrono::system_clock::now().time_since_epoch()).count();
		const std::string alice_temp_id = mist::totp_identity(alice_totp, current_seconds);
		const std::string bob_temp_id = mist::totp_identity(bob_totp, current_seconds);
		api.post("/identity/refresh", Json{
			{"client_id", "m_" + std::string(64, '0')}, {"public_key", public_key(alice_pair)},
			{"temp_id", alice_temp_id}, {"client_version", "0.6.6"}
		}, 401);

		const auto alice_identity = api.post("/identity/refresh", Json{
			{"client_id", alice_id}, {"public_key", public_key(alice_pair)},
				{"temp_id", alice_temp_id}, {"rotate", true}, {"client_version", "0.6.6"}
		});
		const auto bob_identity = api.post("/identity/refresh", Json{
			{"client_id", bob_id}, {"public_key", public_key(bob_pair)},
				{"temp_id", bob_temp_id}, {"rotate", true}, {"client_version", "0.6.6"}
		});
		require(alice_identity["identity"]["temp_id"] == alice_temp_id, "alice_identity_failed");

		const auto generated = api.post("/key/generate", Json{{"client_id", bob_id}});
		const std::string one_time_key = generated["one_time_key"].get<std::string>();
		const auto redeemed = api.post("/key/redeem", Json{{"one_time_key", one_time_key}});
		require(redeemed["identity"]["client_id"] == bob_id, "one_time_key_target_mismatch");
		const auto reused = api.post("/key/redeem", Json{{"one_time_key", one_time_key}}, 422);
		require(reused.value("error", "") == "one_time_key_used", "used_key_state_missing");
		const auto key_owner_events = api.post("/inbox/poll", Json{{"client_id", bob_id}})["events"];
		require(has_event(key_owner_events, "one_time_key_used"), "key_owner_notification_missing");

		const auto created = api.post("/session/create", Json{
			{"client_id", alice_id},
				{"target_temp_id", bob_identity["identity"]["temp_id"]},
				{"preview", Json{{"kind", "text"}, {"size", 9}}},
				{"policy", Json{{"ttl_ms", 60000}, {"max_messages", 1}}}
		});
		const std::string session_id = created["session_id"].get<std::string>();

		const auto bob_offer_events = api.post("/inbox/poll", Json{{"client_id", bob_id}})["events"];
		require(has_event(bob_offer_events, "session_offer"), "session_offer_missing");
		const auto accepted_now = api.post("/session/accept", Json{{"client_id", bob_id}, {"session_id", session_id}, {"accept", true}});
		require(accepted_now.value("status", "") == "active", "accept_status_failed");
		require(accepted_now.contains("public_key"), "accept_public_key_missing");
		api.post("/session/accept", Json{{"client_id", bob_id}, {"session_id", session_id}, {"accept", true}}, 422);

		const auto alice_ready_events = api.post("/inbox/poll", Json{{"client_id", alice_id}})["events"];
		const auto bob_ready_events = api.post("/inbox/poll", Json{{"client_id", bob_id}})["events"];
		const auto accepted = event_of_type(alice_ready_events, "session_accepted");
		const auto ready = event_of_type(bob_ready_events, "session_ready");
		const auto alice_key = mist::derive_aes_key(alice_pair.private_key.get(), accepted["public_key"]["key"]);
		const auto bob_key = mist::derive_aes_key(bob_pair.private_key.get(), ready["public_key"]["key"]);
		require(alice_key == bob_key, "session_key_mismatch");

		const Json plaintext{{"text", "mist-test"}, {"burn_after_read", true}};
		const auto sent = api.post("/session/relay", Json{
			{"client_id", alice_id}, {"session_id", session_id}, {"envelope", mist::encrypt_json(alice_key, plaintext)}
		});
		const std::string message_id = sent["message_id"].get<std::string>();
		api.post("/session/relay", Json{
			{"client_id", alice_id}, {"session_id", session_id}, {"envelope", Json::object()}
		}, 422);

		const auto bob_message_events = api.post("/inbox/poll", Json{{"client_id", bob_id}})["events"];
		const auto message = event_of_type(bob_message_events, "message");
		require(mist::decrypt_json(bob_key, message["envelope"]) == plaintext, "message_decrypt_failed");
		require(has_event(bob_message_events, "session_closed"), "limit_close_missing");

		api.post("/message/read", Json{
			{"client_id", bob_id}, {"session_id", session_id}, {"message_id", message_id}
		});
		const auto alice_receipt_events = api.post("/inbox/poll", Json{{"client_id", alice_id}})["events"];
		require(has_event(alice_receipt_events, "message_read"), "final_read_receipt_missing");

		const auto persistent_key_result = api.post("/key/generate", Json{
			{"client_id", bob_id},
			{"policy", Json{{"keep_alive", true}, {"ttl_ms", 600000}, {"max_messages", 20}}}
		});
		const auto persistent_redeemed = api.post("/key/redeem", Json{
			{"one_time_key", persistent_key_result["one_time_key"]}
		});
		const auto receiver_policy_session = api.post("/session/create", Json{
			{"client_id", alice_id},
			{"target_temp_id", persistent_redeemed["identity"]["temp_id"]},
			{"policy", Json{{"keep_alive", false}, {"ttl_ms", 120000}, {"max_messages", 1}}}
		});
		const std::string receiver_policy_session_id = receiver_policy_session["session_id"].get<std::string>();
		const auto receiver_policy_offer_events = api.post("/inbox/poll", Json{{"client_id", bob_id}})["events"];
		const auto receiver_policy_offer = event_of_type(receiver_policy_offer_events, "session_offer");
		require(receiver_policy_offer["policy"].value("keep_alive", false), "receiver_policy_offer_keep_missing");
		require(receiver_policy_offer["policy"].value("max_messages", 0) == 20, "receiver_policy_offer_messages_wrong");
		const auto receiver_policy_accept = api.post("/session/accept", Json{
			{"client_id", bob_id}, {"session_id", receiver_policy_session_id}, {"accept", true}
		});
		require(receiver_policy_accept.value("keep_alive", false), "receiver_policy_accept_keep_missing");
		const auto receiver_policy_alice_events = api.post("/inbox/poll", Json{{"client_id", alice_id}})["events"];
		const auto receiver_policy_accepted = event_of_type(receiver_policy_alice_events, "session_accepted");
		require(receiver_policy_accepted.value("keep_alive", false), "receiver_policy_sender_keep_missing");
		const auto receiver_policy_key = mist::derive_aes_key(alice_pair.private_key.get(), receiver_policy_accepted["public_key"]["key"]);
		api.post("/session/relay", Json{
			{"client_id", alice_id}, {"session_id", receiver_policy_session_id},
			{"envelope", mist::encrypt_json(receiver_policy_key, Json{{"text", "first"}})}
		});
		api.post("/session/relay", Json{
			{"client_id", alice_id}, {"session_id", receiver_policy_session_id},
			{"envelope", mist::encrypt_json(receiver_policy_key, Json{{"text", "second"}})}
		});
		const std::string relay_transfer_id = mist::randombase64url(24);
		const Json relay_offer{
			{"kind", "file_offer"},
			{"version", 1},
			{"transfer_id", relay_transfer_id},
			{"name", "relay.bin"},
			{"size", 12},
			{"sha256", std::string(64, 'a')},
			{"chunk_size", 262144},
			{"chunk_count", 1},
			{"expires_at", 4102444800000LL},
			{"endpoints", Json::array()},
			{"token", mist::randombase64url(32)}
		};
		const auto relay_created = api.post("/transfer/relay/create", Json{
			{"client_id", alice_id}, {"session_id", receiver_policy_session_id}, {"offer", relay_offer}
		});
		require(relay_created["relay"].value("mode", "") == "server", "relay_create_failed");
		const Json relay_envelope = mist::encrypt_json(receiver_policy_key, Json{{"bytes", "hello-relay"}});
		api.post("/transfer/relay/chunk", Json{
			{"client_id", alice_id},
			{"session_id", receiver_policy_session_id},
			{"transfer_id", relay_transfer_id},
			{"index", 0},
			{"envelope", relay_envelope}
		});
		api.post("/transfer/relay/fetch", Json{
			{"client_id", alice_id},
			{"session_id", receiver_policy_session_id},
			{"transfer_id", relay_transfer_id},
			{"index", 0}
		}, 422);
		const auto relay_fetched = api.post("/transfer/relay/fetch", Json{
			{"client_id", bob_id},
			{"session_id", receiver_policy_session_id},
			{"transfer_id", relay_transfer_id},
			{"index", 0}
		});
		require(relay_fetched["envelope"] == relay_envelope, "relay_fetch_mismatch");

		const std::string eve_id = api.add_client();
		const std::string frank_id = api.add_client();
		auto eve_pair = mist::createx25519keypair();
		auto frank_pair = mist::createx25519keypair();
		auto eve_totp = mist::create_totp_binding();
		auto frank_totp = mist::create_totp_binding();
		const auto eve_identity = api.post("/identity/refresh", Json{
			{"client_id", eve_id}, {"public_key", public_key(eve_pair)},
			{"temp_id", mist::totp_identity(eve_totp, current_seconds)}, {"client_version", "0.6.6"}
		});
		const auto frank_identity = api.post("/identity/refresh", Json{
			{"client_id", frank_id}, {"public_key", public_key(frank_pair)},
			{"temp_id", mist::totp_identity(frank_totp, current_seconds)}, {"client_version", "0.6.6"}
		});
		const auto one_shot_direction_session = api.post("/session/create", Json{
			{"client_id", eve_id}, {"target_temp_id", frank_identity["identity"]["temp_id"]},
			{"policy", Json{{"keep_alive", true}, {"ttl_ms", 600000}, {"max_messages", 20}}}
		});
		const std::string one_shot_direction_session_id = one_shot_direction_session["session_id"].get<std::string>();
		api.post("/inbox/poll", Json{{"client_id", frank_id}});
		const auto one_shot_direction_accept = api.post("/session/accept", Json{
			{"client_id", frank_id}, {"session_id", one_shot_direction_session_id}, {"accept", true}
		});
		require(!one_shot_direction_accept.value("keep_alive", true), "one_shot_receiver_policy_overridden");
		const auto eve_offer_accepted_events = api.post("/inbox/poll", Json{{"client_id", eve_id}})["events"];
		const auto eve_offer_accepted = event_of_type(eve_offer_accepted_events, "session_accepted");
		const auto eve_one_shot_key = mist::derive_aes_key(eve_pair.private_key.get(), eve_offer_accepted["public_key"]["key"]);
		const auto frank_one_shot_key = mist::derive_aes_key(frank_pair.private_key.get(), one_shot_direction_accept["public_key"]["key"]);
		api.post("/session/relay", Json{
			{"client_id", frank_id}, {"session_id", one_shot_direction_session_id},
			{"envelope", mist::encrypt_json(frank_one_shot_key, Json{{"text", "reply-first"}})}
		}, 422);
		api.post("/session/relay", Json{
			{"client_id", eve_id}, {"session_id", one_shot_direction_session_id},
			{"envelope", mist::encrypt_json(eve_one_shot_key, Json{{"text", "sender-first"}})}
		});

		const auto emergency_key = api.post("/key/generate", Json{{"client_id", bob_id}})["one_time_key"];
		api.post("/emergency/stop", Json{{"client_id", bob_id}});
		api.post("/key/redeem", Json{{"one_time_key", emergency_key}}, 422);

		const std::string charlie_id = api.add_client();
		const std::string dave_id = api.add_client();
		auto charlie_pair = mist::createx25519keypair();
		auto dave_pair = mist::createx25519keypair();
		auto charlie_totp = mist::create_totp_binding();
		auto dave_totp = mist::create_totp_binding();
		const auto charlie_identity = api.post("/identity/refresh", Json{
			{"client_id", charlie_id}, {"public_key", public_key(charlie_pair)},
			{"temp_id", mist::totp_identity(charlie_totp, current_seconds)}, {"client_version", "0.6.6"}
		});
		const auto dave_identity = api.post("/identity/refresh", Json{
			{"client_id", dave_id}, {"public_key", public_key(dave_pair)},
			{"temp_id", mist::totp_identity(dave_totp, current_seconds)}, {"client_version", "0.6.6"}
		});
		const auto update_session = api.post("/session/create", Json{
			{"client_id", charlie_id}, {"target_temp_id", dave_identity["identity"]["temp_id"]},
			{"policy", Json{{"keep_alive", true}, {"ttl_ms", 60000}, {"max_messages", 20}}}
		});
		api.post("/inbox/poll", Json{{"client_id", dave_id}});
		api.post("/session/accept", Json{
			{"client_id", dave_id}, {"session_id", update_session["session_id"]}, {"accept", true}
		});
		api.post("/inbox/poll", Json{{"client_id", charlie_id}});
		api.post("/identity/refresh", Json{
			{"client_id", dave_id}, {"public_key", public_key(dave_pair)},
			{"temp_id", dave_identity["identity"]["temp_id"]}, {"client_version", "0.4.0"}
		}, 422);
		const auto peer_update_events = api.post("/inbox/poll", Json{{"client_id", charlie_id}})["events"];
		require(has_event(peer_update_events, "peer_update_required"), "peer_update_notice_missing");
		require(event_of_type(peer_update_events, "session_closed").value("reason", "") == "peer_outdated",
			"peer_outdated_close_missing");

		std::cout << "api flow passed\n";
		return 0;
	}
	catch (const std::exception& error) {
		std::cerr << error.what() << '\n';
		return 1;
	}
}
