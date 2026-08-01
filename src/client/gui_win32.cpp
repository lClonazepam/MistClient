#include "mist/client.h"

#include <windows.h>
#include <commctrl.h>
#include <objbase.h>
#include <shlobj.h>
#include <shlwapi.h>

#include <qrcodegen.hpp>

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#ifndef IDI_APP_ICON
#define IDI_APP_ICON 101
#endif

namespace {

constexpr UINT kEventMessage = WM_APP + 1;
constexpr UINT kErrorMessage = WM_APP + 2;

enum ControlId {
	kTempId = 100,
	kSyncId,
	kCopyId,
	kSetup2fa,
	kKey,
	kGenerateKey,
	kRedeemKey,
	kTargetId,
	kConnect,
	kSessionId,
	kAccept,
	kDecline,
	kClearSession,
	kKeepAlive,
	kMessage,
	kBurnSeconds,
	kSend,
	kBurn,
	kLog,
	kLanguage,
	kEmergencyStop,
	kQrCode = 300,
	kSetupSecret,
	kCopySecret,
	kCopyUri,
	kVerifyCode,
	kVerifyBinding,
	kResetBinding
};

struct App {
	HWND window = nullptr;
	HWND setup_window = nullptr;
	HWND temp_id = nullptr;
	HWND key = nullptr;
	HWND target_id = nullptr;
	HWND session_id = nullptr;
	HWND message = nullptr;
	HWND burn_seconds = nullptr;
	HWND log = nullptr;
	HWND setup_secret = nullptr;
	HWND verify_code = nullptr;
	HWND qr_view = nullptr;
	HFONT font = nullptr;
	HBITMAP qr_bitmap = nullptr;
	std::vector<unsigned char> qr_modules;
	int qr_size = 0;
	bool chinese = false;
	std::unique_ptr<mist::Client> client;
	std::map<UINT_PTR, std::wstring> burn_timers;
	UINT_PTR next_burn_timer = 100;
};

App app;

const wchar_t* tr(const wchar_t* english, const wchar_t* chinese) {
	return app.chinese ? chinese : english;
}

std::wstring widen(const std::string& value) {
	if (value.empty()) return {};
	const int size = MultiByteToWideChar(CP_UTF8, 0, value.data(), static_cast<int>(value.size()), nullptr, 0);
	std::wstring result(size, L'\0');
	MultiByteToWideChar(CP_UTF8, 0, value.data(), static_cast<int>(value.size()), result.data(), size);
	return result;
}

std::string narrow(const std::wstring& value) {
	if (value.empty()) return {};
	const int size = WideCharToMultiByte(CP_UTF8, 0, value.data(), static_cast<int>(value.size()), nullptr, 0, nullptr, nullptr);
	std::string result(size, '\0');
	WideCharToMultiByte(CP_UTF8, 0, value.data(), static_cast<int>(value.size()), result.data(), size, nullptr, nullptr);
	return result;
}

std::wstring text(HWND control) {
	const int length = GetWindowTextLengthW(control);
	std::wstring result(length + 1, L'\0');
	GetWindowTextW(control, result.data(), length + 1);
	result.resize(length);
	return result;
}

void set_text(HWND control, const std::string& value) {
	SetWindowTextW(control, widen(value).c_str());
}

void append_log(const std::wstring& line) {
	if (!app.log) return;
	const int length = GetWindowTextLengthW(app.log);
	SendMessageW(app.log, EM_SETSEL, length, length);
	const std::wstring value = (length ? L"\r\n" : L"") + line;
	SendMessageW(app.log, EM_REPLACESEL, FALSE, reinterpret_cast<LPARAM>(value.c_str()));
}

HWND create_control(HWND parent, const wchar_t* klass, const wchar_t* value, DWORD style, int id) {
	HWND handle = CreateWindowExW(
		lstrcmpW(klass, WC_EDITW) == 0 ? WS_EX_CLIENTEDGE : 0,
		klass, value, WS_CHILD | WS_VISIBLE | style,
		0, 0, 100, 28, parent,
		reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
		GetModuleHandleW(nullptr), nullptr);
	SendMessageW(handle, WM_SETFONT, reinterpret_cast<WPARAM>(app.font), TRUE);
	return handle;
}

void copy_to_clipboard(const std::wstring& value) {
	if (!OpenClipboard(app.window)) return;
	EmptyClipboard();
	const SIZE_T bytes = (value.size() + 1) * sizeof(wchar_t);
	HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, bytes);
	if (memory) {
		void* target = GlobalLock(memory);
		memcpy(target, value.c_str(), bytes);
		GlobalUnlock(memory);
		SetClipboardData(CF_UNICODETEXT, memory);
	}
	CloseClipboard();
}

void set_label(HWND parent, int id, const wchar_t* english, const wchar_t* chinese) {
	SetWindowTextW(GetDlgItem(parent, id), tr(english, chinese));
}

void apply_language() {
	SetWindowTextW(app.window, app.chinese ? L"MIST - 私密通信" : L"MIST - Private Relay");
	set_label(app.window, 200, L"Live ID", L"实时 ID");
	set_label(app.window, 201, L"One-time key", L"一次性密钥");
	set_label(app.window, 202, L"Target ID", L"对方 ID");
	set_label(app.window, 203, L"Session", L"会话");
	set_label(app.window, 204, L"Message", L"消息");
	set_label(app.window, kCopyId, L"Copy", L"复制");
	set_label(app.window, kSyncId, L"Sync", L"同步");
	set_label(app.window, kSetup2fa, L"2FA setup", L"绑定 2FA");
	set_label(app.window, kGenerateKey, L"Generate", L"生成");
	set_label(app.window, kRedeemKey, L"Redeem", L"兑换");
	set_label(app.window, kConnect, L"Connect", L"连接");
	set_label(app.window, kAccept, L"Accept", L"接受");
	set_label(app.window, kDecline, L"Decline", L"拒绝");
	set_label(app.window, kClearSession, L"Clear", L"清空会话");
	set_label(app.window, kKeepAlive, L"Keep chat", L"保持对话");
	set_label(app.window, 205, L"Burn sec", L"焚毁秒");
	set_label(app.window, kSend, L"Send", L"发送");
	set_label(app.window, kBurn, L"Burn", L"焚毁发送");
	set_label(app.window, kLanguage, L"中文", L"English");
	set_label(app.window, kEmergencyStop, L"Emergency stop", L"紧急断传");

	if (app.setup_window) {
		SetWindowTextW(app.setup_window, tr(L"Bind authenticator", L"绑定验证器"));
		set_label(app.setup_window, 400, L"Scan with Ente Auth or another TOTP app", L"使用 Ente Auth 或其他 TOTP 应用扫码");
		set_label(app.setup_window, 401, L"Manual setup key", L"手动绑定密钥");
		set_label(app.setup_window, kCopySecret, L"Copy key", L"复制密钥");
		set_label(app.setup_window, kCopyUri, L"Copy URI", L"复制 URI");
		set_label(app.setup_window, 402, L"Enter the current 6-digit code to confirm", L"输入验证器当前 6 位代码完成确认");
		set_label(app.setup_window, kVerifyBinding, L"Verify and bind", L"验证并绑定");
		set_label(app.setup_window, kResetBinding, L"Replace binding", L"更换绑定");
	}
}

void layout_controls(int width, int height) {
	const int margin = 18;
	const int label_width = 92;
	const int button_width = 96;
	const int gap = 8;
	const int field_x = margin + label_width;
	const int field_width = width - field_x - margin - button_width * 2 - gap * 2;
	const int id_field_width = width - field_x - margin - button_width * 3 - gap * 3;
	int y = 18;
	auto move = [](int id, int x, int top, int w, int h = 28) {
		MoveWindow(GetDlgItem(app.window, id), x, top, w, h, TRUE);
	};
	auto label = [&](int id, int top) { move(id, margin, top + 5, label_width - gap, 22); };

	label(200, y);
	move(kTempId, field_x, y, id_field_width);
	move(kCopyId, field_x + id_field_width + gap, y, button_width);
	move(kSyncId, field_x + id_field_width + gap * 2 + button_width, y, button_width);
	move(kSetup2fa, field_x + id_field_width + gap * 3 + button_width * 2, y, button_width);
	y += 38;

	label(201, y);
	move(kKey, field_x, y, field_width);
	move(kGenerateKey, field_x + field_width + gap, y, button_width);
	move(kRedeemKey, field_x + field_width + gap * 2 + button_width, y, button_width);
	y += 38;

	label(202, y);
	move(kTargetId, field_x, y, field_width + button_width + gap);
	move(kConnect, field_x + field_width + gap * 2 + button_width, y, button_width);
		move(kKeepAlive, field_x + field_width + gap * 3 + button_width * 2, y, button_width + 20);
	y += 38;

	label(203, y);
	const int session_field_width = max(120, field_width - button_width - gap);
	move(kSessionId, field_x, y, session_field_width);
	move(kAccept, field_x + session_field_width + gap, y, button_width);
	move(kDecline, field_x + session_field_width + gap * 2 + button_width, y, button_width);
	move(kClearSession, field_x + session_field_width + gap * 3 + button_width * 2, y, button_width);
	y += 38;

	label(204, y);
	move(kMessage, field_x, y, max(120, field_width - 78));
	move(205, field_x + max(120, field_width - 78) + gap, y + 5, 58, 22);
	move(kBurnSeconds, field_x + max(120, field_width - 78) + gap + 60, y, 54);
	move(kSend, field_x + field_width + gap, y, button_width);
	move(kBurn, field_x + field_width + gap * 2 + button_width, y, button_width);
	y += 42;

	move(kLog, margin, y, width - margin * 2, height - y - 60);
	move(kLanguage, margin, height - 42, 100, 28);
	move(kEmergencyStop, width - margin - 150, height - 42, 150, 28);
}

void clear_qr_bitmap() {
	HBITMAP previous = nullptr;
	if (app.qr_view) previous = reinterpret_cast<HBITMAP>(SendMessageW(app.qr_view, STM_SETIMAGE, IMAGE_BITMAP, 0));
	if (previous) DeleteObject(previous);
	if (app.qr_bitmap && app.qr_bitmap != previous) DeleteObject(app.qr_bitmap);
	app.qr_bitmap = nullptr;
}

HBITMAP create_qr_bitmap(int pixel_size) {
	if (app.qr_size <= 0 || pixel_size <= 0) return nullptr;
	const int quiet = 4;
	const int total = app.qr_size + quiet * 2;
	const int scale = max(1, pixel_size / total);
	const int bitmap_size = total * scale;

	BITMAPINFO info{};
	info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
	info.bmiHeader.biWidth = bitmap_size;
	info.bmiHeader.biHeight = -bitmap_size;
	info.bmiHeader.biPlanes = 1;
	info.bmiHeader.biBitCount = 32;
	info.bmiHeader.biCompression = BI_RGB;

	void* bits = nullptr;
	HBITMAP bitmap = CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
	if (!bitmap || !bits) {
		if (bitmap) DeleteObject(bitmap);
		return nullptr;
	}

	auto* pixels = static_cast<std::uint32_t*>(bits);
	const std::uint32_t white = 0x00FFFFFF;
	const std::uint32_t black = 0x00000000;
	for (int i = 0; i < bitmap_size * bitmap_size; ++i) pixels[i] = white;

	for (int y = 0; y < app.qr_size; ++y) {
		for (int x = 0; x < app.qr_size; ++x) {
			if (!app.qr_modules[y * app.qr_size + x]) continue;
			const int left = (x + quiet) * scale;
			const int top = (y + quiet) * scale;
			for (int dy = 0; dy < scale; ++dy) {
				for (int dx = 0; dx < scale; ++dx) {
					pixels[(top + dy) * bitmap_size + left + dx] = black;
				}
			}
		}
	}
	return bitmap;
}

void update_qr_code() {
	if (!app.client) return;
	const auto qr = qrcodegen::QrCode::encodeText(app.client->totp_setup_uri().c_str(), qrcodegen::QrCode::Ecc::MEDIUM);
	app.qr_size = qr.getSize();
	app.qr_modules.assign(static_cast<std::size_t>(app.qr_size * app.qr_size), 0);
	for (int y = 0; y < app.qr_size; ++y) {
		for (int x = 0; x < app.qr_size; ++x) {
			app.qr_modules[static_cast<std::size_t>(y * app.qr_size + x)] = qr.getModule(x, y) ? 1 : 0;
		}
	}
	if (!app.setup_window || !app.qr_view) return;

	set_text(app.setup_secret, app.client->totp_binding().secret_base32);
	RECT bounds{};
	GetClientRect(app.qr_view, &bounds);
	int pixel_size = min(bounds.right - bounds.left, bounds.bottom - bounds.top);
	if (pixel_size <= 0) pixel_size = 200;

	HBITMAP bitmap = create_qr_bitmap(pixel_size);
	if (!bitmap) return;

	HBITMAP previous = reinterpret_cast<HBITMAP>(SendMessageW(app.qr_view, STM_SETIMAGE, IMAGE_BITMAP, reinterpret_cast<LPARAM>(bitmap)));
	if (previous) DeleteObject(previous);
	if (app.qr_bitmap && app.qr_bitmap != previous && app.qr_bitmap != bitmap) DeleteObject(app.qr_bitmap);
	app.qr_bitmap = bitmap;
	InvalidateRect(app.qr_view, nullptr, TRUE);
	UpdateWindow(app.qr_view);
}

void show_setup_window();

void post_event(const mist::Json& event) {
	PostMessageW(app.window, kEventMessage, 0, reinterpret_cast<LPARAM>(new mist::Json(event)));
}

void post_error(const std::string& error) {
	PostMessageW(app.window, kErrorMessage, 0, reinterpret_cast<LPARAM>(new std::string(error)));
}

void update_identity() {
	if (app.client) set_text(app.temp_id, app.client->identity().temp_id);
}

bool keep_alive_checked() {
	return SendMessageW(GetDlgItem(app.window, kKeepAlive), BM_GETCHECK, 0, 0) == BST_CHECKED;
}

int burn_seconds_value() {
	if (!app.burn_seconds) return 0;
	const std::wstring value = text(app.burn_seconds);
	if (value.empty()) return 0;
	try {
		return (std::max)(0, std::stoi(narrow(value)));
	}
	catch (...) {
		return 0;
	}
}

void clear_current_session(bool notify_server) {
	const std::string session_id = narrow(text(app.session_id));
	if (notify_server && app.client && !session_id.empty()) {
		try {
			app.client->close_session(session_id, "user_cleared");
		}
		catch (...) {
			app.client->clear_local_session(session_id);
		}
	}
	else if (app.client) {
		app.client->clear_local_session(session_id);
	}
	SetWindowTextW(app.session_id, L"");
	SetWindowTextW(app.message, L"");
}

void run_command(int id) {
	try {
		if (id == kSyncId) {
			app.client->rotate_identity();
			update_identity();
			append_log(tr(L"Live ID synchronized.", L"实时 ID 已同步。"));
		}
		else if (id == kCopyId) {
			copy_to_clipboard(text(app.temp_id));
			append_log(tr(L"Live ID copied.", L"实时 ID 已复制。"));
		}
		else if (id == kSetup2fa) {
			show_setup_window();
		}
		else if (id == kGenerateKey) {
			set_text(app.key, app.client->generate_key()["one_time_key"].get<std::string>());
			append_log(tr(L"One-time key generated.", L"一次性密钥已生成。"));
		}
		else if (id == kRedeemKey) {
			const auto redeemed = app.client->redeem_key(narrow(text(app.key)));
			const std::string temp_id = redeemed["identity"]["temp_id"].get<std::string>();
			set_text(app.target_id, temp_id);
			const bool keep = keep_alive_checked();
			const auto created = app.client->request_session(temp_id, keep);
			set_text(app.session_id, created["session_id"].get<std::string>());
			append_log(tr(L"Convenience mode: key redeemed and connection requested.", L"便利模式：已兑换密钥并发起连接。"));
		}
		else if (id == kConnect) {
			const bool keep = keep_alive_checked();
			const auto result = app.client->request_session(narrow(text(app.target_id)), keep);
			set_text(app.session_id, result["session_id"].get<std::string>());
			append_log(keep ? tr(L"Keep-alive connection request sent.", L"保持对话请求已发送。")
				: tr(L"One-shot connection request sent.", L"一次性连接请求已发送。"));
		}
		else if (id == kAccept || id == kDecline) {
			const bool accept = id == kAccept;
			const auto result = app.client->answer_session(narrow(text(app.session_id)), accept);
			if (accept) set_text(app.session_id, result.value("session_id", narrow(text(app.session_id))));
			else SetWindowTextW(app.session_id, L"");
			append_log(accept ? tr(L"Session accepted.", L"会话已接受。") : tr(L"Session declined.", L"会话已拒绝。"));
		}
		else if (id == kClearSession) {
			clear_current_session(true);
			append_log(tr(L"Current session cleared. Ready for the next request.", L"当前会话已清空，可接收下一个请求。"));
		}
		else if (id == kSend || id == kBurn) {
			const bool burn = id == kBurn;
			const int seconds = burn ? burn_seconds_value() : 0;
			app.client->send_message(narrow(text(app.session_id)), narrow(text(app.message)), burn, seconds);
			SetWindowTextW(app.message, L"");
			if (burn && seconds > 0) {
				append_log(std::wstring(tr(L"Burn message sent (", L"阅后即焚已发送（")) + std::to_wstring(seconds) + tr(L"s).", L"秒）。"));
			}
			else {
				append_log(burn ? tr(L"Burn message sent.", L"阅后即焚消息已发送。") : tr(L"Message sent.", L"消息已发送。"));
			}
		}
		else if (id == kLanguage) {
			app.chinese = !app.chinese;
			apply_language();
		}
		else if (id == kEmergencyStop) {
			app.client->emergency_stop();
			SetWindowTextW(app.temp_id, L"");
			SetWindowTextW(app.session_id, L"");
			append_log(tr(L"Emergency stop enabled. Restart to resume.", L"紧急断传已启用，重启客户端后恢复。"));
		}
	}
	catch (const std::exception& error) {
		append_log(std::wstring(tr(L"Error: ", L"错误：")) + widen(error.what()));
	}
}

void handle_event(const mist::Json& event) {
	const std::string type = event.value("type", "");
	const std::string session = event.value("session_id", "");
	if (type == "update_required") {
		append_log(tr(L"Required update detected. Verifying and installing...", L"检测到必须更新，正在校验并安装……"));
		std::string error;
		if (app.client && app.client->install_update(event, error)) {
			append_log(tr(L"Update launched. Closing MIST.", L"更新程序已启动，正在关闭 MIST。"));
			PostMessageW(app.window, WM_CLOSE, 0, 0);
		}
		else {
			append_log(std::wstring(tr(L"Automatic update failed: ", L"自动更新失败：")) + widen(error));
		}
	}
	else if (type == "identity_updated") {
		set_text(app.temp_id, event.value("temp_id", ""));
	}
	else if (type == "totp_binding_required") {
		SetWindowTextW(app.temp_id, L"");
		update_qr_code();
		show_setup_window();
	}
	else if (type == "totp_confirmed") {
		update_identity();
		append_log(tr(L"Authenticator binding confirmed.", L"验证器绑定已确认。"));
	}
	else if (type == "session_offer") {
		set_text(app.session_id, session);
		append_log(std::wstring(tr(L"Incoming request from ", L"收到连接请求，来自 ")) + widen(event.value("from_temp_id", "?")));
	}
	else if (type == "session_accepted" || type == "session_ready") {
		set_text(app.session_id, session);
		append_log(std::wstring(tr(L"Session active: ", L"会话已建立：")) + widen(session));
	}
	else if (type == "message") {
		const auto& payload = event["payload"];
		const bool burn = payload.value("burn_after_read", false);
		const int burn_seconds = payload.value("burn_after_seconds", 0);
		const std::wstring body = widen(payload.value("text", ""));
		set_text(app.session_id, session);
		if (burn) {
			std::wstring title = tr(L"Burn message", L"阅后即焚消息");
			if (burn_seconds > 0) title += L" (" + std::to_wstring(burn_seconds) + L"s)";
			MessageBoxW(app.window, body.c_str(), title.c_str(), MB_OK | MB_ICONINFORMATION);
			append_log(std::wstring(tr(L"[Burn] ", L"[焚毁] ")) + body);
			const int delay_ms = (std::max)(1, burn_seconds) * 1000;
			const UINT_PTR timer_id = app.next_burn_timer++;
			app.burn_timers[timer_id] = body;
			SetTimer(app.window, timer_id, static_cast<UINT>(delay_ms), nullptr);
			append_log(std::wstring(tr(L"Burn message will auto-clear in ", L"阅后即焚将在 ")) + std::to_wstring((std::max)(1, burn_seconds)) + tr(L"s.", L" 秒后自动清除。"));
			append_log(tr(L"Burn message read and cleared.", L"阅后即焚消息已读取并清除。"));
		}
		else {
			append_log(std::wstring(tr(L"[Message] ", L"[消息] ")) + body);
		}
		try {
			app.client->acknowledge_message(session, event.value("message_id", ""));
		}
		catch (const std::exception& error) {
			append_log(std::wstring(tr(L"Read receipt failed: ", L"已读回执失败：")) + widen(error.what()));
		}
	}
		else if (type == "message_read") {
		append_log(tr(L"Message was read.", L"对方已读。"));
	}
	else if (type == "session_declined") {
		append_log(tr(L"Session declined.", L"对方已拒绝会话。"));
	}
	else if (type == "session_warning") {
		append_log(tr(L"Session is near its limit.", L"会话即将达到限制。"));
	}
	else if (type == "session_closed") {
		if (narrow(text(app.session_id)) == session) SetWindowTextW(app.session_id, L"");
		append_log(std::wstring(tr(L"Session closed: ", L"会话已关闭：")) + widen(event.value("reason", "")));
		append_log(tr(L"Ready for the next request.", L"可以接收下一个请求。"));
	}
}

LRESULT CALLBACK setup_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
	if (message == WM_CREATE) {
		app.setup_window = window;
		create_control(window, WC_STATICW, L"", SS_CENTER, 400);
		app.qr_view = create_control(window, WC_STATICW, L"", SS_BITMAP | SS_CENTERIMAGE | SS_REALSIZECONTROL | SS_SUNKEN, kQrCode);
		create_control(window, WC_STATICW, L"", SS_LEFT, 401);
		app.setup_secret = create_control(window, WC_EDITW, L"", ES_AUTOHSCROLL | ES_READONLY, kSetupSecret);
		create_control(window, WC_BUTTONW, L"", BS_PUSHBUTTON, kCopySecret);
		create_control(window, WC_BUTTONW, L"", BS_PUSHBUTTON, kCopyUri);
		create_control(window, WC_STATICW, L"", SS_CENTER, 402);
		app.verify_code = create_control(window, WC_EDITW, L"", ES_CENTER | ES_NUMBER | ES_AUTOHSCROLL, kVerifyCode);
		SendMessageW(app.verify_code, EM_SETLIMITTEXT, 6, 0);
		create_control(window, WC_BUTTONW, L"", BS_DEFPUSHBUTTON, kVerifyBinding);
		create_control(window, WC_BUTTONW, L"", BS_PUSHBUTTON, kResetBinding);
		MoveWindow(GetDlgItem(window, 400), 20, 14, 380, 24, TRUE);
		MoveWindow(app.qr_view, 110, 44, 200, 200, TRUE);
		MoveWindow(GetDlgItem(window, 401), 20, 252, 380, 22, TRUE);
		MoveWindow(app.setup_secret, 20, 276, 380, 28, TRUE);
		MoveWindow(GetDlgItem(window, kCopySecret), 20, 312, 115, 28, TRUE);
		MoveWindow(GetDlgItem(window, kCopyUri), 143, 312, 115, 28, TRUE);
		MoveWindow(GetDlgItem(window, kResetBinding), 266, 312, 134, 28, TRUE);
		MoveWindow(GetDlgItem(window, 402), 20, 352, 380, 22, TRUE);
		MoveWindow(app.verify_code, 84, 380, 120, 30, TRUE);
		MoveWindow(GetDlgItem(window, kVerifyBinding), 212, 380, 150, 30, TRUE);
		apply_language();
		update_qr_code();
		return 0;
	}
	if (message == WM_COMMAND && HIWORD(wparam) == BN_CLICKED) {
		const int id = LOWORD(wparam);
		try {
			if (id == kCopySecret) {
				copy_to_clipboard(text(app.setup_secret));
			}
			else if (id == kCopyUri) {
				copy_to_clipboard(widen(app.client->totp_setup_uri()));
			}
			else if (id == kVerifyBinding) {
				if (app.client->confirm_totp_binding(narrow(text(app.verify_code)))) {
					update_identity();
					MessageBoxW(window, tr(L"Authenticator binding confirmed.", L"验证器绑定成功。"), L"MIST", MB_OK | MB_ICONINFORMATION);
					DestroyWindow(window);
				}
				else {
					MessageBoxW(window, tr(L"The code is invalid or expired.", L"验证码错误或已过期。"), L"MIST", MB_OK | MB_ICONWARNING);
				}
			}
			else if (id == kResetBinding) {
				const int answer = MessageBoxW(window,
					tr(L"Replace the current secret and revoke its live ID?", L"更换当前密钥并撤销对应实时 ID？"),
					L"MIST", MB_YESNO | MB_ICONWARNING);
				if (answer == IDYES) {
					app.client->reset_totp_binding();
					SetWindowTextW(app.verify_code, L"");
					update_qr_code();
					update_identity();
				}
			}
		}
		catch (const std::exception& error) {
			MessageBoxW(window, widen(error.what()).c_str(), L"MIST", MB_OK | MB_ICONERROR);
		}
		return 0;
	}
	if (message == WM_DESTROY) {
		KillTimer(window, 1);
		clear_qr_bitmap();
		app.setup_window = nullptr;
		app.setup_secret = nullptr;
		app.verify_code = nullptr;
		app.qr_view = nullptr;
		return 0;
	}
	return DefWindowProcW(window, message, wparam, lparam);
}

void show_setup_window() {
	if (!app.client) {
		MessageBoxW(app.window,
			tr(L"Client is not ready. Restart the app after fixing the binding file.",
				L"客户端未就绪。请处理绑定文件后重启。"),
			L"MIST", MB_OK | MB_ICONWARNING);
		return;
	}
	if (!app.setup_window) {
		app.setup_window = CreateWindowExW(
			WS_EX_DLGMODALFRAME, L"MistTotpWindow", L"MIST",
			WS_CAPTION | WS_SYSMENU,
			CW_USEDEFAULT, CW_USEDEFAULT, 438, 460,
			app.window, nullptr, GetModuleHandleW(nullptr), nullptr);
	}
	ShowWindow(app.setup_window, SW_SHOW);
	SetForegroundWindow(app.setup_window);
	update_qr_code();
}

std::wstring exe_directory() {
	wchar_t path[MAX_PATH] = {};
	GetModuleFileNameW(nullptr, path, MAX_PATH);
	PathRemoveFileSpecW(path);
	return path;
}

std::wstring exe_path() {
	wchar_t path[MAX_PATH] = {};
	GetModuleFileNameW(nullptr, path, MAX_PATH);
	return path;
}

std::wstring desktop_directory() {
	wchar_t path[MAX_PATH] = {};
	if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_DESKTOPDIRECTORY, nullptr, SHGFP_TYPE_CURRENT, path))) {
		return path;
	}
	return {};
}

bool file_exists_w(const std::wstring& path) {
	const DWORD attrs = GetFileAttributesW(path.c_str());
	return attrs != INVALID_FILE_ATTRIBUTES && !(attrs & FILE_ATTRIBUTE_DIRECTORY);
}

bool create_desktop_shortcut() {
	const std::wstring desktop = desktop_directory();
	if (desktop.empty()) return false;
	const std::wstring link_path = desktop + L"\\Mist.lnk";
	if (file_exists_w(link_path)) return true;

	HRESULT com_init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
	IShellLinkW* shell_link = nullptr;
	HRESULT hr = CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW,
		reinterpret_cast<void**>(&shell_link));
	if (FAILED(hr) || !shell_link) {
		if (com_init == S_OK) CoUninitialize();
		return false;
	}

	const std::wstring target = exe_path();
	const std::wstring work_dir = exe_directory();
	shell_link->SetPath(target.c_str());
	shell_link->SetWorkingDirectory(work_dir.c_str());
	shell_link->SetDescription(L"Mist Private Relay");
	shell_link->SetIconLocation(target.c_str(), 0);

	IPersistFile* persist = nullptr;
	hr = shell_link->QueryInterface(IID_IPersistFile, reinterpret_cast<void**>(&persist));
	bool ok = false;
	if (SUCCEEDED(hr) && persist) {
		ok = SUCCEEDED(persist->Save(link_path.c_str(), TRUE));
		persist->Release();
	}
	shell_link->Release();
	if (com_init == S_OK) CoUninitialize();
	return ok;
}

void ensure_first_run_desktop_shortcut() {
	const std::wstring marker = exe_directory() + L"\\.mist_desktop_shortcut";
	if (file_exists_w(marker)) return;
	if (create_desktop_shortcut()) {
		HANDLE file = CreateFileW(marker.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
			FILE_ATTRIBUTE_HIDDEN, nullptr);
		if (file != INVALID_HANDLE_VALUE) {
			const char note[] = "desktop shortcut created\n";
			DWORD written = 0;
			WriteFile(file, note, static_cast<DWORD>(sizeof(note) - 1), &written, nullptr);
			CloseHandle(file);
		}
		append_log(tr(L"Desktop shortcut created: Mist", L"已在桌面创建快捷方式：Mist"));
	}
}

LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
	if (message == WM_CREATE) {
		app.window = window;
		app.font = CreateFontW(-16, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
			OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
			DEFAULT_PITCH, L"Segoe UI");
		create_control(window, WC_STATICW, L"", SS_LEFT, 200);
		app.temp_id = create_control(window, WC_EDITW, L"", ES_AUTOHSCROLL | ES_READONLY, kTempId);
		create_control(window, WC_BUTTONW, L"", BS_PUSHBUTTON, kCopyId);
		create_control(window, WC_BUTTONW, L"", BS_PUSHBUTTON, kSyncId);
		create_control(window, WC_BUTTONW, L"", BS_PUSHBUTTON, kSetup2fa);
		create_control(window, WC_STATICW, L"", SS_LEFT, 201);
		app.key = create_control(window, WC_EDITW, L"", ES_AUTOHSCROLL, kKey);
		create_control(window, WC_BUTTONW, L"", BS_PUSHBUTTON, kGenerateKey);
		create_control(window, WC_BUTTONW, L"", BS_PUSHBUTTON, kRedeemKey);
		create_control(window, WC_STATICW, L"", SS_LEFT, 202);
		app.target_id = create_control(window, WC_EDITW, L"", ES_AUTOHSCROLL, kTargetId);
		create_control(window, WC_BUTTONW, L"", BS_PUSHBUTTON, kConnect);
		create_control(window, WC_BUTTONW, L"", BS_AUTOCHECKBOX, kKeepAlive);
		create_control(window, WC_STATICW, L"", SS_LEFT, 203);
		app.session_id = create_control(window, WC_EDITW, L"", ES_AUTOHSCROLL, kSessionId);
		create_control(window, WC_BUTTONW, L"", BS_PUSHBUTTON, kAccept);
		create_control(window, WC_BUTTONW, L"", BS_PUSHBUTTON, kDecline);
		create_control(window, WC_BUTTONW, L"", BS_PUSHBUTTON, kClearSession);
		create_control(window, WC_STATICW, L"", SS_LEFT, 204);
		app.message = create_control(window, WC_EDITW, L"", ES_AUTOHSCROLL, kMessage);
		create_control(window, WC_STATICW, L"", SS_LEFT, 205);
		app.burn_seconds = create_control(window, WC_EDITW, L"30", ES_NUMBER | ES_AUTOHSCROLL, kBurnSeconds);
		SendMessageW(app.burn_seconds, EM_SETLIMITTEXT, 4, 0);
		create_control(window, WC_BUTTONW, L"", BS_DEFPUSHBUTTON, kSend);
		create_control(window, WC_BUTTONW, L"", BS_PUSHBUTTON, kBurn);
		app.log = create_control(window, WC_EDITW, L"", ES_MULTILINE | ES_AUTOVSCROLL | ES_READONLY | WS_VSCROLL, kLog);
		create_control(window, WC_BUTTONW, L"", BS_PUSHBUTTON, kLanguage);
		create_control(window, WC_BUTTONW, L"", BS_PUSHBUTTON, kEmergencyStop);
		apply_language();
		return 0;
	}
	if (message == WM_SIZE) {
		layout_controls(LOWORD(lparam), HIWORD(lparam));
		return 0;
	}
	if (message == WM_TIMER) {
		if (wparam == 1) {
			update_identity();
			return 0;
		}
		const auto it = app.burn_timers.find(wparam);
		if (it != app.burn_timers.end()) {
			KillTimer(window, wparam);
			append_log(tr(L"Burn message auto-cleared.", L"阅后即焚已按时自动清除。"));
			app.burn_timers.erase(it);
			return 0;
		}
	}
	if (message == WM_GETMINMAXINFO) {
		reinterpret_cast<MINMAXINFO*>(lparam)->ptMinTrackSize = POINT{760, 560};
		return 0;
	}
	if (message == WM_COMMAND && HIWORD(wparam) == BN_CLICKED) {
		run_command(LOWORD(wparam));
		return 0;
	}
	if (message == kEventMessage) {
		std::unique_ptr<mist::Json> event(reinterpret_cast<mist::Json*>(lparam));
		handle_event(*event);
		return 0;
	}
	if (message == kErrorMessage) {
		std::unique_ptr<std::string> error(reinterpret_cast<std::string*>(lparam));
		append_log(std::wstring(tr(L"Network: ", L"网络：")) + widen(*error));
		return 0;
	}
	if (message == WM_DESTROY) {
		KillTimer(window, 1);
		if (app.setup_window) DestroyWindow(app.setup_window);
		if (app.client) app.client->stop();
		if (app.font) DeleteObject(app.font);
		PostQuitMessage(0);
		return 0;
	}
	return DefWindowProcW(window, message, wparam, lparam);
}

}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show) {
	SetProcessDPIAware();
	InitCommonControls();
	WNDCLASSEXW main_class{sizeof(WNDCLASSEXW)};
	main_class.lpfnWndProc = window_proc;
	main_class.hInstance = instance;
	main_class.hCursor = LoadCursorW(nullptr, IDC_ARROW);
	main_class.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(IDI_APP_ICON));
	if (!main_class.hIcon) main_class.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
	main_class.hIconSm = LoadIconW(instance, MAKEINTRESOURCEW(IDI_APP_ICON));
	if (!main_class.hIconSm) main_class.hIconSm = main_class.hIcon;
	main_class.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
	main_class.lpszClassName = L"MistClientWindow";
	RegisterClassExW(&main_class);

	WNDCLASSEXW setup_class = main_class;
	setup_class.lpfnWndProc = setup_proc;
	setup_class.lpszClassName = L"MistTotpWindow";
	RegisterClassExW(&setup_class);

	HWND window = CreateWindowExW(
		0, main_class.lpszClassName, L"MIST", WS_OVERLAPPEDWINDOW,
		CW_USEDEFAULT, CW_USEDEFAULT, 860, 620,
		nullptr, nullptr, instance, nullptr);
	if (!window) return 1;
	ShowWindow(window, show);
	UpdateWindow(window);
	ensure_first_run_desktop_shortcut();

	try {
		const char* configured = std::getenv("MIST_SERVER_URL");
		const std::string server = configured ? configured : "https://pct.monster/mist-api";
		app.client = std::make_unique<mist::Client>(server, post_event, post_error);
		app.client->start();
		update_identity();
		SetTimer(window, 1, 1000, nullptr);
		append_log(std::wstring(tr(L"Connected to ", L"已连接至 ")) + widen(server));
		append_log(tr(L"Live ID auto-sync is enabled.", L"实时 ID 自动同步已开启。"));
		append_log(tr(L"Sessions are one-shot by default. Enable Keep chat for multi-message.", L"默认一次性会话；勾选“保持对话”可多条消息。"));
		append_log(tr(L"Convenience mode: receiver Generate, sender Redeem (auto connect).", L"便利模式：接收方 Generate，发送方 Redeem（自动连接）。"));
		if (!app.client->totp_binding().confirmed) {
			append_log(tr(L"Authenticator binding is required before going online.", L"上线前需要先绑定验证器。"));
			show_setup_window();
		}
	}
	catch (const std::exception& error) {
		const std::wstring detail = widen(error.what());
		append_log(std::wstring(tr(L"Startup failed: ", L"启动失败：")) + detail);
		MessageBoxW(window,
			(std::wstring(tr(L"Startup failed:\n", L"启动失败：\n")) + detail).c_str(),
			L"MIST", MB_OK | MB_ICONERROR);
	}

	MSG message{};
	while (GetMessageW(&message, nullptr, 0, 0) > 0) {
		TranslateMessage(&message);
		DispatchMessageW(&message);
	}
	app.client.reset();
	return static_cast<int>(message.wParam);
}
