/* CamStream Bridge — ponto de entrada GUI Qt6 (sem janela de console). */
#include "../engine/bridge-engine.hpp"
#include "app-settings.hpp"
#include "main-window.hpp"
#include "single-instance.hpp"
#include "theme.hpp"

#include <QApplication>
#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QString>

int main(int argc, char **argv)
{
	QApplication app(argc, argv);
	app.setApplicationName("CamStream Bridge");
	app.setOrganizationName("DuoMidia");
	app.setApplicationVersion(bridge::ui::kAppVersion);
	app.setQuitOnLastWindowClosed(false);
	app.setStyle(new bridge::ui::BridgeStyle(app.style()));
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
