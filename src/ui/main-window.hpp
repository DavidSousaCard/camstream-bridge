/* CamStream Bridge — janela principal Qt6 + bandeja do sistema (Fase 1). */
#pragma once

#include "../engine/bridge-engine.hpp"
#include "app-settings.hpp"
#include "camera-card.hpp"
#include "theme.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QMainWindow>
#include <QMenu>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSlider>
#include <QSystemTrayIcon>
#include <QTabWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <string>
#include <unordered_map>
#include <vector>

namespace bridge::ui {

class MainWindow : public QMainWindow {
	Q_OBJECT
public:
	explicit MainWindow(BridgeEngine &engine,
			    const BridgeSettings &initialSettings,
			    const QString &logsDir,
			    QWidget *parent = nullptr);
	~MainWindow() override;

	void bringToFront();

protected:
	void closeEvent(QCloseEvent *event) override;

private:
	void buildHeader(QVBoxLayout *root);
	QWidget *buildCamerasTab();
	QWidget *buildSettingsTab();
	QWidget *buildGuideTab();
	void buildFooter(QVBoxLayout *root);
	void setupSystemTray();

	void refreshUi();
	void updateOverallStatusBadge(const EngineSnapshot &snap);
	void updateCameraCards(const EngineSnapshot &snap);
	void updateTrayState(const EngineSnapshot &snap);
	void checkCriticalNotifications(const EngineSnapshot &snap);
	void exportDiagnostics();
	void openLogsFolder();
	void showAboutDialog();
	void quitApplication();
	void persistSettings();

	struct CameraAlertState {
		bool prevStreaming = false;
		bool alertedLowBat = false;
		bool alertedHighTemp = false;
	};

	BridgeEngine &engine_;
	BridgeSettings settings_;
	QString logsDir_;
	bool forceQuit_ = false;
	TrayIndicator lastTrayIndicator_ = TrayIndicator::Gray;
	std::unordered_map<std::string, CameraAlertState> alertStates_;
	std::size_t lastLogCount_ = 0;

	// Cabecalho
	QLabel *lblGlobalStatus_ = nullptr;

	// Abas
	QTabWidget *tabs_ = nullptr;

	// Aba Cameras
	QWidget *ndiMissingBanner_ = nullptr;
	QWidget *emptyStateCard_ = nullptr;
	QVBoxLayout *cardsLayout_ = nullptr;
	std::vector<CameraCard *> cameraCards_;

	// Aba Configuracoes
	QSlider *sliderGain_ = nullptr;
	QLabel *lblGainValue_ = nullptr;
	MiniAudioMeter *settingsAudioMeter_ = nullptr;
	QPushButton *btnMuteAudio_ = nullptr;
	QComboBox *comboTallyMode_ = nullptr;
	QLineEdit *editNdiName_ = nullptr;
	QPushButton *btnApplyNdiName_ = nullptr;
	QCheckBox *chkMinimizeToTray_ = nullptr;
	QCheckBox *chkStartWithSystem_ = nullptr;
	QCheckBox *chkAutoReconnect_ = nullptr;
	QLineEdit *editLogsDir_ = nullptr;
	QPlainTextEdit *logViewer_ = nullptr;

	// Bandeja
	QSystemTrayIcon *trayIcon_ = nullptr;
	QMenu *trayMenu_ = nullptr;
	QTimer *refreshTimer_ = nullptr;
};

} // namespace bridge::ui
