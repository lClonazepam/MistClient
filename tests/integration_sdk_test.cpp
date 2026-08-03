#include "mist/integration.h"

#include <cstdlib>
#include <filesystem>
#include <stdexcept>
#include <string>

namespace {

void require(bool condition, const char* message) {
	if (!condition) throw std::runtime_error(message);
}

} // namespace

int main() {
	if (const char* home = std::getenv("USERPROFILE")) std::filesystem::create_directories(home);
	if (const char* home = std::getenv("HOME")) std::filesystem::create_directories(home);

	mist::integration::ServiceOptions options;
	options.server_url = "http://127.0.0.1:18180";
	options.route_mode = mist::integration::RouteMode::Relay;
	options.persistent_sessions = true;
	options.session_ttl_ms = 300000;
	options.max_messages = 12;

	bool event_callback_seen = false;
	mist::integration::Callbacks callbacks;
	callbacks.on_event = [&](const mist::Json& event) {
		if (event.value("type", "") == "synthetic") event_callback_seen = true;
	};

	mist::integration::SecureChannelService service(options, callbacks);
	require(!service.client_id().empty(), "client_id_missing");
	require(service.authenticator_setup_uri().find("otpauth://totp/") == 0, "setup_uri_missing");
	require(service.sessions().empty(), "sessions_should_start_empty");
	service.set_route_mode(mist::integration::RouteMode::Tor);
	service.set_server_url("http://127.0.0.1:18180");

	callbacks.on_event(mist::Json{{"type", "synthetic"}});
	require(event_callback_seen, "callback_not_callable");
	return 0;
}
