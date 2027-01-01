/* CamStream Bridge — janela principal Qt6 + bandeja do sistema (v2.0.0 Liquid Glass). */
#pragma once

#include "../engine/bridge-engine.hpp"
#include "app-settings.hpp"
#include "camera-card.hpp"
#include "segmented-vu-meter.hpp"
#include "theme.hpp"
#include "toggle-switch.hpp"

#include <QButtonGroup>
#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QMainWindow>
#include <QMenu>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSlider>
#include <QSpinBox>
#include <QStackedWidget>
#include <QSystemTrayIcon>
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
	void showEvent(QShowEvent *event) override;
	void hideEvent(QHideEvent *event) override;

private:
	QWidget *buildSidebar(QWidget *parent);
	QWidget *buildHeader(QWidget *parent);
	QWidget *buildCamerasPage();
	QWidget *buildAudioNdiPage();
	QWidget *buildVideoCallPage();
	QWidget *buildSettingsPage();
	QWidget *buildLogsPage();
	QWidget *buildGuidePage();
	void setupSystemTray();

	void switchPage(int index);
	void hideLanPinField();
	void applyGainChange(int db);
	void applyMuteChange(bool muted);
	void applySrtSettings();
	void updateSrtUrlDisplay(const std::vector<CameraSnapshot> &cameras);
	void addManualCameraDialog();

	void refreshUi();
	void updateOverallStatusBadge(const EngineSnapshot &snap);
	void updateCameraCards(const EngineSnapshot &snap);
	void updateAudioNdiLists(const EngineSnapshot &snap);
	void updateVideoCallPage(const EngineSnapshot &snap);
	void updateVideoCallGuideText();
	void updateLogsView(const EngineSnapshot &snap, bool forceRefresh);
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
	std::size_t clearedLogOffset_ = 0;
	QString lastStatusProp_;
	QString lastAudioListSig_;
	QString lastNdiListSig_;
	QString lastResolvedLanIp_;
	QString lastSrtDisplayUrl_;
	int logFilterIndex_ = 0;

	// Navegacao e cabecalho
	QButtonGroup *navGroup_ = nullptr;
	QLabel *lblScreenTitle_ = nullptr;
	QLabel *lblScreenSubtitle_ = nullptr;
	QLabel *lblGlobalStatus_ = nullptr;
	QStackedWidget *stack_ = nullptr;

	// Pagina 0: Cameras + Bottom Dock
	QWidget *ndiMissingBanner_ = nullptr;
	QWidget *emptyStateCard_ = nullptr;
	QVBoxLayout *cardsLayout_ = nullptr;
	std::vector<CameraCard *> cameraCards_;
	QSlider *dockSliderGain_ = nullptr;
	QLabel *dockLblGain_ = nullptr;
	SegmentedVuMeter *dockVuMeter_ = nullptr;
	QPushButton *dockBtnMute_ = nullptr;
	QLabel *dockLblTallyMode_ = nullptr;

	// Pagina 1: Audio & NDI
	struct AudioChannelRow {
		SegmentedVuMeter *vu = nullptr;
		QLabel *lblDb = nullptr;
	};

	QSlider *sliderGain_ = nullptr;
	QLabel *lblGainValue_ = nullptr;
	SegmentedVuMeter *masterVuMeter_ = nullptr;
	QPushButton *btnMuteAudio_ = nullptr;
	QVBoxLayout *audioChannelsLayout_ = nullptr;
	QVBoxLayout *ndiOutputsLayout_ = nullptr;
	std::unordered_map<std::string, AudioChannelRow> audioChannelRows_;
	ToggleSwitch *swSrtEnabled_ = nullptr;
	QLabel *lblSrtStatus_ = nullptr;
	QComboBox *comboSrtMode_ = nullptr;
	QLineEdit *editSrtHost_ = nullptr;
	QSpinBox *spinSrtPort_ = nullptr;
	QSpinBox *spinSrtLatency_ = nullptr;
	QLineEdit *editSrtUrl_ = nullptr;
	QPushButton *btnCopySrt_ = nullptr;

	// Pagina 2: Videochamada (DirectShow / v4l2loopback)
	ToggleSwitch *swVcamEnabled_ = nullptr;
	QLabel *lblVcamStatus_ = nullptr;
	QLabel *lblVcamNoVideoHint_ = nullptr;
	QComboBox *comboVcamCamera_ = nullptr;
	QButtonGroup *vcamAppGroup_ = nullptr;
	QLabel *lblVcamSteps_ = nullptr;
	QLabel *lblVcamSummary_ = nullptr;
	QString lastVcamListSig_;
	int vcamAppIndex_ = 0;

	// Pagina 3: Configuracoes
	QComboBox *comboTallyMode_ = nullptr;
	QLineEdit *editNdiName_ = nullptr;
	QPushButton *btnApplyNdiName_ = nullptr;
	QLineEdit *editLanPin_ = nullptr;
	QPushButton *btnTogglePinVisibility_ = nullptr;
	ToggleSwitch *swMinimizeToTray_ = nullptr;
	ToggleSwitch *swAutoReconnect_ = nullptr;
	ToggleSwitch *swPreviewThumb_ = nullptr;
	ToggleSwitch *swStartWithSystem_ = nullptr;
	QLineEdit *editLogsDir_ = nullptr;

	// Pagina 3: Logs de Sistema
	QButtonGroup *logFilterGroup_ = nullptr;
	QLineEdit *editLogSearch_ = nullptr;
	QPlainTextEdit *logViewer_ = nullptr;
	std::vector<std::string> cachedLogs_;

	// Bandeja
	QSystemTrayIcon *trayIcon_ = nullptr;
	QMenu *trayMenu_ = nullptr;
	QTimer *refreshTimer_ = nullptr;
};

} // namespace bridge::ui
