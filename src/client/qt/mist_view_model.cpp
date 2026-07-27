#include "mist_view_model.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QPointer>
#include <QtConcurrent>

#include <algorithm>
#include <chrono>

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
	default: return {};
	}
}

QHash<int, QByteArray> MessageListModel::roleNames() const {
	return {{TextRole, "text"}, {OutgoingRole, "outgoing"}, {BurnRole, "burn"},
		{BurnSecondsRole, "burnSeconds"}, {ReadRole, "read"}, {TimeRole, "time"}};
}

void MessageListModel::append(QString text, bool outgoing, bool burn, int burn_seconds) {
	const int row = rowCount();
	beginInsertRows({}, row, row);
	items_.push_back({std::move(text), QDateTime::currentDateTime().toString("HH:mm"),
		outgoing, burn, burn_seconds, false});
	endInsertRows();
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
	beginRemoveRows({}, row, row);
	items_.erase(items_.begin() + row);
	endRemoveRows();
}

void MessageListModel::clear() {
	if (items_.empty()) return;
	beginResetModel();
	items_.clear();
	endResetModel();
}

MistViewModel::MistViewModel(QString server, QObject* parent)
	: QObject(parent), messages_(this) {
	toast_timer_.setSingleShot(true);
	connect(&toast_timer_, &QTimer::timeout, this, [this] {
		toast_.clear();
		emit toastChanged();
	});
	connect(&tick_timer_, &QTimer::timeout, this, &MistViewModel::tick);
	tick_timer_.start(1000);

	try {
		client_ = std::make_shared<mist::Client>(
			server.toStdString(),
			[this](const mist::Json& event) {
				const auto copy = event;
				QMetaObject::invokeMethod(this, [this, copy] { handleEvent(copy); }, Qt::QueuedConnection);
			},
			[this](const std::string& error) {
				const QString message = QString::fromStdString(error);
				QMetaObject::invokeMethod(this, [this, message] {
					setStatus(chinese_ ? QStringLiteral("连接暂时不可用") : QStringLiteral("Connection unavailable"));
					showToast(message);
				}, Qt::QueuedConnection);
			});
		bound_ = client_->totp_binding().confirmed;
		emit boundChanged();
		const auto client = client_;
		futures_.addFuture(QtConcurrent::run([client] { client->start(); }));
		refreshIdentity();
		setStatus(bound_ ? QStringLiteral("Connecting") : QStringLiteral("Authenticator required"));
	}
	catch (const std::exception& error) {
		setStatus(QStringLiteral("Client initialization failed"));
		showToast(QString::fromUtf8(error.what()));
	}
}

MistViewModel::~MistViewModel() {
	futures_.waitForFinished();
	if (client_) client_->stop();
}

QString MistViewModel::totpSecret() const {
	return client_ ? QString::fromStdString(client_->totp_binding().secret_base32) : QString{};
}

QString MistViewModel::totpUri() const {
	return client_ ? QString::fromStdString(client_->totp_setup_uri()) : QString{};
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
	setStatus(online() ? (chinese_ ? QStringLiteral("身份在线") : QStringLiteral("Identity online"))
		: (chinese_ ? QStringLiteral("正在连接") : QStringLiteral("Connecting")));
}

void MistViewModel::setReducedMotion(bool value) {
	if (reduced_motion_ == value) return;
	reduced_motion_ = value;
	emit reducedMotionChanged();
}

void MistViewModel::copyText(const QString& value) {
	QGuiApplication::clipboard()->setText(value);
	showToast(chinese_ ? QStringLiteral("已复制") : QStringLiteral("Copied"));
}

void MistViewModel::rotateIdentity() {
	runClient([](mist::Client& client) { client.rotate_identity(); });
}

void MistViewModel::generateKey() {
	if (!client_) return;
	setBusy(true);
	const auto client = client_;
	QPointer<MistViewModel> guard(this);
	futures_.addFuture(QtConcurrent::run([client, guard] {
		try {
			const auto result = client->generate_key();
			const QString key = QString::fromStdString(result.value("one_time_key", ""));
			if (guard) QMetaObject::invokeMethod(guard, [guard, key] {
				if (!guard) return;
				guard->one_time_key_ = key;
				guard->setBusy(false);
				emit guard->oneTimeKeyChanged();
				guard->showToast(guard->chinese_ ? QStringLiteral("一次性密钥已生成") : QStringLiteral("One-time key generated"));
			}, Qt::QueuedConnection);
		}
		catch (const std::exception& error) {
			const QString message = QString::fromUtf8(error.what());
			if (guard) QMetaObject::invokeMethod(guard, [guard, message] {
				if (!guard) return;
				guard->setBusy(false);
				guard->showToast(message);
			}, Qt::QueuedConnection);
		}
	}));
}

void MistViewModel::connectTarget(const QString& target, bool keep) {
	const QString value = target.trimmed();
	if (value.isEmpty()) return;
	runClient([value, keep](mist::Client& client) {
		client.request_session(value.toStdString(), keep);
	});
	keep_chat_ = keep;
	peer_id_ = value;
	emit connectedChanged();
	setStatus(chinese_ ? QStringLiteral("正在请求连接") : QStringLiteral("Requesting connection"));
}

void MistViewModel::redeemKey(const QString& key, bool keep) {
	const QString value = key.trimmed();
	if (value.isEmpty() || !client_) return;
	setBusy(true);
	const auto client = client_;
	QPointer<MistViewModel> guard(this);
	futures_.addFuture(QtConcurrent::run([client, guard, value, keep] {
		try {
			const auto redeemed = client->redeem_key(value.toStdString());
			const std::string target = redeemed.value("temp_id", "");
			client->request_session(target, keep);
			if (guard) QMetaObject::invokeMethod(guard, [guard, target, keep] {
				if (!guard) return;
				guard->peer_id_ = QString::fromStdString(target);
				guard->keep_chat_ = keep;
				guard->setBusy(false);
				emit guard->connectedChanged();
				guard->setStatus(guard->chinese_ ? QStringLiteral("正在请求连接") : QStringLiteral("Requesting connection"));
			}, Qt::QueuedConnection);
		}
		catch (const std::exception& error) {
			const QString message = QString::fromUtf8(error.what());
			if (guard) QMetaObject::invokeMethod(guard, [guard, message] {
				if (!guard) return;
				guard->setBusy(false);
				guard->showToast(message);
			}, Qt::QueuedConnection);
		}
	}));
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
	});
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
	emit connectedChanged();
}

void MistViewModel::emergencyStop() {
	runClient([](mist::Client& client) { client.emergency_stop(); });
	live_id_.clear();
	session_id_.clear();
	peer_id_.clear();
	messages_.clear();
	emit identityChanged();
	emit onlineChanged();
	emit connectedChanged();
	setStatus(chinese_ ? QStringLiteral("所有连接已停止") : QStringLiteral("All connections stopped"));
}

void MistViewModel::confirmTotp(const QString& code) {
	if (!client_ || code.trimmed().size() != 6) return;
	setBusy(true);
	const auto client = client_;
	QPointer<MistViewModel> guard(this);
	const QString value = code.trimmed();
	futures_.addFuture(QtConcurrent::run([client, guard, value] {
		const bool ok = client->confirm_totp_binding(value.toStdString());
		if (guard) QMetaObject::invokeMethod(guard, [guard, ok] {
			if (!guard) return;
			guard->setBusy(false);
			if (!ok) {
				guard->showToast(guard->chinese_ ? QStringLiteral("验证码不正确") : QStringLiteral("Incorrect code"));
				return;
			}
			guard->bound_ = true;
			emit guard->boundChanged();
			guard->refreshIdentity();
		}, Qt::QueuedConnection);
	}));
}

void MistViewModel::resetTotp() {
	runClient([](mist::Client& client) { client.reset_totp_binding(); });
	bound_ = false;
	live_id_.clear();
	emit boundChanged();
	emit identityChanged();
	emit onlineChanged();
}

void MistViewModel::handleEvent(const mist::Json& event) {
	const std::string type = event.value("type", "");
	if (type == "identity_updated") {
		refreshIdentity();
		setStatus(chinese_ ? QStringLiteral("身份在线") : QStringLiteral("Identity online"));
		emit connectionPulse();
	}
	else if (type == "totp_confirmed") {
		bound_ = true;
		emit boundChanged();
		refreshIdentity();
	}
	else if (type == "totp_binding_required") {
		bound_ = false;
		live_id_.clear();
		emit boundChanged();
		emit identityChanged();
		emit onlineChanged();
	}
	else if (type == "session_offer") {
		incoming_session_ = QString::fromStdString(event.value("session_id", ""));
		incoming_peer_ = QString::fromStdString(event.value("from_temp_id", "?"));
		keep_chat_ = event.value("keep_alive", false);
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
		const bool burn = payload.value("burn_after_read", false);
		const int seconds = payload.value("burn_after_seconds", 0);
		messages_.append(QString::fromStdString(payload.value("text", "")), false, burn, seconds);
		emit messagePulse(false);
		const std::string session = event.value("session_id", "");
		const std::string message = event.value("message_id", "");
		runClient([session, message](mist::Client& client) { client.acknowledge_message(session, message); });
	}
	else if (type == "message_read") {
		messages_.markLastOutgoingRead();
	}
	else if (type == "session_closed") {
		session_id_.clear();
		peer_id_.clear();
		keep_chat_ = false;
		emit connectedChanged();
		setStatus(chinese_ ? QStringLiteral("会话已结束") : QStringLiteral("Session ended"));
		if (event.value("reason", "") == "one_shot_complete") {
			showToast(chinese_ ? QStringLiteral("一次性会话已完成") : QStringLiteral("One-shot session complete"));
		}
	}
}

void MistViewModel::refreshIdentity() {
	if (!client_) return;
	const auto identity = client_->identity();
	const QString previous = live_id_;
	live_id_ = QString::fromStdString(identity.temp_id);
	identity_expires_at_ = identity.expires_at;
	tick();
	emit identityChanged();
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
	if (identity_expires_at_ <= 0) return;
	const qint64 remaining = std::max<qint64>(0,
		(identity_expires_at_ - QDateTime::currentMSecsSinceEpoch() + 999) / 1000);
	const int next_seconds = static_cast<int>(std::min<qint64>(30, remaining));
	if (next_seconds != identity_seconds_) {
		identity_seconds_ = next_seconds;
		emit identityChanged();
	}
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

void MistViewModel::runClient(std::function<void(mist::Client&)> task) {
	if (!client_) return;
	setBusy(true);
	const auto client = client_;
	QPointer<MistViewModel> guard(this);
	futures_.addFuture(QtConcurrent::run([client, guard, task = std::move(task)] {
		QString error;
		try {
			task(*client);
		}
		catch (const std::exception& exception) {
			error = QString::fromUtf8(exception.what());
		}
		if (guard) QMetaObject::invokeMethod(guard, [guard, error] {
			if (!guard) return;
			guard->setBusy(false);
			if (!error.isEmpty()) guard->showToast(error);
		}, Qt::QueuedConnection);
	}));
}
