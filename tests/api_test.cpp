#include "mist/crypto.h"
#include "mist/totp.h"

#include <chrono>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>

#include <httplib.h>

namespace {

using mist::Json;

void require(bool condition, const std::string& message) {
	if (!condition) throw std::runtime_error(message);
}

class Api {
public:
	explicit Api(std::string server) : server_(std::move(server)) {}

	Json post(const std::string& path, const Json& body, int expected_status = 200) const {
		httplib::Client client(server_);
		client.set_connection_timeout(2, 0);
		client.set_read_timeout(5, 0);
		const auto response = client.Post(path, body.dump(), "application/json");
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
			if (const auto response = client.Get("/health"); response && response->status == 200) return;
			std::this_thread::sleep_for(std::chrono::milliseconds(100));
		}
		throw std::runtime_error("server_not_ready");
	}

private:
	std::string server_;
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
		const Api api(argc > 1 ? argv[1] : "http://127.0.0.1:18080");
		api.wait_until_ready();

		const std::string alice_id = mist::randombase64url(24);
		const std::string bob_id = mist::randombase64url(24);
		auto alice_pair = mist::createx25519keypair();
		auto bob_pair = mist::createx25519keypair();
		auto alice_totp = mist::create_totp_binding();
		auto bob_totp = mist::create_totp_binding();
		const auto current_seconds = std::chrono::duration_cast<std::chrono::seconds>(
			std::chrono::system_clock::now().time_since_epoch()).count();
		const std::string alice_temp_id = mist::totp_identity(alice_totp, current_seconds);
		const std::string bob_temp_id = mist::totp_identity(bob_totp, current_seconds);

		const auto alice_identity = api.post("/identity/refresh", Json{
			{"client_id", alice_id}, {"public_key", public_key(alice_pair)},
				{"temp_id", alice_temp_id}, {"rotate", true}
		});
		const auto bob_identity = api.post("/identity/refresh", Json{
			{"client_id", bob_id}, {"public_key", public_key(bob_pair)},
				{"temp_id", bob_temp_id}, {"rotate", true}
		});
		require(alice_identity["identity"]["temp_id"] == alice_temp_id, "alice_identity_failed");

		const auto generated = api.post("/key/generate", Json{{"client_id", bob_id}});
		const std::string one_time_key = generated["one_time_key"].get<std::string>();
		const auto redeemed = api.post("/key/redeem", Json{{"one_time_key", one_time_key}});
		require(redeemed["identity"]["client_id"] == bob_id, "one_time_key_target_mismatch");
		api.post("/key/redeem", Json{{"one_time_key", one_time_key}}, 422);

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

		const auto emergency_key = api.post("/key/generate", Json{{"client_id", bob_id}})["one_time_key"];
		api.post("/emergency/stop", Json{{"client_id", bob_id}});
		api.post("/key/redeem", Json{{"one_time_key", emergency_key}}, 422);

		std::cout << "api flow passed\n";
		return 0;
	}
	catch (const std::exception& error) {
		std::cerr << error.what() << '\n';
		return 1;
	}
}
