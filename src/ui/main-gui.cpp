/* CamStream Bridge — ponto de entrada GUI Qt6 (sem janela de console). */
#include "../engine/bridge-engine.hpp"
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
	app.setOrganizationName("Duo Midia & Apps");
	app.setApplicationVersion(bridge::ui::kAppVersion);
	app.setQuitOnLastWindowClosed(false);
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
		// Ja existe uma instancia rodando (ja pedimos para traze-la a frente).
		return 0;
	}

	bridge::EngineOptions engOpt;
	engOpt.preferredDeviceName = parser.value(optDevice).toStdString();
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
	engOpt.enableNdi = !parser.isSet(optNoNdi);

	bridge::BridgeEngine engine;
	engine.start(engOpt);

	bridge::ui::MainWindow window(engine);
	QObject::connect(&singleInstance,
			 &bridge::ui::SingleInstanceGuard::raiseRequested,
			 &window, &bridge::ui::MainWindow::bringToFront);

	if (!parser.isSet(optMinimized))
		window.show();

	const int rc = app.exec();
	engine.stop();
	return rc;
}
