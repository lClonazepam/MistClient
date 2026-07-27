#include "mist_view_model.h"

#include <QGuiApplication>
#include <QFile>
#include <QFileInfo>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickImageProvider>
#include <QQuickStyle>
#include <QTimer>

#include <qrcodegen.hpp>

#include <algorithm>
#include <cstdlib>
#include <functional>

namespace {

void installDiagnosticLog() {
	const char* path = std::getenv("MIST_DIAGNOSTIC_LOG");
	if (!path || !*path) return;
	static QFile log(QString::fromUtf8(path));
	if (!log.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) return;
	qInstallMessageHandler([](QtMsgType, const QMessageLogContext&, const QString& message) {
		log.write(message.toUtf8());
		log.write("\n");
		log.flush();
	});
}

class QrImageProvider final : public QQuickImageProvider {
public:
	explicit QrImageProvider(std::function<QString()> value)
		: QQuickImageProvider(QQuickImageProvider::Image), value_(std::move(value)) {}

	QImage requestImage(const QString&, QSize* size, const QSize& requested_size) override {
		const auto qr = qrcodegen::QrCode::encodeText(
			value_().toUtf8().constData(), qrcodegen::QrCode::Ecc::MEDIUM);
		const int modules = qr.getSize();
		const int target = std::max(180, std::min(
			requested_size.width() > 0 ? requested_size.width() : 240,
			requested_size.height() > 0 ? requested_size.height() : 240));
		const int quiet = 4;
		const int scale = std::max(1, target / (modules + quiet * 2));
		const int side = (modules + quiet * 2) * scale;
		QImage image(side, side, QImage::Format_ARGB32_Premultiplied);
		image.fill(Qt::white);
		for (int y = 0; y < modules; ++y) {
			for (int x = 0; x < modules; ++x) {
				if (!qr.getModule(x, y)) continue;
				for (int dy = 0; dy < scale; ++dy) {
					for (int dx = 0; dx < scale; ++dx) {
						image.setPixelColor((x + quiet) * scale + dx,
							(y + quiet) * scale + dy, Qt::black);
					}
				}
			}
		}
		if (size) *size = image.size();
		return image;
	}

private:
	std::function<QString()> value_;
};

}

int main(int argc, char* argv[]) {
	installDiagnosticLog();
	QGuiApplication app(argc, argv);
	QCoreApplication::setOrganizationName("MIST");
	QCoreApplication::setApplicationName("MIST Desktop");
	QQuickStyle::setStyle("Basic");

	QString server = QStringLiteral("http://93.127.141.226:10054");
	bool lite = QFileInfo(QCoreApplication::applicationFilePath()).baseName().contains(
		QStringLiteral("lite"), Qt::CaseInsensitive);
#ifdef MIST_LITE_DEFAULT_BUILD
	lite = true;
#endif
	if (const char* configured = std::getenv("MIST_SERVER_URL")) {
		server = QString::fromUtf8(configured);
	}
	for (int i = 1; i < argc; ++i) {
		if (QString::fromUtf8(argv[i]) == QStringLiteral("--server") && i + 1 < argc) {
			server = QString::fromUtf8(argv[++i]);
		}
		else if (QString::fromUtf8(argv[i]) == QStringLiteral("--lite")) lite = true;
	}

	MistViewModel view_model(server);
	QQmlApplicationEngine engine;
	engine.rootContext()->setContextProperty(QStringLiteral("mist"), &view_model);
	engine.rootContext()->setContextProperty(QStringLiteral("mistLite"), lite);
#ifdef Q_OS_ANDROID
	engine.rootContext()->setContextProperty(QStringLiteral("mistMobile"), true);
#else
	engine.rootContext()->setContextProperty(QStringLiteral("mistMobile"), false);
#endif
	engine.addImageProvider(QStringLiteral("qr"),
		new QrImageProvider([&view_model] { return view_model.totpUri(); }));
	QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed,
		&app, [] { QCoreApplication::exit(EXIT_FAILURE); }, Qt::QueuedConnection);
	engine.loadFromModule("Mist.Desktop", "Main");
	if (const char* exit_ms = std::getenv("MIST_TEST_EXIT_MS")) {
		QTimer::singleShot(std::max(1, std::atoi(exit_ms)), &app, &QCoreApplication::quit);
	}
	return app.exec();
}
