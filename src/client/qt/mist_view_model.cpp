#include "mist_view_model.h"

#include <QClipboard>
#include <QCryptographicHash>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QNetworkInterface>
#include <QNetworkProxy>
#include <QNetworkProxyFactory>
#include <QNetworkProxyQuery>
#include <QNetworkReply>
#include <QPointer>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QWindow>
#include <QtConcurrent>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <memory>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#ifdef Q_OS_ANDROID
#include <QJniObject>
#include <QtCore/qcoreapplication_platform.h>
#endif

#ifndef MIST_CLIENT_VERSION
#define MIST_CLIENT_VERSION "dev"
#endif

namespace {

constexpr auto kUpdatePublicKey = "+JzZ+90h3g8N6D2KZhyAxqHzVuf2zngMQ2uYViyxhrQ=";
constexpr qint64 kMaxUpdateBytes = 512LL * 1024 * 1024;

struct NetworkPrivacyProbe {
	bool detected = false;
	QString detail_zh;
	QString detail_en;
	QString proxy_url;
};

QString updatePlatform() {
#ifdef Q_OS_WIN
	return QStringLiteral("windows");
#elif defined(Q_OS_ANDROID)
	return QStringLiteral("android");
#elif defined(Q_OS_IOS)
	return QStringLiteral("ios");
#elif defined(Q_OS_MACOS)
	return QStringLiteral("macos");
#else
	return QStringLiteral("linux");
#endif
}

QString updateFlavor() {
#ifdef MIST_LITE_DEFAULT_BUILD
	return QStringLiteral("lite");
#else
	return QStringLiteral("full");
#endif
}

QString updateManifest(const QString& version, const QString& url, const QString& sha256) {
	return QStringLiteral("MIST-UPDATE-V1\n%1\n%2\n%3\n%4\n%5")
		.arg(version, updatePlatform(), updateFlavor(), url, sha256.toLower());
}

#ifdef Q_OS_ANDROID
bool launchAndroidInstaller(const QString& path) {
	const QJniObject context = QNativeInterface::QAndroidApplication::context();
	if (!context.isValid()) return false;
	const QJniObject javaFile("java/io/File", "(Ljava/lang/String;)V",
		QJniObject::fromString(path).object<jstring>());
	const QJniObject packageName = context.callObjectMethod(
		"getPackageName", "()Ljava/lang/String;");
	const QJniObject authority = QJniObject::fromString(packageName.toString() + QStringLiteral(".qtprovider"));
	const QJniObject uri = QJniObject::callStaticObjectMethod(
		"androidx/core/content/FileProvider",
		"getUriForFile",
		"(Landroid/content/Context;Ljava/lang/String;Ljava/io/File;)Landroid/net/Uri;",
		context.object<jobject>(), authority.object<jstring>(), javaFile.object<jobject>());
	if (!uri.isValid()) return false;

	const QJniObject action = QJniObject::fromString(QStringLiteral("android.intent.action.VIEW"));
	const QJniObject intent("android/content/Intent",
		"(Ljava/lang/String;Landroid/net/Uri;)V",
		action.object<jstring>(), uri.object<jobject>());
	const QJniObject mime = QJniObject::fromString(
		QStringLiteral("application/vnd.android.package-archive"));
	intent.callObjectMethod("setDataAndType",
		"(Landroid/net/Uri;Ljava/lang/String;)Landroid/content/Intent;",
		uri.object<jobject>(), mime.object<jstring>());
	intent.callObjectMethod("addFlags", "(I)Landroid/content/Intent;",
		static_cast<jint>(0x10000000 | 0x00000001));
	context.callMethod<void>("startActivity",
		"(Landroid/content/Intent;)V", intent.object<jobject>());
	return true;
}
#endif

bool trustedUpdateUrl(const QUrl& url) {
	return url.isValid() && url.scheme() == QStringLiteral("https") &&
		(url.host() == QStringLiteral("pct.monster") || url.host() == QStringLiteral("www.pct.monster")) &&
		(url.port(-1) == -1 || url.port() == 443) && url.userInfo().isEmpty() &&
		url.fragment().isEmpty() && (url.path().startsWith(QStringLiteral("/mist-api/updates/")) ||
			url.path().startsWith(QStringLiteral("/release/mist/")));
}

bool proxyTypeIsActive(QNetworkProxy::ProxyType type) {
	return type != QNetworkProxy::NoProxy && type != QNetworkProxy::DefaultProxy;
}

QString proxyUrl(const QNetworkProxy& proxy) {
	if (proxy.hostName().isEmpty() ||
		(proxy.type() != QNetworkProxy::HttpProxy && proxy.type() != QNetworkProxy::HttpCachingProxy)) {
		return {};
	}
	QUrl url;
	url.setScheme(QStringLiteral("http"));
	url.setHost(proxy.hostName());
	url.setPort(proxy.port());
	if (!proxy.user().isEmpty()) {
		url.setUserName(proxy.user());
		url.setPassword(proxy.password());
	}
	return QString::fromUtf8(url.toEncoded());
}

QString normalizeHttpProxyEndpoint(QString endpoint) {
	endpoint = endpoint.trimmed();
	if (endpoint.isEmpty()) return {};
	if (endpoint.contains(QLatin1Char('='))) {
		for (const QString& raw_part : endpoint.split(QLatin1Char(';'), Qt::SkipEmptyParts)) {
			const QString part = raw_part.trimmed();
			const int equals = part.indexOf(QLatin1Char('='));
			if (equals <= 0) continue;
			const QString key = part.left(equals).trimmed().toLower();
			const QString value = part.mid(equals + 1).trimmed();
			if ((key == QStringLiteral("https") || key == QStringLiteral("http")) && !value.isEmpty()) {
				return normalizeHttpProxyEndpoint(value);
			}
		}
		return {};
	}
	if (!endpoint.contains(QStringLiteral("://"))) endpoint.prepend(QStringLiteral("http://"));
	const QUrl url(endpoint);
	if (!url.isValid() || url.host().isEmpty() || url.port() <= 0) return {};
	QUrl normalized;
	normalized.setScheme(QStringLiteral("http"));
	normalized.setHost(url.host());
	normalized.setPort(url.port());
	if (!url.userName().isEmpty()) {
		normalized.setUserName(url.userName());
		normalized.setPassword(url.password());
	}
	return QString::fromUtf8(normalized.toEncoded());
}

NetworkPrivacyProbe detectNetworkPrivacy() {
	const QNetworkProxyQuery query(QUrl(QStringLiteral("https://pct.monster/")));
	for (const QNetworkProxy& proxy : QNetworkProxyFactory::systemProxyForQuery(query)) {
		if (!proxyTypeIsActive(proxy.type())) continue;
		const QString endpoint = proxy.hostName().isEmpty()
			? QString{}
			: QStringLiteral("%1:%2").arg(proxy.hostName()).arg(proxy.port());
		const QString url = proxyUrl(proxy);
		return {true,
			endpoint.isEmpty() ? QStringLiteral("已检测到系统代理。") : QStringLiteral("已检测到系统代理：%1").arg(endpoint),
			endpoint.isEmpty() ? QStringLiteral("System proxy detected.") : QStringLiteral("System proxy detected: %1").arg(endpoint),
			url};
	}

	const QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
	const QStringList proxy_keys = {
		QStringLiteral("MIST_PROXY_URL"), QStringLiteral("MIST_SYSTEM_PROXY_URL"),
		QStringLiteral("HTTPS_PROXY"), QStringLiteral("HTTP_PROXY"), QStringLiteral("ALL_PROXY"),
		QStringLiteral("https_proxy"), QStringLiteral("http_proxy"), QStringLiteral("all_proxy")
	};
	for (const QString& key : proxy_keys) {
		if (env.value(key).trimmed().isEmpty()) continue;
		return {true,
			QStringLiteral("已检测到代理环境变量：%1").arg(key),
			QStringLiteral("Proxy environment variable detected: %1").arg(key),
			{}};
	}

#ifdef Q_OS_WIN
	QSettings internet_settings(
		QStringLiteral("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Internet Settings"),
		QSettings::NativeFormat);
	if (internet_settings.value(QStringLiteral("ProxyEnable")).toInt() != 0) {
		const QString raw_proxy = internet_settings.value(QStringLiteral("ProxyServer")).toString();
		const QString url = normalizeHttpProxyEndpoint(raw_proxy);
		if (!url.isEmpty()) {
			const QUrl parsed(url);
			const QString endpoint = QStringLiteral("%1:%2").arg(parsed.host()).arg(parsed.port());
			return {true,
				QStringLiteral("已检测到 Windows 系统代理：%1").arg(endpoint),
				QStringLiteral("Windows system proxy detected: %1").arg(endpoint),
				url};
		}
		if (!raw_proxy.trimmed().isEmpty()) {
			return {true,
				QStringLiteral("已检测到 Windows 系统代理配置。"),
				QStringLiteral("Windows system proxy configuration detected."),
				{}};
		}
	}
	if (!internet_settings.value(QStringLiteral("AutoConfigURL")).toString().trimmed().isEmpty()) {
		return {true,
			QStringLiteral("已检测到 Windows 自动代理配置。"),
			QStringLiteral("Windows automatic proxy configuration detected."),
			{}};
	}
#endif

	const QStringList vpn_markers = {
		QStringLiteral("vpn"), QStringLiteral("tun"), QStringLiteral("tap"), QStringLiteral("wintun"),
		QStringLiteral("wireguard"), QStringLiteral("tailscale"), QStringLiteral("zerotier"),
		QStringLiteral("openvpn"), QStringLiteral("clash"), QStringLiteral("mihomo"),
		QStringLiteral("sing-box"), QStringLiteral("utun"), QStringLiteral("ppp")
	};
	for (const QNetworkInterface& iface : QNetworkInterface::allInterfaces()) {
		const auto flags = iface.flags();
		if (!flags.testFlag(QNetworkInterface::IsUp) ||
			!flags.testFlag(QNetworkInterface::IsRunning) ||
			flags.testFlag(QNetworkInterface::IsLoopBack)) {
			continue;
		}
		const QString label = QStringLiteral("%1 %2 %3")
			.arg(iface.name(), iface.humanReadableName(), iface.hardwareAddress()).toLower();
		for (const QString& marker : vpn_markers) {
			if (!label.contains(marker)) continue;
			const QString name = iface.humanReadableName().isEmpty() ? iface.name() : iface.humanReadableName();
			return {true,
				QStringLiteral("已检测到 VPN/隧道接口：%1").arg(name),
				QStringLiteral("VPN/tunnel interface detected: %1").arg(name),
				{}};
		}
	}

	return {false,
		QStringLiteral("未检测到系统代理或常见 VPN/隧道接口。"),
		QStringLiteral("No system proxy or common VPN/tunnel interface was detected."),
		{}};
}

QString formatBytes(std::uint64_t bytes) {
	static const char* units[] = {"B", "KB", "MB", "GB"};
	double value = static_cast<double>(bytes);
	int unit = 0;
	while (value >= 1024.0 && unit < 3) {
		value /= 1024.0;
		++unit;
	}
	return QStringLiteral("%1 %2").arg(value, 0, unit == 0 ? 'f' : 'f', unit == 0 ? 0 : 1)
		.arg(QString::fromLatin1(units[unit]));
}

QString friendlyError(const QString& error, bool chinese) {
	if (error.startsWith(QStringLiteral("request_failed:"))) {
		return chinese ? QStringLiteral("无法连接 MIST 服务器，请检查网络或稍后重试")
			: QStringLiteral("Cannot reach the MIST server. Check the network and try again.");
	}
	if (error == QStringLiteral("one_time_key_used")) {
		return chinese ? QStringLiteral("该密钥已被使用") : QStringLiteral("This key has already been used");
	}
	if (error == QStringLiteral("key_invalid_or_expired")) {
		return chinese ? QStringLiteral("密钥无效或已过期") : QStringLiteral("The key is invalid or expired");
	}
	if (error == QStringLiteral("target_offline")) {
		return chinese ? QStringLiteral("对方当前不在线") : QStringLiteral("The peer is offline");
	}
	if (error == QStringLiteral("session_not_found") || error == QStringLiteral("session_expired")) {
		return chinese ? QStringLiteral("连接请求已超时") : QStringLiteral("Connection request timed out");
	}
	return error;
}

mist::ConnectionRouteMode coreRouteMode(int value) {
	if (value == 1) return mist::ConnectionRouteMode::Relay;
	if (value == 2) return mist::ConnectionRouteMode::Tor;
	return mist::ConnectionRouteMode::P2P;
}

void postToGui(QPointer<MistViewModel> guard, std::function<void(MistViewModel&)> task) {
	if (!guard) return;
	// Users can close the window mid-request. QPointer keeps the callback from poking a deleted view, thank you Qt.
	QMetaObject::invokeMethod(guard, [guard, task = std::move(task)]() mutable {
		if (guard) task(*guard);
	}, Qt::QueuedConnection);
}

}

MessageListModel::MessageListModel(QObject* parent) : QAbstractListModel(parent) {}

int MessageListModel::rowCount(const QModelIndex& parent) const {
	return parent.isValid() ? 0 : static_cast<int>(items_.size());
}

QVariant MessageListModel::data(const QModelIndex& index, int role) const {
	if (!index.isValid() || index.row() < 0 || index.row() >= rowCount()) return {};
	const auto& item = items_[static_cast<std::size_t>(index.row())];
	switch (role) {
	case TextRole: return item.text;
	case OutgoingRole: return item.outgoing;
	case BurnRole: return item.burn;
	case BurnSecondsRole: return item.burn_seconds;
	case ReadRole: return item.read;
	case TimeRole: return item.time;
	case RevealedRole: return item.revealed;
	default: return {};
	}
}

QHash<int, QByteArray> MessageListModel::roleNames() const {
	return {{TextRole, "text"}, {OutgoingRole, "outgoing"}, {BurnRole, "burn"},
		{BurnSecondsRole, "burnSeconds"}, {ReadRole, "read"}, {TimeRole, "time"},
		{RevealedRole, "revealed"}};
}

void MessageListModel::append(QString text, bool outgoing, bool burn, int burn_seconds,
	QString session_id, QString message_id) {
	const int row = rowCount();
	beginInsertRows({}, row, row);
	items_.push_back({std::move(text), QDateTime::currentDateTime().toString("HH:mm"),
		outgoing, burn, burn_seconds, false, outgoing || !burn,
		std::move(session_id), std::move(message_id)});
	endInsertRows();
	if (burn) emit protectedContentChanged();
}

void MessageListModel::markLastOutgoingRead() {
	for (int row = rowCount() - 1; row >= 0; --row) {
		auto& item = items_[static_cast<std::size_t>(row)];
		if (!item.outgoing || item.read) continue;
		item.read = true;
		emit dataChanged(index(row), index(row), {ReadRole});
		break;
	}
}

void MessageListModel::expire(int row) {
	if (row < 0 || row >= rowCount()) return;
	const bool protected_item = items_[static_cast<std::size_t>(row)].burn;
	beginRemoveRows({}, row, row);
	items_.erase(items_.begin() + row);
	endRemoveRows();
	if (protected_item) emit protectedContentChanged();
}

void MessageListModel::reveal(int row) {
	if (row < 0 || row >= rowCount()) return;
	auto& item = items_[static_cast<std::size_t>(row)];
	if (!item.burn || item.revealed) return;
	item.revealed = true;
	emit dataChanged(index(row), index(row), {RevealedRole});
	emit burnRevealed(item.session_id, item.message_id);
}

void MessageListModel::clear() {
	if (items_.empty()) return;
	const bool had_protected = hasProtectedContent();
	beginResetModel();
	items_.clear();
	endResetModel();
	if (had_protected) emit protectedContentChanged();
}

bool MessageListModel::hasProtectedContent() const {
	return std::any_of(items_.begin(), items_.end(), [](const Item& item) { return item.burn; });
}

MistViewModel::MistViewModel(QString server, QObject* parent)
	: QObject(parent), messages_(this) {
	QSettings settings(QStringLiteral("PrologueStudio"), QStringLiteral("MIST"));
	official_server_url_ = server.trimmed();
	custom_relay_url_ = settings.value(QStringLiteral("customRelayUrl")).toString().trimmed();
	custom_relay_status_ = custom_relay_url_.isEmpty()
		? QStringLiteral("Using official MIST relay")
		: QStringLiteral("Custom relay saved");
	route_mode_ = std::clamp(settings.value(QStringLiteral("routeMode"), 0).toInt(), 0, 2);
	connect(&messages_, &MessageListModel::protectedContentChanged,
		this, &MistViewModel::updateCaptureProtection);
	connect(&messages_, &MessageListModel::burnRevealed, this,
		[this](const QString& session, const QString& message) {
			if (session.isEmpty() || message.isEmpty()) return;
			runClient([session, message](mist::Client& client) {
				client.acknowledge_message(session.toStdString(), message.toStdString());
			}, false);
		});
	toast_timer_.setSingleShot(true);
	connect(&toast_timer_, &QTimer::timeout, this, [this] {
		toast_.clear();
		emit toastChanged();
	});
	connect(&tick_timer_, &QTimer::timeout, this, &MistViewModel::tick);
	tick_timer_.start(100);
	updateNetworkPrivacyState();
	createClient(custom_relay_url_.isEmpty() ? official_server_url_ : custom_relay_url_);
	if (!client_ && !custom_relay_url_.isEmpty()) createClient(official_server_url_);
}

MistViewModel::~MistViewModel() {
	if (client_) client_->stop();
	futures_.waitForFinished();
}

void MistViewModel::resetConnectionState() {
	live_id_.clear();
	session_id_.clear();
	peer_id_.clear();
	incoming_session_.clear();
	incoming_peer_.clear();
	one_time_key_.clear();
	incoming_file_offer_ = mist::Json{};
	incoming_file_session_.clear();
	file_name_.clear();
	file_size_text_.clear();
	file_transfer_status_.clear();
	file_transfer_progress_ = 0.0;
	file_transferring_ = false;
	identity_expires_at_ = 0;
	identity_seconds_ = 0;
	identity_progress_ = 0.0;
	messages_.clear();
	emit identityChanged();
	emit onlineChanged();
	emit connectedChanged();
	emit incomingChanged();
	emit oneTimeKeyChanged();
	emit fileOfferChanged();
	emit fileTransferChanged();
	emit identityTimingChanged();
}

void MistViewModel::createClient(const QString& server) {
	if (client_) client_->stop();
	futures_.waitForFinished();
	client_.reset();
	client_started_ = false;
	resetConnectionState();
	try {
		QPointer<MistViewModel> guard(this);
		client_ = std::make_shared<mist::Client>(
			server.toStdString(),
			[guard](const mist::Json& event) {
				const auto copy = event;
				postToGui(guard, [copy](MistViewModel& view) { view.handleEvent(copy); });
			},
			[guard](const std::string&) {
				postToGui(guard, [](MistViewModel& view) {
					if (!view.online() && !view.networkPrivacyConfirmationRequired()) {
						view.setStatus(view.chinese_ ? QStringLiteral("连接暂时不可用") : QStringLiteral("Connection unavailable"));
					}
				});
			});
		client_->set_route_mode(coreRouteMode(route_mode_));
		active_server_url_ = QString::fromStdString(client_->server_url());
		bound_ = client_->totp_binding().confirmed;
		emit boundChanged();
		emit customRelayChanged();
		startClientIfAllowed();
	}
	catch (const std::exception& error) {
		setStatus(QStringLiteral("Client initialization failed"));
		showToast(QString::fromUtf8(error.what()));
		custom_relay_state_ = 0;
		custom_relay_status_ = QString::fromUtf8(error.what());
		emit customRelayChanged();
	}
}

QString MistViewModel::totpSecret() const {
	return client_ ? QString::fromStdString(client_->totp_binding().secret_base32) : QString{};
}

QString MistViewModel::totpUri() const {
	return client_ ? QString::fromStdString(client_->totp_setup_uri()) : QString{};
}

QString MistViewModel::totpQrSource() const {
	return QStringLiteral("image://qr/setup/%1").arg(totp_revision_);
}

void MistViewModel::setDarkMode(bool value) {
	if (dark_mode_ == value) return;
	dark_mode_ = value;
	emit darkModeChanged();
}

void MistViewModel::setChinese(bool value) {
	if (chinese_ == value) return;
	chinese_ = value;
	emit chineseChanged();
	emit routeModeChanged();
	updateNetworkPrivacyState();
	if (networkPrivacyConfirmationRequired()) {
		setStatus(chinese_ ? QStringLiteral("等待代理/VPN确认") : QStringLiteral("Proxy/VPN confirmation required"));
		return;
	}
	setStatus(online() ? (routeModeLabel() + QStringLiteral(" · ") +
		(chinese_ ? QStringLiteral("身份在线") : QStringLiteral("Identity online")))
		: (chinese_ ? QStringLiteral("正在连接") : QStringLiteral("Connecting")));
}

void MistViewModel::setReducedMotion(bool value) {
	if (reduced_motion_ == value) return;
	reduced_motion_ = value;
	emit reducedMotionChanged();
}

QString MistViewModel::routeModeLabel() const {
	if (route_mode_ == 1) return chinese_ ? QStringLiteral("中继连接") : QStringLiteral("Relay connection");
	if (route_mode_ == 2) return chinese_ ? QStringLiteral("经过 Tor 路由") : QStringLiteral("Route through Tor");
	return chinese_ ? QStringLiteral("P2P 连接") : QStringLiteral("P2P connection");
}

QString MistViewModel::routeModeDescription() const {
	if (route_mode_ == 1) {
		return chinese_
			? QStringLiteral("禁用直接 P2P 文件端点，只通过 MIST 服务器转发端到端加密密文。")
			: QStringLiteral("Direct P2P file endpoints are disabled; encrypted envelopes move through the MIST relay.");
	}
	if (route_mode_ == 2) {
		return chinese_
			? QStringLiteral("禁用直接 P2P 文件端点，并通过本机 Tor SOCKS5 端口访问 MIST API 与中继。")
			: QStringLiteral("Direct P2P file endpoints are disabled, and MIST API plus relay traffic uses the local Tor SOCKS5 port.");
	}
	return chinese_
		? QStringLiteral("优先尝试设备间 P2P 文件传输，打洞或直连失败后自动回退到服务器中继。")
		: QStringLiteral("Try device-to-device P2P file transfer first, then fall back to the server relay if direct reachability fails.");
}

void MistViewModel::setRouteMode(int value) {
	value = std::clamp(value, 0, 2);
	if (route_mode_ == value) return;
	const bool old_required = networkPrivacyConfirmationRequired();
	route_mode_ = value;
	QSettings settings(QStringLiteral("PrologueStudio"), QStringLiteral("MIST"));
	settings.setValue(QStringLiteral("routeMode"), route_mode_);
	if (client_) client_->set_route_mode(coreRouteMode(route_mode_));
	emit routeModeChanged();
	if (old_required != networkPrivacyConfirmationRequired()) emit networkPrivacyChanged();
	showToast(routeModeLabel());
	if (route_mode_ != 0) startClientIfAllowed();
}

void MistViewModel::setCustomRelayUrl(QString value) {
	value = value.trimmed();
	if (custom_relay_url_ == value) return;
	custom_relay_url_ = std::move(value);
	custom_relay_state_ = -1;
	custom_relay_status_ = custom_relay_url_.isEmpty()
		? QStringLiteral("Using official MIST relay")
		: QStringLiteral("Not tested");
	emit customRelayChanged();
}

void MistViewModel::testCustomRelay() {
	if (!client_ || custom_relay_testing_) return;
	const QString target = custom_relay_url_.trimmed().isEmpty() ? official_server_url_ : custom_relay_url_.trimmed();
	custom_relay_testing_ = true;
	custom_relay_state_ = -1;
	custom_relay_status_ = chinese_ ? QStringLiteral("正在测试") : QStringLiteral("Testing");
	emit customRelayChanged();
	const auto client = client_;
	QPointer<MistViewModel> guard(this);
	futures_.addFuture(QtConcurrent::run([client, guard, target] {
		bool ok = false;
		QString message;
		try {
			const auto result = client->test_relay_server(target.toStdString());
			ok = result.value("ok", false);
			message = ok ? QStringLiteral("relay_online") : QStringLiteral("relay_rejected");
		}
		catch (const std::exception& error) {
			message = QString::fromUtf8(error.what());
		}
		postToGui(guard, [ok, message](MistViewModel& view) {
			view.custom_relay_testing_ = false;
			view.custom_relay_state_ = ok ? 1 : 0;
			view.custom_relay_status_ = ok
				? (view.chinese_ ? QStringLiteral("✅ 连接成功") : QStringLiteral("✅ Connected"))
				: (view.chinese_ ? QStringLiteral("❌ 目标离线：") : QStringLiteral("❌ Target offline: ")) + message;
			emit view.customRelayChanged();
		});
	}));
}

void MistViewModel::applyCustomRelay() {
	QSettings settings(QStringLiteral("PrologueStudio"), QStringLiteral("MIST"));
	settings.setValue(QStringLiteral("customRelayUrl"), custom_relay_url_.trimmed());
	const QString target = custom_relay_url_.trimmed().isEmpty() ? official_server_url_ : custom_relay_url_.trimmed();
	custom_relay_state_ = -1;
	custom_relay_status_ = custom_relay_url_.trimmed().isEmpty()
		? (chinese_ ? QStringLiteral("已切回官方中继") : QStringLiteral("Official relay selected"))
		: (chinese_ ? QStringLiteral("自定义中继已保存") : QStringLiteral("Custom relay saved"));
	emit customRelayChanged();
	createClient(target);
	showToast(custom_relay_status_);
}

void MistViewModel::useOfficialRelay() {
	custom_relay_url_.clear();
	applyCustomRelay();
}

void MistViewModel::copyText(const QString& value) {
	QGuiApplication::clipboard()->setText(value);
	showToast(chinese_ ? QStringLiteral("已复制") : QStringLiteral("Copied"));
}

void MistViewModel::rotateIdentity() {
	runClient([](mist::Client& client) { client.rotate_identity(); }, false);
}

void MistViewModel::setReceivePolicy(bool keep, int ttlMs, int maxMessages) {
	if (!client_) return;
	runClient([keep, ttlMs, maxMessages](mist::Client& client) {
		client.publish_receive_policy(keep, ttlMs, maxMessages);
	}, false);
}

void MistViewModel::generateKey(bool keep, int ttlMs, int maxMessages) {
	if (!client_) return;
	setBusy(true);
	const auto client = client_;
	QPointer<MistViewModel> guard(this);
	futures_.addFuture(QtConcurrent::run([client, guard, keep, ttlMs, maxMessages] {
		QString message;
		QString key;
		try {
			const auto result = client->generate_key(keep, ttlMs, maxMessages);
			key = QString::fromStdString(result.value("one_time_key", ""));
		}
		catch (const std::exception& error) {
			message = QString::fromUtf8(error.what());
		}
		postToGui(guard, [message, key](MistViewModel& view) {
			view.setBusy(false);
			if (!message.isEmpty()) {
				view.showToast(friendlyError(message, view.chinese_));
				return;
			}
			view.one_time_key_ = key;
			emit view.oneTimeKeyChanged();
			view.showToast(view.chinese_ ? QStringLiteral("一次性密钥已生成") : QStringLiteral("One-time key generated"));
		});
	}));
}

void MistViewModel::connectTarget(const QString& target, bool keep, int ttlMs, int maxMessages) {
	const QString value = target.trimmed();
	if (value.isEmpty()) return;
	runClient([value, keep, ttlMs, maxMessages](mist::Client& client) {
		client.request_session(value.toStdString(), keep, ttlMs, maxMessages);
	});
	keep_chat_ = false;
	peer_id_ = value;
	emit connectedChanged();
	setStatus(chinese_ ? QStringLiteral("正在请求连接") : QStringLiteral("Requesting connection"));
}

void MistViewModel::redeemKey(const QString& key, bool keep, int ttlMs, int maxMessages) {
	const QString value = key.trimmed();
	if (value.isEmpty() || !client_) return;
	setBusy(true);
	const auto client = client_;
	QPointer<MistViewModel> guard(this);
	futures_.addFuture(QtConcurrent::run([client, guard, value, keep, ttlMs, maxMessages] {
		QString message;
		std::string target;
		try {
			const auto redeemed = client->redeem_key(value.toStdString());
			target = redeemed.value("identity", mist::Json::object()).value("temp_id", "");
			if (target.empty()) throw std::runtime_error("redeemed_identity_missing");
			client->request_session(target, keep, ttlMs, maxMessages);
		}
		catch (const std::exception& error) {
			message = QString::fromUtf8(error.what());
		}
		postToGui(guard, [message, target](MistViewModel& view) {
			view.setBusy(false);
			if (!message.isEmpty()) {
				view.showToast(friendlyError(message, view.chinese_));
				return;
			}
			view.peer_id_ = QString::fromStdString(target);
			view.keep_chat_ = false;
			emit view.connectedChanged();
			view.setStatus(view.chinese_ ? QStringLiteral("正在请求连接") : QStringLiteral("Requesting connection"));
		});
	}));
}

void MistViewModel::setComposeBurn(bool enabled) {
	if (compose_burn_ == enabled) return;
	compose_burn_ = enabled;
	updateCaptureProtection();
}

QString MistViewModel::currentVersion() const {
	return QString::fromUtf8(MIST_CLIENT_VERSION);
}

void MistViewModel::checkForUpdate() {
	if (!client_ || update_checking_) return;
	update_checking_ = true;
	update_status_ = chinese_ ? QStringLiteral("正在检查版本") : QStringLiteral("Checking for updates");
	emit updateChanged();
	const auto client = client_;
	QPointer<MistViewModel> guard(this);
	futures_.addFuture(QtConcurrent::run([client, guard] {
		mist::Json policy;
		QString message;
		try {
			policy = client->check_update_policy();
		}
		catch (const std::exception& error) {
			message = QString::fromUtf8(error.what());
		}
		postToGui(guard, [policy, message](MistViewModel& view) {
			view.update_checking_ = false;
			if (!message.isEmpty()) {
				view.update_status_ = view.chinese_ ? QStringLiteral("版本检查失败") : QStringLiteral("Version check failed");
				emit view.updateChanged();
				view.showToast(friendlyError(message, view.chinese_));
				return;
			}
			view.latest_version_ = QString::fromStdString(policy.value("latest_version", ""));
			if (view.latest_version_.isEmpty()) {
				view.latest_version_ = view.currentVersion();
			}
			if (policy.value("update_required", false) || policy.value("update_available", false)) {
				view.update_required_ = true;
				view.update_url_ = QString::fromStdString(policy.value("update_url", ""));
				view.update_sha256_ = QString::fromStdString(policy.value("update_sha256", ""));
				view.update_signature_ = QString::fromStdString(policy.value("update_signature", ""));
				view.update_status_ = policy.value("update_required", false)
					? (view.chinese_ ? QStringLiteral("必须更新后才能继续联网") : QStringLiteral("Update required to reconnect"))
					: (view.chinese_ ? QStringLiteral("发现新版本") : QStringLiteral("New version available"));
				view.update_progress_ = 0.0;
				emit view.updateChanged();
				return;
			}
			view.update_status_ = view.chinese_ ? QStringLiteral("已是最新版本") : QStringLiteral("MIST is up to date");
			emit view.updateChanged();
			view.showToast(view.update_status_);
		});
	}));
}

void MistViewModel::installUpdate() {
	if (!update_required_ || update_url_.isEmpty() || network_.findChild<QNetworkReply*>()) return;
	const QUrl url(update_url_);
	static const QRegularExpression shaPattern(QStringLiteral("^[0-9a-fA-F]{64}$"));
	const QString manifest = updateManifest(latest_version_, update_url_, update_sha256_);
	// Keep updater inputs extremely boring: signed manifest, pct.monster URL, plain hash. Fancy here is how you get owned.
	if (!trustedUpdateUrl(url) || !shaPattern.match(update_sha256_).hasMatch() ||
		!mist::verify_ed25519(kUpdatePublicKey, manifest.toUtf8().toStdString(),
			update_signature_.toStdString())) {
		update_status_ = chinese_ ? QStringLiteral("更新签名无效") : QStringLiteral("Update signature is invalid");
		emit updateChanged();
		return;
	}
#ifdef Q_OS_WIN
	const QString suffix = QStringLiteral(".exe");
#elif defined(Q_OS_ANDROID)
	const QString suffix = QStringLiteral(".apk");
#elif defined(Q_OS_IOS)
	const QString suffix = QStringLiteral(".ipa");
#elif defined(Q_OS_MACOS)
	const QString suffix = QStringLiteral(".dmg");
#else
	const QString suffix = QStringLiteral(".deb");
#endif
	QString safeVersion = latest_version_;
	safeVersion.replace(QRegularExpression(QStringLiteral("[^0-9A-Za-z._-]")), QStringLiteral("_"));
	const QString path = QDir(QStandardPaths::writableLocation(QStandardPaths::TempLocation))
		.filePath(QStringLiteral("MIST-Update-%1%2").arg(safeVersion, suffix));
	auto file = std::make_shared<QSaveFile>(path);
	if (!file->open(QIODevice::WriteOnly)) {
		update_status_ = chinese_ ? QStringLiteral("无法保存更新") : QStringLiteral("Could not save update");
		emit updateChanged();
		return;
	}
	auto hash = std::make_shared<QCryptographicHash>(QCryptographicHash::Sha256);
	auto received = std::make_shared<qint64>(0);
	auto writeFailed = std::make_shared<bool>(false);
	update_status_ = chinese_ ? QStringLiteral("正在下载更新") : QStringLiteral("Downloading update");
	update_progress_ = 0.0;
	emit updateChanged();
	QNetworkRequest request(url);
	request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
	request.setRawHeader("Accept", "application/octet-stream");
	if (route_mode_ == 2) {
		QUrl torProxy(QString::fromUtf8(qgetenv("MIST_TOR_PROXY_URL")));
		if (!torProxy.isValid() || torProxy.host().isEmpty() || torProxy.port() <= 0) {
			torProxy = QUrl(QStringLiteral("socks5://127.0.0.1:9050"));
		}
		network_.setProxy(QNetworkProxy(QNetworkProxy::Socks5Proxy, torProxy.host(), torProxy.port(9050),
			torProxy.userName(), torProxy.password()));
	}
	else {
		network_.setProxy(QNetworkProxy::DefaultProxy);
	}
	auto* reply = network_.get(request);
	auto redirects = std::make_shared<int>(0);
	connect(reply, &QNetworkReply::redirected, this, [reply, redirects](const QUrl& target) {
		if (++*redirects > 3 || !trustedUpdateUrl(target)) reply->abort();
	});
	connect(reply, &QNetworkReply::downloadProgress, this, [this, reply](qint64 current, qint64 total) {
		if (current > kMaxUpdateBytes || total > kMaxUpdateBytes) {
			reply->abort();
			return;
		}
		if (total > 0) update_progress_ = static_cast<double>(current) / static_cast<double>(total);
		emit updateChanged();
	});
	connect(reply, &QIODevice::readyRead, this, [reply, file, hash, received, writeFailed] {
		const QByteArray data = reply->readAll();
		*received += data.size();
		if (*received > kMaxUpdateBytes || file->write(data) != data.size()) {
			*writeFailed = true;
			reply->abort();
			return;
		}
		hash->addData(data);
	});
	connect(reply, &QNetworkReply::finished, this, [this, reply, file, hash, received, writeFailed, path] {
		const QByteArray tail = reply->readAll();
		if (!tail.isEmpty()) {
			*received += tail.size();
			if (*received > kMaxUpdateBytes || file->write(tail) != tail.size()) *writeFailed = true;
			else hash->addData(tail);
		}
		const QString error = reply->error() == QNetworkReply::NoError ? QString{} : reply->errorString();
		reply->deleteLater();
		if (!error.isEmpty() || *writeFailed || *received <= 0) {
			file->cancelWriting();
			update_status_ = chinese_ ? QStringLiteral("更新下载失败") : QStringLiteral("Update download failed");
			emit updateChanged();
			return;
		}
		const QString actual = QString::fromLatin1(hash->result().toHex());
		if (update_sha256_.isEmpty() || actual.compare(update_sha256_, Qt::CaseInsensitive) != 0) {
			file->cancelWriting();
			update_status_ = chinese_ ? QStringLiteral("更新校验失败") : QStringLiteral("Update verification failed");
			emit updateChanged();
			return;
		}
		if (!file->commit()) {
			update_status_ = chinese_ ? QStringLiteral("无法保存更新") : QStringLiteral("Could not save update");
			emit updateChanged();
			return;
		}
		update_status_ = chinese_ ? QStringLiteral("正在启动安装程序") : QStringLiteral("Starting installer");
		emit updateChanged();
#ifdef Q_OS_WIN
		if (QProcess::startDetached(path, {QStringLiteral("/SILENT"), QStringLiteral("/CLOSEAPPLICATIONS")})) {
			QCoreApplication::quit();
		}
#elif defined(Q_OS_ANDROID)
		if (launchAndroidInstaller(path) ||
			QDesktopServices::openUrl(QUrl::fromLocalFile(path))) {
			QCoreApplication::quit();
		}
#elif defined(Q_OS_IOS)
		update_status_ = chinese_
			? QStringLiteral("iOS 版本请通过 App Store 或 TestFlight 更新")
			: QStringLiteral("Update iOS builds through App Store or TestFlight");
		emit updateChanged();
#elif defined(Q_OS_MACOS)
		if (QProcess::startDetached(QStringLiteral("open"), {path}) ||
			QDesktopServices::openUrl(QUrl::fromLocalFile(path))) {
			QCoreApplication::quit();
		}
#else
		if (QProcess::startDetached(QStringLiteral("pkexec"),
			{QStringLiteral("dpkg"), QStringLiteral("--install"), path}) ||
			QDesktopServices::openUrl(QUrl::fromLocalFile(path))) {
			QCoreApplication::quit();
		}
#endif
	});
}

void MistViewModel::acceptIncoming() {
	const QString session = incoming_session_;
	if (session.isEmpty()) return;
	runClient([session](mist::Client& client) { client.answer_session(session.toStdString(), true); });
	session_id_ = session;
	peer_id_ = incoming_peer_;
	incoming_session_.clear();
	incoming_peer_.clear();
	emit incomingChanged();
	emit connectedChanged();
	emit connectionPulse();
}

void MistViewModel::declineIncoming() {
	const QString session = incoming_session_;
	if (!session.isEmpty()) runClient([session](mist::Client& client) {
		client.answer_session(session.toStdString(), false);
	}, false);
	incoming_session_.clear();
	incoming_peer_.clear();
	emit incomingChanged();
}

void MistViewModel::sendMessage(const QString& text, bool burn, int burnSeconds) {
	const QString value = text.trimmed();
	if (value.isEmpty() || session_id_.isEmpty()) return;
	messages_.append(value, true, burn, burn ? std::max(1, burnSeconds) : 0);
	emit messagePulse(true);
	const QString session = session_id_;
	runClient([session, value, burn, burnSeconds](mist::Client& client) {
		client.send_message(session.toStdString(), value.toStdString(), burn,
			burn ? std::max(1, burnSeconds) : 0);
	});
}

void MistViewModel::offerFile(const QUrl& fileUrl) {
	if (!client_ || session_id_.isEmpty()) return;
	if (!keep_chat_) {
		showToast(chinese_ ? QStringLiteral("文件提取需要持续加密会话")
			: QStringLiteral("File transfer requires a persistent session"));
		return;
	}
	const QString path = fileUrl.toLocalFile();
	if (path.isEmpty()) return;
	setBusy(true);
	file_transferring_ = true;
	file_transfer_progress_ = 0.0;
	file_transfer_status_ = chinese_ ? QStringLiteral("正在准备加密文件") : QStringLiteral("Preparing encrypted file");
	emit fileTransferChanged();
	const auto client = client_;
	const QString session = session_id_;
	QPointer<MistViewModel> guard(this);
	futures_.addFuture(QtConcurrent::run([client, guard, session, path] {
		QString error;
		QString name;
		QString size;
		try {
			const auto result = client->offer_file(session.toStdString(), path.toUtf8().toStdString());
			const auto offer = result.at("offer");
			name = QString::fromStdString(offer.value("name", ""));
			size = formatBytes(offer.value("size", 0ULL));
		}
		catch (const std::exception& exception) {
			error = QString::fromUtf8(exception.what());
		}
		postToGui(guard, [error, name, size](MistViewModel& view) {
			view.setBusy(false);
			view.file_transferring_ = false;
			view.file_transfer_progress_ = error.isEmpty() ? 1.0 : 0.0;
			view.file_transfer_status_ = error.isEmpty()
				? (view.chinese_ ? QStringLiteral("文件已提供，等待对方提取") : QStringLiteral("File offered to peer"))
				: error;
			if (error.isEmpty()) {
				view.messages_.append((view.chinese_ ? QStringLiteral("已提供文件 · ") : QStringLiteral("File offered · ")) +
					name + QStringLiteral(" · ") + size, true, false, 0);
				emit view.messagePulse(true);
			}
			else view.showToast(error);
			emit view.fileTransferChanged();
		});
	}));
}

void MistViewModel::acceptFile(const QUrl& directoryUrl) {
	if (!client_ || incoming_file_offer_.empty() || incoming_file_session_.isEmpty() || file_transferring_) return;
	const QString directory = directoryUrl.toLocalFile();
	if (directory.isEmpty()) return;
	const auto client = client_;
	const auto offer = incoming_file_offer_;
	const QString session = incoming_file_session_;
	const QString offered_name = file_name_;
	incoming_file_offer_.clear();
	incoming_file_session_.clear();
	file_transferring_ = true;
	file_transfer_progress_ = 0.0;
	file_transfer_status_ = chinese_ ? QStringLiteral("正在从对端提取") : QStringLiteral("Downloading from peer");
	emit fileOfferChanged();
	emit fileTransferChanged();
	QPointer<MistViewModel> guard(this);
	futures_.addFuture(QtConcurrent::run([client, guard, offer, session, directory, offered_name] {
		QString error;
		QString saved_path;
		try {
			const auto result = client->download_file(session.toStdString(), offer, directory.toUtf8().toStdString(),
				[guard](std::uint64_t current, std::uint64_t total) {
					const double value = total == 0 ? 1.0 : static_cast<double>(current) / static_cast<double>(total);
					postToGui(guard, [value](MistViewModel& view) {
						view.file_transfer_progress_ = value;
						emit view.fileTransferChanged();
					});
				});
			saved_path = QString::fromStdString(result.value("path", ""));
		}
		catch (const std::exception& exception) {
			error = QString::fromUtf8(exception.what());
		}
		postToGui(guard, [error, saved_path, offered_name](MistViewModel& view) {
			view.file_transferring_ = false;
			view.file_transfer_status_ = error.isEmpty()
				? (view.chinese_ ? QStringLiteral("提取完成并通过完整性校验") : QStringLiteral("Download complete and verified"))
				: error;
			if (error.isEmpty()) {
				view.file_transfer_progress_ = 1.0;
				view.messages_.append((view.chinese_ ? QStringLiteral("已接收文件 · ") : QStringLiteral("File received · ")) +
					offered_name, false, false, 0);
				view.showToast(saved_path);
				emit view.fileTransferPulse();
			}
			else {
				view.file_transfer_progress_ = 0.0;
				view.showToast(error);
			}
			emit view.fileTransferChanged();
		});
	}));
}

void MistViewModel::declineFile() {
	incoming_file_offer_.clear();
	incoming_file_session_.clear();
	file_name_.clear();
	file_size_text_.clear();
	emit fileOfferChanged();
}

void MistViewModel::clearSession() {
	const QString session = session_id_;
	if (client_) runClient([session](mist::Client& client) {
		if (session.isEmpty()) client.clear_local_session();
		else client.close_session(session.toStdString(), "user_cleared");
	});
	session_id_.clear();
	peer_id_.clear();
	keep_chat_ = false;
	messages_.clear();
	declineFile();
	emit connectedChanged();
}

void MistViewModel::emergencyStop() {
	runClient([](mist::Client& client) { client.emergency_stop(); });
	live_id_.clear();
	session_id_.clear();
	peer_id_.clear();
	messages_.clear();
	declineFile();
	emit identityChanged();
	emit onlineChanged();
	emit connectedChanged();
	setStatus(chinese_ ? QStringLiteral("所有连接已停止") : QStringLiteral("All connections stopped"));
}

void MistViewModel::confirmTotp(const QString& code) {
	if (!client_) return;
	QString value;
	for (const QChar ch : code.trimmed()) {
		if (ch.isSpace() || ch == QLatin1Char('-')) continue;
		const int digit = ch.digitValue();
		if (digit >= 0 && digit <= 9) {
			value.append(QChar(QLatin1Char(static_cast<char>('0' + digit))));
			continue;
		}
		showToast(chinese_ ? QStringLiteral("请输入 6 位验证码") : QStringLiteral("Enter a 6-digit code"));
		return;
	}
	if (value.size() != 6) {
		showToast(chinese_ ? QStringLiteral("请输入 6 位验证码") : QStringLiteral("Enter a 6-digit code"));
		return;
	}
	setBusy(true);
	const auto client = client_;
	QPointer<MistViewModel> guard(this);
	futures_.addFuture(QtConcurrent::run([client, guard, value] {
		bool ok = false;
		QString error;
		try {
			ok = client->confirm_totp_binding(value.toStdString());
		}
		catch (const std::exception& exception) {
			error = QString::fromUtf8(exception.what());
		}
		postToGui(guard, [ok, error](MistViewModel& view) {
			view.setBusy(false);
			if (!error.isEmpty()) {
				view.showToast(friendlyError(error, view.chinese_));
				return;
			}
			if (!ok) {
				view.showToast(view.chinese_ ? QStringLiteral("验证码不正确") : QStringLiteral("Incorrect code"));
				return;
			}
			view.bound_ = true;
			emit view.boundChanged();
			view.refreshIdentity();
		});
	}));
}

void MistViewModel::resetTotp() {
	runClient([](mist::Client& client) { client.reset_totp_binding(); });
}

void MistViewModel::refreshNetworkPrivacyState() {
	updateNetworkPrivacyState();
	startClientIfAllowed();
}

void MistViewModel::confirmUnproxiedRun() {
	if (unproxied_run_confirmed_) return;
	unproxied_run_confirmed_ = true;
	emit networkPrivacyChanged();
	startClientIfAllowed();
}

void MistViewModel::openSystemProxySettings() {
#ifdef Q_OS_WIN
	QDesktopServices::openUrl(QUrl(QStringLiteral("ms-settings:network-proxy")));
#elif defined(Q_OS_ANDROID)
	QNativeInterface::QAndroidApplication::runOnAndroidMainThread([] {
		const QJniObject activity = QNativeInterface::QAndroidApplication::context();
		const QJniObject action = QJniObject::fromString(QStringLiteral("android.settings.VPN_SETTINGS"));
		QJniObject intent("android/content/Intent", "(Ljava/lang/String;)V", action.object<jstring>());
		if (intent.isValid()) {
			constexpr int new_task = 0x10000000;
			intent.callObjectMethod("addFlags", "(I)Landroid/content/Intent;", new_task);
			activity.callMethod<void>("startActivity", "(Landroid/content/Intent;)V", intent.object<jobject>());
		}
		return QVariant{};
	});
#elif defined(Q_OS_IOS)
	QDesktopServices::openUrl(QUrl(QStringLiteral("https://pct.monster/proxy-guide")));
#elif defined(Q_OS_MACOS)
	if (!QProcess::startDetached(QStringLiteral("open"), {QStringLiteral("x-apple.systempreferences:com.apple.Network-Settings.extension")})) {
		QDesktopServices::openUrl(QUrl(QStringLiteral("https://pct.monster/proxy-guide")));
	}
#else
	if (!QProcess::startDetached(QStringLiteral("gnome-control-center"), {QStringLiteral("network")})) {
		QDesktopServices::openUrl(QUrl(QStringLiteral("https://pct.monster/proxy-guide")));
	}
#endif
}

void MistViewModel::openProxyGuide() {
	QDesktopServices::openUrl(QUrl(QStringLiteral("https://pct.monster/proxy-guide")));
}

void MistViewModel::openRouteModeGuide() {
	QDesktopServices::openUrl(QUrl(QStringLiteral("https://pct.monster/faq")));
}

void MistViewModel::openRelayServerGuide() {
	QDesktopServices::openUrl(QUrl(QStringLiteral("https://pct.monster/relay-server")));
}

void MistViewModel::handleEvent(const mist::Json& event) {
	const std::string type = event.value("type", "");
	if (type == "identity_updated") {
		refreshIdentity();
		setStatus(routeModeLabel() + QStringLiteral(" · ") +
			(chinese_ ? QStringLiteral("身份在线") : QStringLiteral("Identity online")));
		emit connectionPulse();
	}
	else if (type == "totp_confirmed") {
		bound_ = true;
		emit boundChanged();
		refreshIdentity();
	}
	else if (type == "totp_binding_required") {
		++totp_revision_;
		bound_ = false;
		live_id_.clear();
		emit boundChanged();
		emit identityChanged();
		emit onlineChanged();
	}
	else if (type == "session_offer") {
		incoming_session_ = QString::fromStdString(event.value("session_id", ""));
		incoming_peer_ = QString::fromStdString(event.value("from_temp_id", "?"));
		keep_chat_ = event.value("policy", mist::Json::object()).value("keep_alive", false);
		emit incomingChanged();
		emit connectionPulse();
	}
	else if (type == "session_accepted" || type == "session_ready") {
		session_id_ = QString::fromStdString(event.value("session_id", ""));
		peer_id_ = QString::fromStdString(event.value("peer_temp_id", peer_id_.toStdString()));
		keep_chat_ = event.value("keep_alive", keep_chat_);
		emit connectedChanged();
		emit connectionPulse();
		setStatus(chinese_ ? QStringLiteral("加密会话已建立") : QStringLiteral("Encrypted session ready"));
	}
	else if (type == "message") {
		const auto payload = event.value("payload", mist::Json::object());
		if (payload.value("kind", "") == "file_offer") {
			try {
				if (!keep_chat_) throw std::runtime_error("file_transfer_requires_persistent_session");
				mist::validate_file_offer(payload);
				incoming_file_offer_ = payload;
				incoming_file_session_ = QString::fromStdString(event.value("session_id", ""));
				file_name_ = QString::fromStdString(payload.value("name", ""));
				file_size_text_ = formatBytes(payload.value("size", 0ULL));
				emit fileOfferChanged();
				emit fileTransferPulse();
			}
			catch (const std::exception& error) {
				showToast(QString::fromUtf8(error.what()));
			}
			const std::string session = event.value("session_id", "");
			const std::string message = event.value("message_id", "");
			runClient([session, message](mist::Client& client) { client.acknowledge_message(session, message); }, false);
			return;
		}
		const bool burn = payload.value("burn_after_read", false);
		const int seconds = payload.value("burn_after_seconds", 0);
		const QString session = QString::fromStdString(event.value("session_id", ""));
		const QString message = QString::fromStdString(event.value("message_id", ""));
		messages_.append(QString::fromStdString(payload.value("text", "")), false, burn, seconds,
			session, message);
		emit messagePulse(false);
		if (!burn) runClient([session, message](mist::Client& client) {
			client.acknowledge_message(session.toStdString(), message.toStdString());
		}, false);
	}
	else if (type == "message_read") {
		messages_.markLastOutgoingRead();
	}
	else if (type == "session_closed") {
		const QString closed = QString::fromStdString(event.value("session_id", ""));
		const std::string reason = event.value("reason", "");
		if (incoming_file_session_ == closed) declineFile();
		if (incoming_session_ == closed) {
			incoming_session_.clear();
			incoming_peer_.clear();
			emit incomingChanged();
			if (reason == "expired") showToast(chinese_ ? QStringLiteral("连接请求已超时") : QStringLiteral("Connection request timed out"));
		}
		if (session_id_ == closed) {
			session_id_.clear();
			emit connectedChanged();
			setStatus(chinese_ ? QStringLiteral("会话已结束，记录已保留") : QStringLiteral("Session ended. Messages retained"));
		}
		if (reason == "one_shot_complete" || reason == "limit_reached") {
			showToast(chinese_ ? QStringLiteral("一次性会话已完成") : QStringLiteral("One-shot session complete"));
		}
		else if (reason == "peer_outdated") {
			showToast(chinese_ ? QStringLiteral("对方版本过旧，会话已结束") : QStringLiteral("Peer went offline for a required update"));
		}
	}
	else if (type == "one_time_key_used") {
		one_time_key_.clear();
		emit oneTimeKeyChanged();
		showToast(chinese_ ? QStringLiteral("一次性密钥已被使用") : QStringLiteral("One-time key used"));
	}
	else if (type == "peer_update_required") {
		showToast(chinese_ ? QStringLiteral("对方因必须更新而下线") : QStringLiteral("Peer went offline for a required update"));
	}
	else if (type == "update_required") {
		update_required_ = true;
		latest_version_ = QString::fromStdString(event.value("latest_version", ""));
		update_url_ = QString::fromStdString(event.value("update_url", ""));
		update_sha256_ = QString::fromStdString(event.value("update_sha256", ""));
		update_signature_ = QString::fromStdString(event.value("update_signature", ""));
		update_status_ = chinese_ ? QStringLiteral("必须更新后才能继续联网") : QStringLiteral("Update required to reconnect");
		live_id_.clear();
		session_id_.clear();
		emit updateChanged();
		emit identityChanged();
		emit onlineChanged();
		emit connectedChanged();
		QTimer::singleShot(0, this, &MistViewModel::installUpdate);
	}
}

void MistViewModel::refreshIdentity() {
	if (!client_) return;
	const auto identity = client_->identity();
	const QString previous = live_id_;
	live_id_ = QString::fromStdString(identity.temp_id);
	identity_expires_at_ = identity.expires_at;
	tick();
	if (previous != live_id_) emit identityChanged();
	if (previous.isEmpty() != live_id_.isEmpty()) emit onlineChanged();
}

void MistViewModel::tick() {
	if (!client_) return;
	const auto identity = client_->identity();
	const QString next = QString::fromStdString(identity.temp_id);
	if (next != live_id_) {
		live_id_ = next;
		identity_expires_at_ = identity.expires_at;
		emit identityChanged();
		emit onlineChanged();
	}
	const qint64 now_ms = QDateTime::currentMSecsSinceEpoch();
	const qint64 within_window = ((now_ms % 30000) + 30000) % 30000;
	// TOTP is wall-clock based, so keep this visual tied to wall time too. otherwise it looks haunted after sleep/wake.
	const double next_progress = 1.0 - static_cast<double>(within_window) / 30000.0;
	const int next_seconds = static_cast<int>((30000 - within_window + 999) / 1000);
	if (next_seconds != identity_seconds_ || std::abs(next_progress - identity_progress_) > 0.001) {
		identity_seconds_ = next_seconds;
		identity_progress_ = next_progress;
		emit identityTimingChanged();
	}
}

void MistViewModel::updateNetworkPrivacyState() {
	const bool old_detected = proxy_or_vpn_detected_;
	const bool old_required = networkPrivacyConfirmationRequired();
	const QString old_status = network_privacy_status_;
	const NetworkPrivacyProbe probe = detectNetworkPrivacy();
	proxy_or_vpn_detected_ = probe.detected;
	if (route_mode_ == 2) {
		network_privacy_status_ = chinese_
			? QStringLiteral("已选择 Tor 路由；请确保 Tor 或 Orbot 正在本机 SOCKS5 端口运行。")
			: QStringLiteral("Tor routing selected; make sure Tor or Orbot is running on the local SOCKS5 port.");
	}
	else if (route_mode_ == 1) {
		network_privacy_status_ = chinese_
			? QStringLiteral("已选择中继连接；P2P 文件直连端点不会被广播。")
			: QStringLiteral("Relay connection selected; P2P file endpoints will not be advertised.");
	}
	else {
		network_privacy_status_ = chinese_ ? probe.detail_zh : probe.detail_en;
	}
	if (probe.proxy_url.isEmpty()) qunsetenv("MIST_SYSTEM_PROXY_URL");
	else qputenv("MIST_SYSTEM_PROXY_URL", probe.proxy_url.toUtf8());
	if (old_detected != proxy_or_vpn_detected_ || old_required != networkPrivacyConfirmationRequired() ||
		old_status != network_privacy_status_) {
		emit networkPrivacyChanged();
	}
}

void MistViewModel::startClientIfAllowed() {
	if (!client_ || client_started_) return;
	if (networkPrivacyConfirmationRequired()) {
		setStatus(chinese_ ? QStringLiteral("等待代理/VPN确认") : QStringLiteral("Proxy/VPN confirmation required"));
		return;
	}
	client_started_ = true;
	const auto client = client_;
	futures_.addFuture(QtConcurrent::run([client] { client->start(); }));
	refreshIdentity();
	setStatus(bound_ ? (routeModeLabel() + QStringLiteral(" · ") + (chinese_ ? QStringLiteral("正在连接") : QStringLiteral("Connecting")))
		: (chinese_ ? QStringLiteral("需要绑定验证器") : QStringLiteral("Authenticator required")));
}

void MistViewModel::updateCaptureProtection() {
	const bool next = compose_burn_ || messages_.hasProtectedContent();
	if (capture_protected_ == next) return;
	capture_protected_ = next;
	applyCaptureProtection();
	emit captureProtectedChanged();
}

void MistViewModel::applyCaptureProtection() {
#ifdef Q_OS_WIN
	for (QWindow* window : QGuiApplication::topLevelWindows()) {
		if (!window) continue;
		SetWindowDisplayAffinity(reinterpret_cast<HWND>(window->winId()),
			capture_protected_ ? WDA_EXCLUDEFROMCAPTURE : WDA_NONE);
	}
#elif defined(Q_OS_ANDROID)
	const bool enabled = capture_protected_;
	QNativeInterface::QAndroidApplication::runOnAndroidMainThread([enabled] {
		const QJniObject activity = QNativeInterface::QAndroidApplication::context();
		const QJniObject window = activity.callObjectMethod("getWindow", "()Landroid/view/Window;");
		if (window.isValid()) {
			constexpr int secure_flag = 0x00002000;
			if (enabled) window.callMethod<void>("addFlags", "(I)V", secure_flag);
			else window.callMethod<void>("clearFlags", "(I)V", secure_flag);
		}
		return QVariant{};
	});
#endif
}

void MistViewModel::setBusy(bool value) {
	if (busy_ == value) return;
	busy_ = value;
	emit busyChanged();
}

void MistViewModel::setStatus(QString value) {
	if (status_text_ == value) return;
	status_text_ = std::move(value);
	emit statusTextChanged();
}

void MistViewModel::showToast(QString value) {
	toast_ = std::move(value);
	emit toastChanged();
	toast_timer_.start(3200);
}

void MistViewModel::runClient(std::function<void(mist::Client&)> task, bool toast_errors) {
	if (!client_) return;
	setBusy(true);
	const auto client = client_;
	QPointer<MistViewModel> guard(this);
	futures_.addFuture(QtConcurrent::run([client, guard, toast_errors, task = std::move(task)] {
		QString error;
		try {
			task(*client);
		}
		catch (const std::exception& exception) {
			error = QString::fromUtf8(exception.what());
		}
		postToGui(guard, [error, toast_errors](MistViewModel& view) {
			view.setBusy(false);
			if (error.isEmpty()) return;
			if (error.startsWith(QStringLiteral("request_failed:"))) {
				// TODO: Add a persistent offline banner/manual retry when the short toast is still too quiet for real users.
				if (!view.online()) {
					view.setStatus(view.chinese_ ? QStringLiteral("连接暂时不可用") : QStringLiteral("Connection unavailable"));
				}
				if (!toast_errors) return;
			}
			view.showToast(friendlyError(error, view.chinese_));
		});
	}));
}
