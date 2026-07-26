#include "mist/client.h"

#include <iostream>
#include <sstream>
#include <string>

namespace {

void printprompt() {
	std::cout << "\nmist> " << std::flush;
}

void printhelp() {
	std::cout
		<< "Commands:\n"
		<< "  id\n"
		<< "  2fa\n"
		<< "  verify <6-digit-code>\n"
		<< "  reset-2fa CONFIRM\n"
		<< "  rotate\n"
		<< "  key\n"
		<< "  redeem <one-time-key>\n"
		<< "  connect <temp-id>\n"
		<< "  accept <session-id>\n"
		<< "  decline <session-id>\n"
		<< "  send <session-id> <text>\n"
		<< "  burn <session-id> <text>\n"
		<< "  sessions\n"
		<< "  stop\n"
		<< "  quit\n";
}

void printevent(mist::Client& client, const mist::Json& event) {
	const std::string type = event.value("type", "");
	std::cout << '\n';
	if (type == "identity_updated") {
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
		if (payload.value("burn_after_read", false)) std::cout << "Burn-after-read message.\n";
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
		for (int i = 1; i < argc; ++i) {
			if (std::string(argv[i]) == "--server" && i + 1 < argc) server = argv[++i];
		}

		mist::Client* active_client = nullptr;
		mist::Client client(server, [&](const mist::Json& event) {
			if (active_client) printevent(*active_client, event);
		}, [](const std::string& error) {
			std::cout << "\nPoll failed: " << error << '\n';
			printprompt();
		});
		active_client = &client;
		client.start();
		std::cout << "Mist C++ client connected to " << server << '\n';
		if (!client.totp_binding().confirmed) {
			std::cout << "Authenticator binding required. Use 2fa, scan or enter the key, then verify the current code.\n";
		}
		printhelp();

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
					input >> temp_id;
					std::cout << "Session request sent: " << client.request_session(temp_id)["session_id"].get<std::string>() << '\n';
				}
				else if (command == "accept" || command == "decline") {
					std::string session_id;
					input >> session_id;
					const auto result = client.answer_session(session_id, command == "accept");
					std::cout << "Session " << result.value("status", "") << ": " << session_id << '\n';
				}
				else if (command == "send" || command == "burn") {
					std::string session_id;
					input >> session_id;
					std::string text;
					std::getline(input, text);
					if (!text.empty() && text.front() == ' ') text.erase(text.begin());
					const auto result = client.send_message(session_id, text, command == "burn");
					std::cout << "Sent message: " << result["message_id"].get<std::string>() << '\n';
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
