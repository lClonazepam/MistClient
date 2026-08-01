#include "mist/client.h"

#include <iostream>
#include <sstream>
#include <string>
#include <cstdlib>

namespace {

void printprompt() {
	std::cout << "\nmist> " << std::flush;
}

void printhelp() {
	std::cout
		<< "Commands:\n"
		<< "  route [p2p|relay|tor]\n"
		<< "  id\n"
		<< "  2fa\n"
		<< "  verify <6-digit-code>\n"
		<< "  reset-2fa CONFIRM\n"
		<< "  rotate\n"
		<< "  key\n"
		<< "  redeem <one-time-key>\n"
		<< "  connect <temp-id> [keep]\n"
<< "  convenience <one-time-key>\n"
		<< "  accept <session-id>\n"
		<< "  decline <session-id>\n"
		<< "  send <session-id> <text>\n"
		<< "  burn <session-id> [seconds] <text>\n"
		<< "  close [session-id]\n"
		<< "  clear [session-id]\n"
		<< "  sessions\n"
		<< "  stop\n"
		<< "  quit\n";
}

mist::ConnectionRouteMode parse_route_mode(const std::string& value) {
	if (value == "p2p" || value == "direct") return mist::ConnectionRouteMode::P2P;
	if (value == "relay" || value == "server") return mist::ConnectionRouteMode::Relay;
	if (value == "tor" || value == "onion") return mist::ConnectionRouteMode::Tor;
	throw std::runtime_error("route_must_be_p2p_relay_or_tor");
}

const char* route_mode_name(mist::ConnectionRouteMode mode) {
	switch (mode) {
	case mist::ConnectionRouteMode::P2P: return "p2p";
	case mist::ConnectionRouteMode::Relay: return "relay";
	case mist::ConnectionRouteMode::Tor: return "tor";
	}
	return "p2p";
}

void printevent(mist::Client& client, const mist::Json& event) {
	const std::string type = event.value("type", "");
	std::cout << '\n';
	if (type == "update_required") {
		std::string error;
		if (client.install_update(event, error)) {
			std::cout << "Required update downloaded and launched. Exiting.\n";
			std::exit(0);
		}
		std::cout << "Required update failed: " << error << '\n';
	}
	else if (type == "identity_updated") {
		std::cout << "Live ID updated: " << event.value("temp_id", "") << '\n';
	}
	else if (type == "totp_confirmed") {
		std::cout << "Authenticator binding confirmed.\n";
	}
	else if (type == "totp_binding_required") {
		std::cout << "Authenticator binding reset. Use 2fa and verify.\n";
	}
	else if (type == "session_offer") {
		std::cout << "Incoming request " << event.value("session_id", "")
			<< " from " << event.value("from_temp_id", "?") << '\n';
		std::cout << "Use accept or decline with this session ID.\n";
	}
	else if (type == "session_accepted" || type == "session_ready") {
		std::cout << "Session active: " << event.value("session_id", "") << '\n';
	}
	else if (type == "message") {
		const auto& payload = event["payload"];
		std::cout << "Message on " << event.value("session_id", "") << ": " << payload.value("text", "") << '\n';
		if (payload.value("burn_after_read", false)) {
			const int seconds = payload.value("burn_after_seconds", 0);
			if (seconds > 0) std::cout << "Burn-after-read message (" << seconds << "s).\n";
			else std::cout << "Burn-after-read message.\n";
		}
		try {
			client.acknowledge_message(event.value("session_id", ""), event.value("message_id", ""));
		}
		catch (const std::exception& error) {
			std::cout << "Read receipt failed: " << error.what() << '\n';
		}
	}
	else if (type == "message_read") {
		std::cout << "Read receipt: " << event.value("message_id", "") << '\n';
	}
	else if (type == "session_closed") {
		std::cout << "Session closed: " << event.value("session_id", "")
			<< " (" << event.value("reason", "") << ")\n";
	}
	else {
		std::cout << "Event: " << event.dump() << '\n';
	}
	printprompt();
}

}

int main(int argc, char** argv) {
	try {
		std::string server = "http://127.0.0.1:18080";
		mist::ConnectionRouteMode route_mode = mist::ConnectionRouteMode::P2P;
		for (int i = 1; i < argc; ++i) {
			if (std::string(argv[i]) == "--server" && i + 1 < argc) server = argv[++i];
			else if (std::string(argv[i]) == "--route" && i + 1 < argc) route_mode = parse_route_mode(argv[++i]);
		}

		mist::Client* active_client = nullptr;
		bool update_blocked = false;
		mist::Client client(server, [&](const mist::Json& event) {
			if (event.value("type", "") == "update_required") update_blocked = true;
			if (active_client) printevent(*active_client, event);
		}, [](const std::string& error) {
			std::cout << "\nPoll failed: " << error << '\n';
			printprompt();
		});
		active_client = &client;
		client.set_route_mode(route_mode);
		client.start();
		if (update_blocked) return 2;
		std::cout << "Mist C++ client connected to " << server << '\n';
		std::cout << "Route mode: " << route_mode_name(client.route_mode()) << '\n';
		if (!client.totp_binding().confirmed) {
			std::cout << "Authenticator binding required. Use 2fa, scan or enter the key, then verify the current code.\n";
		}
		printhelp();
		std::cout << "Default sessions are one-shot: one message then disconnect.\n";
		std::cout << "Convenience mode: receiver Generate key, sender uses convenience <key>.\n";

		std::string line;
		printprompt();
		while (std::getline(std::cin, line)) {
			try {
				std::istringstream input(line);
				std::string command;
				input >> command;
				if (command == "help") {
					printhelp();
				}
				else if (command == "route") {
					std::string value;
					input >> value;
					if (value.empty()) {
						std::cout << "Route mode: " << route_mode_name(client.route_mode()) << '\n';
					}
					else {
						client.set_route_mode(parse_route_mode(value));
						std::cout << "Route mode: " << route_mode_name(client.route_mode()) << '\n';
					}
				}
				else if (command == "id") {
					const auto identity = client.identity();
					std::cout << "Client ID: " << identity.client_id << '\n';
					std::cout << "Current temp ID: " << identity.temp_id << '\n';
				}
				else if (command == "2fa") {
					const auto binding = client.totp_binding();
					std::cout << "Account label: MIST-" << binding.prefix << '\n';
					std::cout << "Manual key: " << binding.secret_base32 << '\n';
					std::cout << "Setup URI: " << client.totp_setup_uri() << '\n';
					std::cout << "Confirmed: " << (binding.confirmed ? "yes" : "no") << '\n';
				}
				else if (command == "verify") {
					std::string code;
					input >> code;
					if (!client.confirm_totp_binding(code)) throw std::runtime_error("invalid_or_expired_totp_code");
					std::cout << "Authenticator binding confirmed.\n";
				}
				else if (command == "reset-2fa") {
					std::string confirmation;
					input >> confirmation;
					if (confirmation != "CONFIRM") throw std::runtime_error("use_reset-2fa_CONFIRM");
					client.reset_totp_binding();
					std::cout << "Binding replaced. Use 2fa and verify the new authenticator entry.\n";
				}
				else if (command == "rotate") {
					client.rotate_identity();
					std::cout << "Current temp ID: " << client.identity().temp_id << '\n';
				}
				else if (command == "key") {
					std::cout << "One-time key: " << client.generate_key()["one_time_key"].get<std::string>() << '\n';
				}
				else if (command == "redeem") {
					std::string key;
					input >> key;
					std::cout << "Redeemed temp ID: " << client.redeem_key(key)["identity"]["temp_id"].get<std::string>() << '\n';
				}
				else if (command == "connect") {
					std::string temp_id;
					std::string mode;
					input >> temp_id >> mode;
					const bool keep = (mode == "keep" || mode == "persist");
					std::cout << "Session request sent: " << client.request_session(temp_id, keep)["session_id"].get<std::string>()
						<< (keep ? " (keep-alive)\n" : " (one-shot)\n");
				}
				else if (command == "convenience") {
					std::string key;
					std::string mode;
					input >> key >> mode;
					const auto redeemed = client.redeem_key(key);
					const std::string temp_id = redeemed["identity"]["temp_id"].get<std::string>();
					const bool keep = (mode == "keep" || mode == "persist");
					const auto created = client.request_session(temp_id, keep);
					std::cout << "Convenience mode: redeemed " << temp_id
						<< ", session " << created["session_id"].get<std::string>()
						<< (keep ? " (keep-alive)\n" : " (one-shot)\n");
				}
				else if (command == "accept" || command == "decline") {
					std::string session_id;
					input >> session_id;
					const auto result = client.answer_session(session_id, command == "accept");
					std::cout << "Session " << result.value("status", "") << ": " << session_id << '\n';
				}
				else if (command == "send") {
					std::string session_id;
					input >> session_id;
					std::string text;
					std::getline(input, text);
					if (!text.empty() && text.front() == ' ') text.erase(text.begin());
					const auto result = client.send_message(session_id, text, false, 0);
					std::cout << "Sent message: " << result["message_id"].get<std::string>() << '\n';
				}
				else if (command == "burn") {
					std::string session_id;
					input >> session_id;
					std::string maybe_seconds;
					input >> maybe_seconds;
					int burn_seconds = 0;
					std::string text;
					if (!maybe_seconds.empty() && maybe_seconds.find_first_not_of("0123456789") == std::string::npos) {
						burn_seconds = std::stoi(maybe_seconds);
						std::getline(input, text);
					}
					else {
						text = maybe_seconds;
						std::string rest;
						std::getline(input, rest);
						if (!rest.empty()) text += rest;
					}
					if (!text.empty() && text.front() == ' ') text.erase(text.begin());
					const auto result = client.send_message(session_id, text, true, burn_seconds);
					std::cout << "Sent burn message: " << result["message_id"].get<std::string>() << '\n';
				}
				else if (command == "close") {
					std::string session_id;
					input >> session_id;
					if (session_id.empty()) {
						const auto sessions = client.sessions();
						if (sessions.empty()) throw std::runtime_error("no_active_session");
						session_id = sessions.front().id;
					}
					client.close_session(session_id, "user_closed");
					std::cout << "Session closed: " << session_id << '\n';
				}
				else if (command == "clear") {
					std::string session_id;
					input >> session_id;
					client.clear_local_session(session_id);
					std::cout << (session_id.empty() ? "All local sessions cleared.\n" : "Local session cleared.\n");
				}
				else if (command == "sessions") {
					const auto sessions = client.sessions();
					if (sessions.empty()) std::cout << "No active sessions.\n";
					for (const auto& session : sessions) {
						std::cout << session.id << " peer=" << session.peer_temp_id
							<< " max_messages=" << session.max_messages << '\n';
					}
				}
				else if (command == "stop") {
					client.emergency_stop();
					std::cout << "Emergency stop enabled. Restart the client to resume.\n";
				}
				else if (command == "quit" || command == "exit") {
					break;
				}
				else if (!command.empty()) {
					std::cout << "Unknown command. Use help.\n";
				}
			}
			catch (const std::exception& error) {
				std::cout << "Error: " << error.what() << '\n';
			}
			printprompt();
		}
		client.stop();
		return 0;
	}
	catch (const std::exception& error) {
		std::cerr << error.what() << '\n';
		return 1;
	}
}
