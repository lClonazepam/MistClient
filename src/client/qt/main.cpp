#include "mist_view_model.h"

#include <QGuiApplication>
#include <QFile>
#include <QFileInfo>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QMutex>
#include <QMutexLocker>
#include <QQuickImageProvider>
#include <QQuickStyle>
#include <QTextStream>
#include <QTimer>

#include <qrcodegen.hpp>

#include <algorithm>
#include <cstdlib>
#include <functional>

namespace {

QFile* diagnostic_output = nullptr;
QMutex diagnostic_mutex;

void diagnosticMessageHandler(QtMsgType type, const QMessageLogContext& context, const QString& message) {
	QMutexLocker lock(&diagnostic_mutex);
	if (!diagnostic_output) return;
	QTextStream stream(diagnostic_output);
	stream << qFormatLogMessage(type, context, message) << '\n';
	stream.flush();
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
	QGuiApplication app(argc, argv);
	QGuiApplication::setWindowIcon(QIcon(QStringLiteral(":/src/client/mist.png")));
	QCoreApplication::setOrganizationName("MIST");
#if defined(Q_OS_IOS) || defined(Q_OS_ANDROID)
	QCoreApplication::setApplicationName("MIST");
#else
	QCoreApplication::setApplicationName("MIST Desktop");
#endif
	QQuickStyle::setStyle("Basic");

	QString server = QStringLiteral("https://pct.monster/mist-api");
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

	QFile diagnostic_file;
	const QString diagnostic_log = qEnvironmentVariable("MIST_DIAGNOSTIC_LOG");
	if (!diagnostic_log.isEmpty()) {
		diagnostic_file.setFileName(diagnostic_log);
		if (diagnostic_file.open(QIODevice::WriteOnly | QIODevice::Text)) {
			diagnostic_output = &diagnostic_file;
			qInstallMessageHandler(diagnosticMessageHandler);
		}
	}

	MistViewModel view_model(server);
	QQmlApplicationEngine engine;
	engine.rootContext()->setContextProperty(QStringLiteral("mist"), &view_model);
	engine.rootContext()->setContextProperty(QStringLiteral("mistLite"), lite);
#if defined(Q_OS_ANDROID) || defined(Q_OS_IOS)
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
	const int result = app.exec();
	qInstallMessageHandler(nullptr);
	diagnostic_output = nullptr;
	return result;
}
