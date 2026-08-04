#pragma once

#include "mist/client.h"

#include <QAbstractListModel>
#include <QDateTime>
#include <QFutureSynchronizer>
#include <QNetworkAccessManager>
#include <QObject>
#include <QTimer>
#include <QUrl>

#include <functional>
#include <memory>
#include <vector>

class MessageListModel final : public QAbstractListModel {
	Q_OBJECT

public:
	enum Role {
		TextRole = Qt::UserRole + 1,
		OutgoingRole,
		BurnRole,
		BurnSecondsRole,
		ReadRole,
		TimeRole,
		RevealedRole
	};

	explicit MessageListModel(QObject* parent = nullptr);
	int rowCount(const QModelIndex& parent = {}) const override;
	QVariant data(const QModelIndex& index, int role) const override;
	QHash<int, QByteArray> roleNames() const override;

	void append(QString text, bool outgoing, bool burn, int burn_seconds,
		QString session_id = {}, QString message_id = {});
	void markLastOutgoingRead();
	Q_INVOKABLE void expire(int row);
	Q_INVOKABLE void reveal(int row);
	Q_INVOKABLE void clear();
	bool hasProtectedContent() const;

signals:
	void burnRevealed(QString sessionId, QString messageId);
	void protectedContentChanged();

private:
	struct Item {
		QString text;
		QString time;
		bool outgoing = false;
		bool burn = false;
		int burn_seconds = 0;
		bool read = false;
		bool revealed = false;
		QString session_id;
		QString message_id;
	};
	std::vector<Item> items_;
};

class MistViewModel final : public QObject {
	Q_OBJECT
	Q_PROPERTY(bool darkMode READ darkMode WRITE setDarkMode NOTIFY darkModeChanged)
	Q_PROPERTY(bool chinese READ chinese WRITE setChinese NOTIFY chineseChanged)
	Q_PROPERTY(bool reducedMotion READ reducedMotion WRITE setReducedMotion NOTIFY reducedMotionChanged)
	Q_PROPERTY(bool bound READ bound NOTIFY boundChanged)
	Q_PROPERTY(bool online READ online NOTIFY onlineChanged)
	Q_PROPERTY(bool connected READ connected NOTIFY connectedChanged)
	Q_PROPERTY(bool keepChat READ keepChat NOTIFY connectedChanged)
	Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
	Q_PROPERTY(bool incomingVisible READ incomingVisible NOTIFY incomingChanged)
	Q_PROPERTY(QString liveId READ liveId NOTIFY identityChanged)
	Q_PROPERTY(int identitySeconds READ identitySeconds NOTIFY identityTimingChanged)
	Q_PROPERTY(double identityProgress READ identityProgress NOTIFY identityTimingChanged)
	Q_PROPERTY(QString statusText READ statusText NOTIFY statusTextChanged)
	Q_PROPERTY(QString sessionId READ sessionId NOTIFY connectedChanged)
	Q_PROPERTY(QString peerId READ peerId NOTIFY connectedChanged)
	Q_PROPERTY(QString incomingPeer READ incomingPeer NOTIFY incomingChanged)
	Q_PROPERTY(QString oneTimeKey READ oneTimeKey NOTIFY oneTimeKeyChanged)
	Q_PROPERTY(QString totpSecret READ totpSecret NOTIFY boundChanged)
	Q_PROPERTY(QString totpUri READ totpUri NOTIFY boundChanged)
	Q_PROPERTY(QString totpQrSource READ totpQrSource NOTIFY boundChanged)
	Q_PROPERTY(QString toast READ toast NOTIFY toastChanged)
	Q_PROPERTY(bool fileOfferVisible READ fileOfferVisible NOTIFY fileOfferChanged)
	Q_PROPERTY(bool fileTransferring READ fileTransferring NOTIFY fileTransferChanged)
	Q_PROPERTY(QString fileName READ fileName NOTIFY fileOfferChanged)
	Q_PROPERTY(QString fileSizeText READ fileSizeText NOTIFY fileOfferChanged)
	Q_PROPERTY(QString fileTransferStatus READ fileTransferStatus NOTIFY fileTransferChanged)
	Q_PROPERTY(double fileTransferProgress READ fileTransferProgress NOTIFY fileTransferChanged)
	Q_PROPERTY(bool captureProtected READ captureProtected NOTIFY captureProtectedChanged)
	Q_PROPERTY(bool proxyOrVpnDetected READ proxyOrVpnDetected NOTIFY networkPrivacyChanged)
	Q_PROPERTY(bool networkPrivacyConfirmationRequired READ networkPrivacyConfirmationRequired NOTIFY networkPrivacyChanged)
	Q_PROPERTY(QString networkPrivacyStatus READ networkPrivacyStatus NOTIFY networkPrivacyChanged)
	Q_PROPERTY(int routeMode READ routeMode WRITE setRouteMode NOTIFY routeModeChanged)
	Q_PROPERTY(QString routeModeLabel READ routeModeLabel NOTIFY routeModeChanged)
	Q_PROPERTY(QString routeModeDescription READ routeModeDescription NOTIFY routeModeChanged)
	Q_PROPERTY(QString customRelayUrl READ customRelayUrl WRITE setCustomRelayUrl NOTIFY customRelayChanged)
	Q_PROPERTY(QString customRelayStatus READ customRelayStatus NOTIFY customRelayChanged)
	Q_PROPERTY(int customRelayState READ customRelayState NOTIFY customRelayChanged)
	Q_PROPERTY(bool customRelayTesting READ customRelayTesting NOTIFY customRelayChanged)
	Q_PROPERTY(bool updateRequired READ updateRequired NOTIFY updateChanged)
	Q_PROPERTY(double updateProgress READ updateProgress NOTIFY updateChanged)
	Q_PROPERTY(QString currentVersion READ currentVersion CONSTANT)
	Q_PROPERTY(QString latestVersion READ latestVersion NOTIFY updateChanged)
	Q_PROPERTY(QString updateStatus READ updateStatus NOTIFY updateChanged)
	Q_PROPERTY(bool updateChecking READ updateChecking NOTIFY updateChanged)
	Q_PROPERTY(QAbstractItemModel* messages READ messages CONSTANT)

public:
	explicit MistViewModel(QString server, QObject* parent = nullptr);
	~MistViewModel() override;

	bool darkMode() const { return dark_mode_; }
	bool chinese() const { return chinese_; }
	bool reducedMotion() const { return reduced_motion_; }
	bool bound() const { return bound_; }
	bool online() const { return !live_id_.isEmpty(); }
	bool connected() const { return !session_id_.isEmpty(); }
	bool keepChat() const { return keep_chat_; }
	bool busy() const { return busy_; }
	bool incomingVisible() const { return !incoming_session_.isEmpty(); }
	QString liveId() const { return live_id_; }
	int identitySeconds() const { return identity_seconds_; }
	double identityProgress() const { return identity_progress_; }
	QString statusText() const { return status_text_; }
	QString sessionId() const { return session_id_; }
	QString peerId() const { return peer_id_; }
	QString incomingPeer() const { return incoming_peer_; }
	QString oneTimeKey() const { return one_time_key_; }
	QString totpSecret() const;
	QString totpUri() const;
	QString totpQrSource() const;
	QString toast() const { return toast_; }
	bool fileOfferVisible() const { return !incoming_file_offer_.empty(); }
	bool fileTransferring() const { return file_transferring_; }
	QString fileName() const { return file_name_; }
	QString fileSizeText() const { return file_size_text_; }
	QString fileTransferStatus() const { return file_transfer_status_; }
	double fileTransferProgress() const { return file_transfer_progress_; }
	bool captureProtected() const { return capture_protected_; }
	bool proxyOrVpnDetected() const { return proxy_or_vpn_detected_; }
	bool networkPrivacyConfirmationRequired() const { return route_mode_ == 0 && !proxy_or_vpn_detected_ && !unproxied_run_confirmed_; }
	QString networkPrivacyStatus() const { return network_privacy_status_; }
	int routeMode() const { return route_mode_; }
	QString routeModeLabel() const;
	QString routeModeDescription() const;
	QString customRelayUrl() const { return custom_relay_url_; }
	QString customRelayStatus() const { return custom_relay_status_; }
	int customRelayState() const { return custom_relay_state_; }
	bool customRelayTesting() const { return custom_relay_testing_; }
	bool updateRequired() const { return update_required_; }
	double updateProgress() const { return update_progress_; }
	QString currentVersion() const;
	QString latestVersion() const { return latest_version_; }
	QString updateStatus() const { return update_status_; }
	bool updateChecking() const { return update_checking_; }
	QAbstractItemModel* messages() { return &messages_; }

	void setDarkMode(bool value);
	void setChinese(bool value);
	void setReducedMotion(bool value);
	void setRouteMode(int value);
	void setCustomRelayUrl(QString value);

	Q_INVOKABLE void copyText(const QString& value);
	Q_INVOKABLE void rotateIdentity();
	Q_INVOKABLE void setReceivePolicy(bool keep, int ttlMs, int maxMessages);
	Q_INVOKABLE void generateKey(bool keep = false, int ttlMs = 120000, int maxMessages = 1);
	Q_INVOKABLE void connectTarget(const QString& target, bool keep, int ttlMs, int maxMessages);
	Q_INVOKABLE void redeemKey(const QString& key, bool keep, int ttlMs, int maxMessages);
	Q_INVOKABLE void setComposeBurn(bool enabled);
	Q_INVOKABLE void checkForUpdate();
	Q_INVOKABLE void installUpdate();
	Q_INVOKABLE void acceptIncoming();
	Q_INVOKABLE void declineIncoming();
	Q_INVOKABLE void sendMessage(const QString& text, bool burn, int burnSeconds);
	Q_INVOKABLE void offerFile(const QUrl& fileUrl);
	Q_INVOKABLE void acceptFile(const QUrl& directoryUrl);
	Q_INVOKABLE void declineFile();
	Q_INVOKABLE void clearSession();
	Q_INVOKABLE void emergencyStop();
	Q_INVOKABLE void confirmTotp(const QString& code);
	Q_INVOKABLE void resetTotp();
	Q_INVOKABLE void refreshNetworkPrivacyState();
	Q_INVOKABLE void confirmUnproxiedRun();
	Q_INVOKABLE void openSystemProxySettings();
	Q_INVOKABLE void openProxyGuide();
	Q_INVOKABLE void openRouteModeGuide();
	Q_INVOKABLE void openRelayServerGuide();
	Q_INVOKABLE void testCustomRelay();
	Q_INVOKABLE void applyCustomRelay();
	Q_INVOKABLE void useOfficialRelay();

signals:
	void darkModeChanged();
	void chineseChanged();
	void reducedMotionChanged();
	void boundChanged();
	void onlineChanged();
	void connectedChanged();
	void busyChanged();
	void incomingChanged();
	void identityChanged();
	void identityTimingChanged();
	void statusTextChanged();
	void oneTimeKeyChanged();
	void toastChanged();
	void connectionPulse();
	void messagePulse(bool outgoing);
	void fileOfferChanged();
	void fileTransferChanged();
	void fileTransferPulse();
	void captureProtectedChanged();
	void networkPrivacyChanged();
	void routeModeChanged();
	void customRelayChanged();
	void updateChanged();

private:
	void handleEvent(const mist::Json& event);
	void refreshIdentity();
	void tick();
	void setBusy(bool value);
	void setStatus(QString value);
	void showToast(QString value);
	void runClient(std::function<void(mist::Client&)> task, bool toast_errors = true);
	void createClient(const QString& server);
	void resetConnectionState();
	void updateCaptureProtection();
	void applyCaptureProtection();
	void updateNetworkPrivacyState();
	void startClientIfAllowed();

	std::shared_ptr<mist::Client> client_;
	QFutureSynchronizer<void> futures_;
	MessageListModel messages_;
	QTimer tick_timer_;
	QTimer toast_timer_;
	bool dark_mode_ = true;
	bool chinese_ = true;
	bool reduced_motion_ = false;
	bool bound_ = false;
	bool keep_chat_ = false;
	bool busy_ = false;
	int totp_revision_ = 0;
	QString live_id_;
	QString status_text_;
	QString session_id_;
	QString peer_id_;
	QString incoming_session_;
	QString incoming_peer_;
	QString one_time_key_;
	QString toast_;
	mist::Json incoming_file_offer_;
	QString incoming_file_session_;
	QString file_name_;
	QString file_size_text_;
	QString file_transfer_status_;
	double file_transfer_progress_ = 0.0;
	bool file_transferring_ = false;
	qint64 identity_expires_at_ = 0;
	int identity_seconds_ = 0;
	double identity_progress_ = 0.0;
	bool compose_burn_ = false;
	bool capture_protected_ = false;
	bool proxy_or_vpn_detected_ = false;
	bool unproxied_run_confirmed_ = false;
	int route_mode_ = 0;
	bool client_started_ = false;
	QString official_server_url_;
	QString active_server_url_;
	QString custom_relay_url_;
	QString custom_relay_status_;
	int custom_relay_state_ = -1;
	bool custom_relay_testing_ = false;
	QString network_privacy_status_;
	bool update_required_ = false;
	bool update_checking_ = false;
	double update_progress_ = 0.0;
	QString latest_version_;
	QString update_url_;
	QString update_sha256_;
	QString update_signature_;
	QString update_status_;
	QNetworkAccessManager network_;
};
