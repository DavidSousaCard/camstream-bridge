/* CamStream Bridge — ponto de entrada GUI Qt6 (sem janela de console). */
#include "../engine/bridge-engine.hpp"
#include "app-settings.hpp"
#include "main-window.hpp"
#include "single-instance.hpp"
#include "theme.hpp"

#include <QApplication>
#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QGuiApplication>
#include <QPalette>
#include <QString>
#include <QStyleFactory>

namespace {

void applyDarkBasePalette(QApplication &app)
{
	QPalette dark;
	dark.setColor(QPalette::Window, QColor(0x05, 0x06, 0x08));
	dark.setColor(QPalette::WindowText, Qt::white);
	dark.setColor(QPalette::Base, QColor(0x09, 0x0B, 0x10));
	dark.setColor(QPalette::AlternateBase, QColor(0x10, 0x13, 0x1A));
	dark.setColor(QPalette::ToolTipBase, QColor(0x16, 0x19, 0x22));
	dark.setColor(QPalette::ToolTipText, Qt::white);
	dark.setColor(QPalette::Text, Qt::white);
	dark.setColor(QPalette::Button, QColor(0x16, 0x19, 0x22));
	dark.setColor(QPalette::ButtonText, Qt::white);
	dark.setColor(QPalette::Highlight, QColor(0xF5, 0x9E, 0x0B));
	dark.setColor(QPalette::HighlightedText, QColor(0x09, 0x0B, 0x0F));
	app.setPalette(dark);
}

} // namespace

int main(int argc, char **argv)
{
	QGuiApplication::setHighDpiScaleFactorRoundingPolicy(
		Qt::HighDpiScaleFactorRoundingPolicy::PassThrough);

	QApplication app(argc, argv);
	app.setApplicationName("CamStream Bridge");
	app.setOrganizationName("DuoMidia");
	app.setApplicationVersion(bridge::ui::kAppVersion);
	app.setQuitOnLastWindowClosed(false);
	QStyle *baseStyle = QStyleFactory::create(QStringLiteral("Fusion"));
	app.setStyle(new bridge::ui::BridgeStyle(baseStyle ? baseStyle
							   : app.style()));
	applyDarkBasePalette(app);
	app.setStyleSheet(bridge::ui::buildAppStylesheet());

	QCommandLineParser parser;
	parser.setApplicationDescription(
		"CamStream Bridge — recebe o CamStream Pro e publica em NDI");
	parser.addHelpOption();
	parser.addVersionOption();
	QCommandLineOption optDevice(
		"device", "Nome (ou trecho) do celular preferido.", "nome");
	QCommandLineOption optIp("ip", "IP[:PORTA] manual do celular.", "ip");
	QCommandLineOption optNoNdi("no-ndi", "Inicia sem saida NDI.");
	QCommandLineOption optMinimized(
		"minimized", "Inicia minimizado na bandeja do sistema.");
	parser.addOption(optDevice);
	parser.addOption(optIp);
	parser.addOption(optNoNdi);
	parser.addOption(optMinimized);
	parser.process(app);

	bridge::ui::SingleInstanceGuard singleInstance(
		"CamStreamBridge_SingleInstance_v1");
	if (!singleInstance.tryLock()) {
		return 0;
	}

	const bridge::ui::BridgeSettings saved = bridge::ui::AppSettingsStore::load();
	const QString logsDir = bridge::ui::AppSettingsStore::logsDirectoryPath();

	bridge::EngineOptions engOpt;
	engOpt.preferredDeviceName =
		parser.isSet(optDevice)
			? parser.value(optDevice).toStdString()
			: saved.preferredDeviceName.toStdString();
	const QString manualIp = parser.value(optIp);
	if (!manualIp.isEmpty()) {
		const int colon = manualIp.lastIndexOf(':');
		if (colon > 0) {
			engOpt.manualIp = manualIp.left(colon).toStdString();
			engOpt.manualPort = static_cast<std::uint16_t>(
				manualIp.mid(colon + 1).toUShort());
		} else {
			engOpt.manualIp = manualIp.toStdString();
		}
	}
	engOpt.ndiSourceName = saved.ndiSourceName.toStdString();
	engOpt.tallyMode = saved.tallyMode;
	engOpt.audioGainDb = saved.audioGainDb;
	engOpt.audioMuted = saved.audioMuted;
	engOpt.autoReconnect = saved.autoReconnect;
	engOpt.showPreviewThumbnails = saved.showPreviewThumbnails;
	engOpt.srt.enabled = saved.srtEnabled;
	engOpt.srt.mode = saved.srtMode.toStdString();
	engOpt.srt.host = saved.srtHost.toStdString();
	engOpt.srt.port = static_cast<std::uint16_t>(saved.srtPort);
	engOpt.srt.latencyMs = saved.srtLatencyMs;
	engOpt.vcamEnabled = saved.vcamEnabled;
	engOpt.vcamCameraId = saved.vcamCameraId.toStdString();
	engOpt.lanPin = saved.lanPin.toStdString();
	engOpt.logDir = logsDir.toStdString();
	engOpt.enableNdi = !parser.isSet(optNoNdi);
	for (auto it = saved.cameraNdiNames.cbegin();
	     it != saved.cameraNdiNames.cend(); ++it) {
		engOpt.cameraNdiNames[it.key().toStdString()] =
			it.value().toStdString();
	}
	for (auto it = saved.cameraMuted.cbegin();
	     it != saved.cameraMuted.cend(); ++it) {
		engOpt.cameraMuted[it.key().toStdString()] = it.value();
	}

	bridge::BridgeEngine engine;
	engine.start(engOpt);

	bridge::ui::MainWindow window(engine, saved, logsDir);
	QObject::connect(&singleInstance,
			 &bridge::ui::SingleInstanceGuard::raiseRequested,
			 &window, &bridge::ui::MainWindow::bringToFront);

	if (!parser.isSet(optMinimized))
		window.show();

	const int rc = app.exec();
	engine.stop();
	return rc;
}
