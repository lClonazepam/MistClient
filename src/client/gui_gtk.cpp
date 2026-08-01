#include "mist/client.h"

#include <gtk/gtk.h>

#include <algorithm>
#include <cstdlib>
#include <map>
#include <memory>
#include <string>

namespace {

struct App {
	GtkWidget* window = nullptr;
	GtkWidget* temp_id = nullptr;
	GtkWidget* key = nullptr;
	GtkWidget* target_id = nullptr;
	GtkWidget* session_id = nullptr;
	GtkWidget* message = nullptr;
	GtkWidget* burn_seconds = nullptr;
	GtkWidget* keep_alive = nullptr;
	GtkWidget* log = nullptr;
	GtkTextBuffer* log_buffer = nullptr;
	std::unique_ptr<mist::Client> client;
	std::map<guint, std::string> burn_timers;
};

App app;

void append_log(const std::string& line) {
	if (!app.log_buffer) return;
	GtkTextIter end;
	gtk_text_buffer_get_end_iter(app.log_buffer, &end);
	const std::string value = line + "\n";
	gtk_text_buffer_insert(app.log_buffer, &end, value.c_str(), -1);
}

std::string entry_text(GtkWidget* entry) {
	const gchar* value = gtk_entry_get_text(GTK_ENTRY(entry));
	return value ? std::string(value) : std::string();
}

void set_entry(GtkWidget* entry, const std::string& value) {
	gtk_entry_set_text(GTK_ENTRY(entry), value.c_str());
}

bool keep_alive_checked() {
	return app.keep_alive && gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(app.keep_alive));
}

int burn_seconds_value() {
	try {
		return (std::max)(0, std::stoi(entry_text(app.burn_seconds)));
	}
	catch (...) {
		return 0;
	}
}

void update_identity() {
	if (!app.client) return;
	set_entry(app.temp_id, app.client->identity().temp_id);
}

void schedule_burn_clear(int burn_seconds, const std::string& body) {
	const guint seconds = static_cast<guint>((std::max)(1, burn_seconds));
	auto* token = new guint(0);
	const guint timer_id = g_timeout_add_seconds(seconds, [](gpointer ptr) -> gboolean {
		std::unique_ptr<guint> id(static_cast<guint*>(ptr));
		const auto it = app.burn_timers.find(*id);
		if (it != app.burn_timers.end()) {
			append_log("Burn message auto-cleared.");
			app.burn_timers.erase(it);
		}
		return FALSE;
	}, token);
	*token = timer_id;
	app.burn_timers[timer_id] = body;
	append_log("Burn message will auto-clear in " + std::to_string(seconds) + "s.");
}

gboolean on_idle_event(gpointer data) {
	std::unique_ptr<mist::Json> event(static_cast<mist::Json*>(data));
	const std::string type = event->value("type", "");
	const std::string session = event->value("session_id", "");
	if (type == "update_required") {
		append_log("Required update detected. Verifying and installing...");
		std::string error;
		if (app.client && app.client->install_update(*event, error)) {
			append_log("Update launched. Closing MIST.");
			gtk_main_quit();
		}
		else {
			append_log("Automatic update failed: " + error);
		}
	}
	else if (type == "identity_updated") {
		set_entry(app.temp_id, event->value("temp_id", ""));
	}
	else if (type == "session_offer") {
		set_entry(app.session_id, session);
		append_log("Incoming request from " + event->value("from_temp_id", "?"));
	}
	else if (type == "session_accepted" || type == "session_ready") {
		set_entry(app.session_id, session);
		append_log("Session active: " + session);
	}
	else if (type == "message") {
		const auto& payload = (*event)["payload"];
		const std::string body = payload.value("text", "");
		set_entry(app.session_id, session);
		if (payload.value("burn_after_read", false)) {
			const int burn_seconds = payload.value("burn_after_seconds", 0);
			GtkWidget* dialog = gtk_message_dialog_new(
				GTK_WINDOW(app.window), GTK_DIALOG_MODAL, GTK_MESSAGE_INFO, GTK_BUTTONS_OK,
				"%s", body.c_str());
			gtk_window_set_title(GTK_WINDOW(dialog), "Burn message");
			gtk_dialog_run(GTK_DIALOG(dialog));
			gtk_widget_destroy(dialog);
			append_log("[Burn] " + body);
			schedule_burn_clear(burn_seconds, body);
		}
		else {
			append_log("[Message] " + body);
		}
		try {
			app.client->acknowledge_message(session, event->value("message_id", ""));
		}
		catch (const std::exception& error) {
			append_log(std::string("Read receipt failed: ") + error.what());
		}
	}
	else if (type == "message_read") {
		append_log("Message was read.");
	}
	else if (type == "session_closed") {
		if (entry_text(app.session_id) == session) set_entry(app.session_id, "");
		append_log("Session closed: " + event->value("reason", ""));
		append_log("Ready for the next request.");
	}
	else if (type == "totp_confirmed") {
		update_identity();
		append_log("Authenticator binding confirmed.");
	}
	return G_SOURCE_REMOVE;
}

gboolean on_idle_error(gpointer data) {
	std::unique_ptr<std::string> error(static_cast<std::string*>(data));
	append_log("Network: " + *error);
	return G_SOURCE_REMOVE;
}

void post_event(const mist::Json& event) {
	g_idle_add(on_idle_event, new mist::Json(event));
}

void post_error(const std::string& error) {
	g_idle_add(on_idle_error, new std::string(error));
}

gboolean on_tick(gpointer) {
	update_identity();
	return TRUE;
}

void on_sync(GtkButton*, gpointer) {
	try {
		app.client->rotate_identity();
		update_identity();
		append_log("Live ID synchronized.");
	}
	catch (const std::exception& error) {
		append_log(std::string("Error: ") + error.what());
	}
}

void on_generate(GtkButton*, gpointer) {
	try {
		set_entry(app.key, app.client->generate_key()["one_time_key"].get<std::string>());
		append_log("One-time key generated.");
	}
	catch (const std::exception& error) {
		append_log(std::string("Error: ") + error.what());
	}
}

void on_redeem(GtkButton*, gpointer) {
	try {
		const auto redeemed = app.client->redeem_key(entry_text(app.key));
		const std::string temp_id = redeemed["identity"]["temp_id"].get<std::string>();
		set_entry(app.target_id, temp_id);
		const bool keep = keep_alive_checked();
		const auto created = app.client->request_session(temp_id, keep);
		set_entry(app.session_id, created["session_id"].get<std::string>());
		append_log("Convenience mode: key redeemed and connection requested.");
	}
	catch (const std::exception& error) {
		append_log(std::string("Error: ") + error.what());
	}
}

void on_connect(GtkButton*, gpointer) {
	try {
		const bool keep = keep_alive_checked();
		const auto result = app.client->request_session(entry_text(app.target_id), keep);
		set_entry(app.session_id, result["session_id"].get<std::string>());
		append_log(keep ? "Keep-alive connection request sent." : "One-shot connection request sent.");
	}
	catch (const std::exception& error) {
		append_log(std::string("Error: ") + error.what());
	}
}

void on_accept(GtkButton*, gpointer) {
	try {
		const auto result = app.client->answer_session(entry_text(app.session_id), true);
		set_entry(app.session_id, result.value("session_id", entry_text(app.session_id)));
		append_log("Session accepted.");
	}
	catch (const std::exception& error) {
		append_log(std::string("Error: ") + error.what());
	}
}

void on_decline(GtkButton*, gpointer) {
	try {
		app.client->answer_session(entry_text(app.session_id), false);
		set_entry(app.session_id, "");
		append_log("Session declined.");
	}
	catch (const std::exception& error) {
		append_log(std::string("Error: ") + error.what());
	}
}

void on_clear(GtkButton*, gpointer) {
	try {
		const std::string session_id = entry_text(app.session_id);
		if (!session_id.empty()) app.client->close_session(session_id, "user_cleared");
		else app.client->clear_local_session();
		set_entry(app.session_id, "");
		set_entry(app.message, "");
		append_log("Current session cleared. Ready for the next request.");
	}
	catch (const std::exception& error) {
		append_log(std::string("Error: ") + error.what());
	}
}

void on_send(GtkButton*, gpointer) {
	try {
		app.client->send_message(entry_text(app.session_id), entry_text(app.message), false, 0);
		set_entry(app.message, "");
		append_log("Message sent.");
	}
	catch (const std::exception& error) {
		append_log(std::string("Error: ") + error.what());
	}
}

void on_burn(GtkButton*, gpointer) {
	try {
		const int seconds = burn_seconds_value();
		app.client->send_message(entry_text(app.session_id), entry_text(app.message), true, seconds);
		set_entry(app.message, "");
		append_log(seconds > 0 ? ("Burn message sent (" + std::to_string(seconds) + "s).") : "Burn message sent.");
	}
	catch (const std::exception& error) {
		append_log(std::string("Error: ") + error.what());
	}
}

void on_stop(GtkButton*, gpointer) {
	try {
		app.client->emergency_stop();
		set_entry(app.temp_id, "");
		set_entry(app.session_id, "");
		append_log("Emergency stop enabled. Restart to resume.");
	}
	catch (const std::exception& error) {
		append_log(std::string("Error: ") + error.what());
	}
}

void on_verify(GtkButton*, gpointer data) {
	auto* code_entry = static_cast<GtkWidget*>(data);
	try {
		if (app.client->confirm_totp_binding(entry_text(code_entry))) {
			update_identity();
			append_log("Authenticator binding confirmed.");
		}
		else {
			append_log("Invalid or expired TOTP code.");
		}
	}
	catch (const std::exception& error) {
		append_log(std::string("Error: ") + error.what());
	}
}

GtkWidget* labeled_row(GtkWidget* grid, int row, const char* label, GtkWidget* field, GtkWidget* button1 = nullptr, GtkWidget* button2 = nullptr, GtkWidget* button3 = nullptr) {
	GtkWidget* lab = gtk_label_new(label);
	gtk_widget_set_halign(lab, GTK_ALIGN_START);
	gtk_grid_attach(GTK_GRID(grid), lab, 0, row, 1, 1);
	gtk_widget_set_hexpand(field, TRUE);
	gtk_grid_attach(GTK_GRID(grid), field, 1, row, 1, 1);
	int col = 2;
	if (button1) gtk_grid_attach(GTK_GRID(grid), button1, col++, row, 1, 1);
	if (button2) gtk_grid_attach(GTK_GRID(grid), button2, col++, row, 1, 1);
	if (button3) gtk_grid_attach(GTK_GRID(grid), button3, col++, row, 1, 1);
	return field;
}

}

int main(int argc, char** argv) {
	gtk_init(&argc, &argv);

	app.window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
	gtk_window_set_title(GTK_WINDOW(app.window), "MIST - Private Relay");
	gtk_window_set_default_size(GTK_WINDOW(app.window), 900, 620);
	g_signal_connect(app.window, "destroy", G_CALLBACK(gtk_main_quit), nullptr);

	GtkWidget* root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
	gtk_container_set_border_width(GTK_CONTAINER(root), 12);
	gtk_container_add(GTK_CONTAINER(app.window), root);

	GtkWidget* grid = gtk_grid_new();
	gtk_grid_set_row_spacing(GTK_GRID(grid), 8);
	gtk_grid_set_column_spacing(GTK_GRID(grid), 8);
	gtk_box_pack_start(GTK_BOX(root), grid, FALSE, FALSE, 0);

	app.temp_id = gtk_entry_new();
	gtk_editable_set_editable(GTK_EDITABLE(app.temp_id), FALSE);
	GtkWidget* sync_btn = gtk_button_new_with_label("Sync");
	g_signal_connect(sync_btn, "clicked", G_CALLBACK(on_sync), nullptr);
	labeled_row(grid, 0, "Live ID", app.temp_id, sync_btn);

	app.key = gtk_entry_new();
	GtkWidget* gen_btn = gtk_button_new_with_label("Generate");
	GtkWidget* redeem_btn = gtk_button_new_with_label("Redeem");
	g_signal_connect(gen_btn, "clicked", G_CALLBACK(on_generate), nullptr);
	g_signal_connect(redeem_btn, "clicked", G_CALLBACK(on_redeem), nullptr);
	labeled_row(grid, 1, "One-time key", app.key, gen_btn, redeem_btn);

	app.target_id = gtk_entry_new();
	GtkWidget* connect_btn = gtk_button_new_with_label("Connect");
	app.keep_alive = gtk_check_button_new_with_label("Keep chat");
	g_signal_connect(connect_btn, "clicked", G_CALLBACK(on_connect), nullptr);
	labeled_row(grid, 2, "Target ID", app.target_id, connect_btn, app.keep_alive);

	app.session_id = gtk_entry_new();
	GtkWidget* accept_btn = gtk_button_new_with_label("Accept");
	GtkWidget* decline_btn = gtk_button_new_with_label("Decline");
	GtkWidget* clear_btn = gtk_button_new_with_label("Clear");
	g_signal_connect(accept_btn, "clicked", G_CALLBACK(on_accept), nullptr);
	g_signal_connect(decline_btn, "clicked", G_CALLBACK(on_decline), nullptr);
	g_signal_connect(clear_btn, "clicked", G_CALLBACK(on_clear), nullptr);
	labeled_row(grid, 3, "Session", app.session_id, accept_btn, decline_btn, clear_btn);

	app.message = gtk_entry_new();
	app.burn_seconds = gtk_entry_new();
	gtk_entry_set_text(GTK_ENTRY(app.burn_seconds), "30");
	gtk_entry_set_width_chars(GTK_ENTRY(app.burn_seconds), 4);
	GtkWidget* send_btn = gtk_button_new_with_label("Send");
	GtkWidget* burn_btn = gtk_button_new_with_label("Burn");
	g_signal_connect(send_btn, "clicked", G_CALLBACK(on_send), nullptr);
	g_signal_connect(burn_btn, "clicked", G_CALLBACK(on_burn), nullptr);
	labeled_row(grid, 4, "Message", app.message, app.burn_seconds, send_btn, burn_btn);

	GtkWidget* setup_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
	GtkWidget* code_entry = gtk_entry_new();
	gtk_entry_set_placeholder_text(GTK_ENTRY(code_entry), "6-digit TOTP");
	GtkWidget* verify_btn = gtk_button_new_with_label("Verify 2FA");
	GtkWidget* stop_btn = gtk_button_new_with_label("Emergency stop");
	g_signal_connect(verify_btn, "clicked", G_CALLBACK(on_verify), code_entry);
	g_signal_connect(stop_btn, "clicked", G_CALLBACK(on_stop), nullptr);
	gtk_box_pack_start(GTK_BOX(setup_box), code_entry, TRUE, TRUE, 0);
	gtk_box_pack_start(GTK_BOX(setup_box), verify_btn, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(setup_box), stop_btn, FALSE, FALSE, 0);
	gtk_box_pack_start(GTK_BOX(root), setup_box, FALSE, FALSE, 0);

	GtkWidget* scroll = gtk_scrolled_window_new(nullptr, nullptr);
	gtk_widget_set_vexpand(scroll, TRUE);
	app.log = gtk_text_view_new();
	gtk_text_view_set_editable(GTK_TEXT_VIEW(app.log), FALSE);
	gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(app.log), GTK_WRAP_WORD_CHAR);
	app.log_buffer = gtk_text_view_get_buffer(GTK_TEXT_VIEW(app.log));
	gtk_container_add(GTK_CONTAINER(scroll), app.log);
	gtk_box_pack_start(GTK_BOX(root), scroll, TRUE, TRUE, 0);

	try {
		const char* configured = std::getenv("MIST_SERVER_URL");
		const std::string server = configured ? configured : "https://pct.monster/mist-api";
		app.client = std::make_unique<mist::Client>(server, post_event, post_error);
		app.client->start();
		update_identity();
		append_log("Connected to " + server);
		append_log("Live ID auto-sync is enabled.");
		append_log("Sessions are one-shot by default. Enable Keep chat for multi-message.");
		append_log("Convenience mode: receiver Generate, sender Redeem (auto connect).");
		if (!app.client->totp_binding().confirmed) {
			append_log("Authenticator binding required. Secret: " + app.client->totp_binding().secret_base32);
			append_log("URI: " + app.client->totp_setup_uri());
		}
		g_timeout_add_seconds(1, on_tick, nullptr);
	}
	catch (const std::exception& error) {
		append_log(std::string("Startup failed: ") + error.what());
	}

	gtk_widget_show_all(app.window);
	gtk_main();
	if (app.client) app.client->stop();
	app.client.reset();
	return 0;
}
