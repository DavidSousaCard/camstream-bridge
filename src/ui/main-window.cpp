/* CamStream Bridge — implementacao da janela principal Qt6 + bandeja. */
#include "main-window.hpp"

#include <QAction>
#include <QApplication>
#include <QCloseEvent>
#include <QDateTime>
#include <QDesktopServices>
#include <QDialog>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFrame>
#include <QHBoxLayout>
#include <QMessageBox>
#include <QScrollArea>
#include <QTextCursor>
#include <QTextStream>
#include <QUrl>
#include <cmath>

namespace bridge::ui {

MainWindow::MainWindow(BridgeEngine &engine,
		       const BridgeSettings &initialSettings,
		       const QString &logsDir, QWidget *parent)
	: QMainWindow(parent), engine_(engine), settings_(initialSettings),
	  logsDir_(logsDir)
{
	setWindowTitle("CamStream Bridge");
	setMinimumSize(720, 520);
	resize(840, 600);
	setWindowIcon(makeAppIcon(TrayIndicator::Amber));

	auto *central = new QWidget(this);
	auto *root = new QVBoxLayout(central);
	root->setContentsMargins(0, 0, 0, 0);
	root->setSpacing(0);

	buildHeader(root);

	tabs_ = new QTabWidget(central);
	tabs_->setDocumentMode(true);
	tabs_->addTab(buildCamerasTab(), "Câmeras");
	tabs_->addTab(buildSettingsTab(), "Configurações");
	tabs_->addTab(buildGuideTab(), "Guia rápido");

	auto *tabWrapper = new QWidget(central);
	auto *tabWrapperLayout = new QVBoxLayout(tabWrapper);
	tabWrapperLayout->setContentsMargins(16, 12, 16, 12);
	tabWrapperLayout->addWidget(tabs_);
	root->addWidget(tabWrapper, 1);

	buildFooter(root);
	setCentralWidget(central);

	setupSystemTray();

	refreshTimer_ = new QTimer(this);
	refreshTimer_->setInterval(200); // 5 Hz — suave na UI, 0 ms na midia
	connect(refreshTimer_, &QTimer::timeout, this, &MainWindow::refreshUi);
	refreshTimer_->start();
	refreshUi();
}

MainWindow::~MainWindow() = default;

void MainWindow::bringToFront()
{
	showNormal();
	raise();
	activateWindow();
}

void MainWindow::closeEvent(QCloseEvent *event)
{
	if (!forceQuit_ && settings_.minimizeToTray && trayIcon_ &&
	    QSystemTrayIcon::isSystemTrayAvailable()) {
		hide();
		event->ignore();
		return;
	}
	event->accept();
}

void MainWindow::persistSettings()
{
	AppSettingsStore::save(settings_);
}

void MainWindow::quitApplication()
{
	forceQuit_ = true;
	if (refreshTimer_)
		refreshTimer_->stop();
	if (trayIcon_)
		trayIcon_->hide();
	engine_.stop();
	QApplication::quit();
}

void MainWindow::buildHeader(QVBoxLayout *root)
{
	auto *header = new QFrame(this);
	header->setObjectName("HeaderBar");
	auto *hl = new QHBoxLayout(header);
	hl->setContentsMargins(18, 14, 18, 14);
	hl->setSpacing(12);

	auto *brandCol = new QVBoxLayout();
	brandCol->setSpacing(2);

	auto *lblLogo = new QLabel(
		"<span style='color:#F2EEF8; font-size:18px; font-weight:800; "
		"letter-spacing:0.6px;'>CAMSTREAM </span>"
		"<span style='color:#F5A623; font-size:18px; font-weight:800; "
		"letter-spacing:0.6px;'>BRIDGE</span>",
		header);
	brandCol->addWidget(lblLogo);

	auto *lblSub = new QLabel(
		"Celular → vMix / Corte / SMIX / OBS (NDI)", header);
	lblSub->setObjectName("SubtitleLabel");
	brandCol->addWidget(lblSub);
	hl->addLayout(brandCol, 1);

	lblGlobalStatus_ = new QLabel("AGUARDANDO", header);
	lblGlobalStatus_->setObjectName("GlobalStatusBadge");
	lblGlobalStatus_->setAlignment(Qt::AlignCenter);
	lblGlobalStatus_->setMinimumWidth(148);
	hl->addWidget(lblGlobalStatus_);

	root->addWidget(header);
}

QWidget *MainWindow::buildCamerasTab()
{
	auto *page = new QWidget(this);
	auto *outer = new QVBoxLayout(page);
	outer->setContentsMargins(0, 12, 0, 0);
	outer->setSpacing(12);

	// Estado vazio: 3 passos curtos + botao "Ver guia"
	auto *empty = new QFrame(page);
	empty->setObjectName("EmptyStateCard");
	auto *el = new QVBoxLayout(empty);
	el->setContentsMargins(24, 24, 24, 24);
	el->setSpacing(12);

	auto *lblEmptyTitle =
		new QLabel("Nenhum celular conectado ainda", empty);
	lblEmptyTitle->setStyleSheet(
		"font-size: 16px; font-weight: 800; color: #F2EEF8;");
	el->addWidget(lblEmptyTitle);

	auto *lblSteps = new QLabel(
		"1. Abra o <b>CamStream Pro</b> no celular, na mesma rede Wi-Fi (ou cabo USB) do PC.<br/>"
		"2. Selecione o protocolo <b>Link</b> e toque em <b>Transmitir</b>.<br/>"
		"3. No Corte, vMix, SMIX ou OBS, adicione a fonte NDI <b>CamStream Bridge</b>.",
		empty);
	lblSteps->setWordWrap(true);
	lblSteps->setStyleSheet(
		"color: #B8AEC9; font-size: 13px; line-height: 1.5;");
	el->addWidget(lblSteps);

	auto *btnRow = new QHBoxLayout();
	auto *btnVerGuia = new QPushButton("Ver guia", empty);
	btnVerGuia->setObjectName("AccentButton");
	btnVerGuia->setCursor(Qt::PointingHandCursor);
	connect(btnVerGuia, &QPushButton::clicked, this,
		[this] { tabs_->setCurrentIndex(2); });
	btnRow->addWidget(btnVerGuia);
	btnRow->addStretch(1);
	el->addLayout(btnRow);

	emptyStateCard_ = empty;
	outer->addWidget(emptyStateCard_);

	// Area rolavel de cartoes de camera
	auto *scroll = new QScrollArea(page);
	scroll->setWidgetResizable(true);
	auto *container = new QWidget(scroll);
	cardsLayout_ = new QVBoxLayout(container);
	cardsLayout_->setContentsMargins(0, 0, 0, 0);
	cardsLayout_->setSpacing(12);
	cardsLayout_->addStretch(1);
	scroll->setWidget(container);
	outer->addWidget(scroll, 1);

	return page;
}

QWidget *MainWindow::buildSettingsTab()
{
	auto *scroll = new QScrollArea(this);
	scroll->setWidgetResizable(true);
	auto *page = new QWidget(scroll);
	auto *layout = new QVBoxLayout(page);
	layout->setContentsMargins(0, 12, 6, 0);
	layout->setSpacing(12);

	// Cartao Audio
	auto *audioCard = new QFrame(page);
	audioCard->setObjectName("SectionCard");
	auto *al = new QVBoxLayout(audioCard);
	al->setContentsMargins(16, 14, 16, 14);
	al->setSpacing(10);

	auto *lblAudioHeader = new QLabel("Áudio (saída NDI)", audioCard);
	lblAudioHeader->setStyleSheet("font-size: 14px; font-weight: 800;");
	al->addWidget(lblAudioHeader);

	auto *gainRow = new QHBoxLayout();
	gainRow->setSpacing(10);
	const int initGain = static_cast<int>(std::lround(settings_.audioGainDb));
	lblGainValue_ = new QLabel(
		QString("Ganho: %1%2 dB").arg(initGain >= 0 ? "+" : "").arg(initGain),
		audioCard);
	lblGainValue_->setFixedWidth(108);
	gainRow->addWidget(lblGainValue_);

	sliderGain_ = new QSlider(Qt::Horizontal, audioCard);
	sliderGain_->setRange(-12, 30);
	sliderGain_->setValue(initGain);
	connect(sliderGain_, &QSlider::valueChanged, this, [this](int val) {
		lblGainValue_->setText(
			QString("Ganho: %1%2 dB").arg(val >= 0 ? "+" : "").arg(val));
		settings_.audioGainDb = static_cast<float>(val);
		engine_.setAudioGainDb(settings_.audioGainDb);
		persistSettings();
	});
	gainRow->addWidget(sliderGain_, 1);

	settingsAudioMeter_ = new MiniAudioMeter(audioCard);
	gainRow->addWidget(settingsAudioMeter_);

	btnMuteAudio_ = new QPushButton(settings_.audioMuted ? "Mutado" : "Mudo",
					audioCard);
	btnMuteAudio_->setCheckable(true);
	btnMuteAudio_->setChecked(settings_.audioMuted);
	if (settings_.audioMuted) {
		btnMuteAudio_->setStyleSheet(
			"background-color: #C81E2B; color: #FFFFFF;");
	}
	btnMuteAudio_->setCursor(Qt::PointingHandCursor);
	connect(btnMuteAudio_, &QPushButton::toggled, this, [this](bool muted) {
		settings_.audioMuted = muted;
		engine_.setAudioMuted(muted);
		btnMuteAudio_->setText(muted ? "Mutado" : "Mudo");
		btnMuteAudio_->setStyleSheet(
			muted ? "background-color: #C81E2B; color: #FFFFFF;"
			      : "");
		persistSettings();
	});
	gainRow->addWidget(btnMuteAudio_);
	al->addLayout(gainRow);
	layout->addWidget(audioCard);

	// Cartao Tally e NDI
	auto *ndiCard = new QFrame(page);
	ndiCard->setObjectName("SectionCard");
	auto *nl = new QVBoxLayout(ndiCard);
	nl->setContentsMargins(16, 14, 16, 14);
	nl->setSpacing(10);

	auto *lblNdiHeader = new QLabel("Tally, Fonte NDI e Comportamento", ndiCard);
	lblNdiHeader->setStyleSheet("font-size: 14px; font-weight: 800;");
	nl->addWidget(lblNdiHeader);

	auto *tallyModeRow = new QHBoxLayout();
	auto *lblTallyMode = new QLabel("Modo de Tally:", ndiCard);
	lblTallyMode->setFixedWidth(130);
	tallyModeRow->addWidget(lblTallyMode);

	comboTallyMode_ = new QComboBox(ndiCard);
	comboTallyMode_->addItem("Automático (Corte / vMix / SMIX / NDI)",
				 static_cast<int>(TallyMode::Auto));
	comboTallyMode_->addItem("Manual (botões no painel / bandeja)",
				 static_cast<int>(TallyMode::Manual));
	comboTallyMode_->addItem("Desligado", static_cast<int>(TallyMode::Off));
	const int tallyIdx = comboTallyMode_->findData(
		static_cast<int>(settings_.tallyMode));
	if (tallyIdx >= 0)
		comboTallyMode_->setCurrentIndex(tallyIdx);
	connect(comboTallyMode_, &QComboBox::currentIndexChanged, this,
		[this](int idx) {
			if (idx < 0)
				return;
			const auto mode = static_cast<TallyMode>(
				comboTallyMode_->itemData(idx).toInt());
			settings_.tallyMode = mode;
			engine_.setTallyMode(mode);
			persistSettings();
		});
	tallyModeRow->addWidget(comboTallyMode_, 1);
	nl->addLayout(tallyModeRow);

	auto *ndiNameRow = new QHBoxLayout();
	auto *lblNdiName = new QLabel("Prefixo NDI padrão:", ndiCard);
	lblNdiName->setFixedWidth(130);
	ndiNameRow->addWidget(lblNdiName);

	editNdiName_ = new QLineEdit(settings_.ndiSourceName, ndiCard);
	editNdiName_->setToolTip(
		"Usado como prefixo padrão de novas câmeras. Cada câmera pode ser renomeada individualmente na aba Câmeras.");
	ndiNameRow->addWidget(editNdiName_, 1);

	btnApplyNdiName_ = new QPushButton("Aplicar", ndiCard);
	btnApplyNdiName_->setCursor(Qt::PointingHandCursor);
	connect(btnApplyNdiName_, &QPushButton::clicked, this, [this] {
		const QString clean = editNdiName_->text().trimmed();
		if (clean.isEmpty())
			return;
		settings_.ndiSourceName = clean;
		engine_.setNdiSourceName(clean.toStdString());
		persistSettings();
	});
	ndiNameRow->addWidget(btnApplyNdiName_);
	nl->addLayout(ndiNameRow);

	chkMinimizeToTray_ =
		new QCheckBox("Minimizar para a bandeja ao fechar a janela", ndiCard);
	chkMinimizeToTray_->setChecked(settings_.minimizeToTray);
	connect(chkMinimizeToTray_, &QCheckBox::toggled, this,
		[this](bool checked) {
			settings_.minimizeToTray = checked;
			persistSettings();
		});
	nl->addWidget(chkMinimizeToTray_);

	chkAutoReconnect_ =
		new QCheckBox("Reconexão automática ao celular", ndiCard);
	chkAutoReconnect_->setChecked(settings_.autoReconnect);
	connect(chkAutoReconnect_, &QCheckBox::toggled, this,
		[this](bool checked) {
			settings_.autoReconnect = checked;
			engine_.setAutoReconnect(checked);
			persistSettings();
		});
	nl->addWidget(chkAutoReconnect_);

#ifdef _WIN32
	const QString startLabel =
		"Iniciar com o Windows (minimizado na bandeja)";
#else
	const QString startLabel =
		"Iniciar com o sistema (minimizado na bandeja)";
#endif
	chkStartWithSystem_ = new QCheckBox(startLabel, ndiCard);
	chkStartWithSystem_->setChecked(
		AppSettingsStore::isStartWithSystemEnabled());
	connect(chkStartWithSystem_, &QCheckBox::toggled, this,
		[this](bool checked) {
			if (!AppSettingsStore::setStartWithSystemEnabled(checked)) {
				QMessageBox::warning(
					this, "Inicialização automática",
					"Não foi possível alterar a opção de inicialização com o sistema.");
			}
		});
	nl->addWidget(chkStartWithSystem_);

	auto *logsRow = new QHBoxLayout();
	auto *lblLogsDir = new QLabel("Pasta de logs:", ndiCard);
	lblLogsDir->setFixedWidth(130);
	logsRow->addWidget(lblLogsDir);

	editLogsDir_ = new QLineEdit(QDir::toNativeSeparators(logsDir_), ndiCard);
	editLogsDir_->setReadOnly(true);
	logsRow->addWidget(editLogsDir_, 1);

	auto *btnOpenLogs = new QPushButton("Abrir pasta", ndiCard);
	btnOpenLogs->setCursor(Qt::PointingHandCursor);
	connect(btnOpenLogs, &QPushButton::clicked, this,
		&MainWindow::openLogsFolder);
	logsRow->addWidget(btnOpenLogs);
	nl->addLayout(logsRow);
	layout->addWidget(ndiCard);

	// Cartao Log ao vivo
	auto *logCard = new QFrame(page);
	logCard->setObjectName("SectionCard");
	auto *ll = new QVBoxLayout(logCard);
	ll->setContentsMargins(16, 14, 16, 14);
	ll->setSpacing(8);

	auto *lblLogHeader = new QLabel("Log em tempo real", logCard);
	lblLogHeader->setStyleSheet("font-size: 14px; font-weight: 800;");
	ll->addWidget(lblLogHeader);

	logViewer_ = new QPlainTextEdit(logCard);
	logViewer_->setReadOnly(true);
	logViewer_->setMinimumHeight(130);
	logViewer_->setStyleSheet(
		"font-family: Consolas, monospace; font-size: 11.5px; "
		"background-color: #14101D; color: #B8AEC9;");
	ll->addWidget(logViewer_);
	layout->addWidget(logCard, 1);

	scroll->setWidget(page);
	return scroll;
}

QWidget *MainWindow::buildGuideTab()
{
	auto *scroll = new QScrollArea(this);
	scroll->setWidgetResizable(true);
	auto *page = new QWidget(scroll);
	auto *layout = new QVBoxLayout(page);
	layout->setContentsMargins(0, 12, 6, 0);
	layout->setSpacing(12);

	auto *stepsCard = new QFrame(page);
	stepsCard->setObjectName("SectionCard");
	auto *sl = new QVBoxLayout(stepsCard);
	sl->setContentsMargins(18, 16, 18, 16);
	sl->setSpacing(8);

	auto *lblT1 = new QLabel("Como conectar em 3 passos", stepsCard);
	lblT1->setStyleSheet("font-size: 15px; font-weight: 800; color: #F5A623;");
	sl->addWidget(lblT1);

	auto *lblBody1 = new QLabel(
		"<b>1.</b> Abra o <b>CamStream Pro</b> no celular, na mesma rede Wi-Fi do PC.<br/>"
		"<b>2.</b> Toque em <b>Transmitir</b> (modo <b>Link</b>).<br/>"
		"<b>3.</b> No Corte, vMix, SMIX ou OBS, adicione a fonte NDI <b>CamStream Bridge</b>.",
		stepsCard);
	lblBody1->setWordWrap(true);
	lblBody1->setStyleSheet("color: #F2EEF8; font-size: 13px;");
	sl->addWidget(lblBody1);
	layout->addWidget(stepsCard);

	auto *faqCard = new QFrame(page);
	faqCard->setObjectName("SectionCard");
	auto *fl = new QVBoxLayout(faqCard);
	fl->setContentsMargins(18, 16, 18, 16);
	fl->setSpacing(8);

	auto *lblT2 = new QLabel("Problemas comuns", faqCard);
	lblT2->setStyleSheet("font-size: 15px; font-weight: 800; color: #F2EEF8;");
	fl->addWidget(lblT2);

	auto *lblBody2 = new QLabel(
		"• <b>Fonte não aparece:</b> verifique se celular e PC estão na mesma rede, "
		"se o Firewall do Windows liberou na primeira execução e se o OBS não está "
		"com uma fonte CamStream Link aberta para o mesmo celular (o servidor do celular aceita 1 cliente por vez).<br/><br/>"
		"• <b>Aviso \"NDI Runtime not installed\" no Corte:</b> pode ser falso positivo "
		"se o NDI Tools já estiver instalado — fechar e reabrir o Corte costuma resolver.<br/><br/>"
		"• <b>Áudio baixo:</b> ajuste o controle de ganho na aba <b>Configurações</b>.<br/><br/>"
		"• <b>Imagem congelada / Placeholder:</b> o placeholder animado indica queda ou standby; "
		"o vídeo volta sozinho assim que o celular reconectar.",
		faqCard);
	lblBody2->setWordWrap(true);
	lblBody2->setStyleSheet("color: #B8AEC9; font-size: 13px;");
	fl->addWidget(lblBody2);
	layout->addWidget(faqCard);
	layout->addStretch(1);

	scroll->setWidget(page);
	return scroll;
}

void MainWindow::buildFooter(QVBoxLayout *root)
{
	auto *footer = new QFrame(this);
	footer->setObjectName("FooterBar");
	auto *fl = new QHBoxLayout(footer);
	fl->setContentsMargins(16, 8, 16, 8);
	fl->setSpacing(12);

	auto *lblVer = new QLabel(
		QString("CamStream Bridge v%1").arg(kAppVersion), footer);
	lblVer->setObjectName("MutedLabel");
	fl->addWidget(lblVer);
	fl->addStretch(1);

	auto *btnDiag = new QPushButton("Exportar diagnóstico", footer);
	btnDiag->setCursor(Qt::PointingHandCursor);
	connect(btnDiag, &QPushButton::clicked, this,
		&MainWindow::exportDiagnostics);
	fl->addWidget(btnDiag);

	auto *btnAbout = new QPushButton("Sobre / licenças", footer);
	btnAbout->setObjectName("LinkButton");
	btnAbout->setCursor(Qt::PointingHandCursor);
	connect(btnAbout, &QPushButton::clicked, this,
		&MainWindow::showAboutDialog);
	fl->addWidget(btnAbout);

	root->addWidget(footer);
}

void MainWindow::setupSystemTray()
{
	if (!QSystemTrayIcon::isSystemTrayAvailable())
		return;

	trayIcon_ = new QSystemTrayIcon(makeAppIcon(TrayIndicator::Amber), this);
	trayIcon_->setToolTip("CamStream Bridge — Aguardando");

	trayMenu_ = new QMenu(this);
	auto *actOpen = trayMenu_->addAction("Abrir CamStream Bridge");
	connect(actOpen, &QAction::triggered, this, &MainWindow::bringToFront);

	trayMenu_->addSeparator();
	auto *tallySub = trayMenu_->addMenu("Tally rápido (câmera principal)");
	connect(tallySub->addAction("Program (NO AR)"), &QAction::triggered,
		this, [this] {
			engine_.setManualTally(
				camstream::protocol::TallyState::Program);
		});
	connect(tallySub->addAction("Preview"), &QAction::triggered, this,
		[this] {
			engine_.setManualTally(
				camstream::protocol::TallyState::Preview);
		});
	connect(tallySub->addAction("Standby"), &QAction::triggered, this,
		[this] {
			engine_.setManualTally(
				camstream::protocol::TallyState::Standby);
		});

	trayMenu_->addSeparator();
	auto *actQuit = trayMenu_->addAction("Sair");
	connect(actQuit, &QAction::triggered, this,
		&MainWindow::quitApplication);

	trayIcon_->setContextMenu(trayMenu_);
	connect(trayIcon_, &QSystemTrayIcon::activated, this,
		[this](QSystemTrayIcon::ActivationReason reason) {
			if (reason == QSystemTrayIcon::Trigger ||
			    reason == QSystemTrayIcon::DoubleClick) {
				if (isVisible() && !isMinimized())
					hide();
				else
					bringToFront();
			}
		});
	trayIcon_->show();
}

void MainWindow::refreshUi()
{
	const EngineSnapshot snap = engine_.snapshot();
	updateOverallStatusBadge(snap);
	updateCameraCards(snap);
	updateTrayState(snap);
	checkCriticalNotifications(snap);

	// Medidor de audio na aba Configuracoes (maior pico entre cameras ativas)
	if (settingsAudioMeter_) {
		float peakDb = -60.0f;
		bool anyUnmuted = false;
		for (const auto &c : snap.cameras) {
			if (!c.enabled)
				continue;
			if (!c.audioMuted) {
				anyUnmuted = true;
				if (c.audioDb > peakDb)
					peakDb = c.audioDb;
			}
		}
		settingsAudioMeter_->setLevelDb(
			peakDb, snap.audioMuted || !anyUnmuted);
	}

	// Atualiza log somente quando ha novas linhas
	if (logViewer_ && snap.recentLogs.size() != lastLogCount_) {
		lastLogCount_ = snap.recentLogs.size();
		QString text;
		text.reserve(static_cast<int>(lastLogCount_ * 64));
		for (const auto &line : snap.recentLogs) {
			text += QString::fromStdString(line);
			text += '\n';
		}
		logViewer_->setPlainText(text);
		logViewer_->moveCursor(QTextCursor::End);
	}
}

void MainWindow::updateOverallStatusBadge(const EngineSnapshot &snap)
{
	const QString camSuffix =
		snap.activeCameraCount > 1
			? QString("  •  %1 CÂM").arg(snap.activeCameraCount)
			: QString();
	switch (snap.overallStatus) {
	case OverallStatus::OnAir:
		lblGlobalStatus_->setText("● NO AR" + camSuffix);
		lblGlobalStatus_->setStyleSheet(
			"background-color: #1E7A3C; color: #5EE07D; "
			"border: 1px solid #5EE07D; border-radius: 9px; "
			"padding: 7px 14px; font-size: 13px; font-weight: 800;");
		break;
	case OverallStatus::NoSignal:
		lblGlobalStatus_->setText("● SEM SINAL" + camSuffix);
		lblGlobalStatus_->setStyleSheet(
			"background-color: #C81E2B; color: #FFFFFF; "
			"border: 1px solid #FF6B77; border-radius: 9px; "
			"padding: 7px 14px; font-size: 13px; font-weight: 800;");
		break;
	case OverallStatus::Waiting:
	default:
		if (snap.hasActiveVideo && snap.ndiAvailable) {
			lblGlobalStatus_->setText("● VÍDEO PRONTO" + camSuffix);
			lblGlobalStatus_->setToolTip(
				"Celular transmitindo vídeo para o Bridge. Conecte a fonte NDI no Corte/vMix/OBS.");
			lblGlobalStatus_->setStyleSheet(
				"background-color: #1B3B2B; color: #5EE07D; "
				"border: 1px solid #3C8C5A; border-radius: 9px; "
				"padding: 7px 14px; font-size: 13px; font-weight: 800;");
		} else {
			lblGlobalStatus_->setText(
				(snap.ndiAvailable ? QString("● AGUARDANDO")
						   : QString("● NDI AUSENTE")) +
				camSuffix);
			lblGlobalStatus_->setToolTip(
				snap.ndiAvailable
					? "Aguardando transmissão do celular."
					: "NDI Runtime não encontrado no Windows.");
			lblGlobalStatus_->setStyleSheet(
				"background-color: #3B2810; color: #F5A623; "
				"border: 1px solid #F5A623; border-radius: 9px; "
				"padding: 7px 14px; font-size: 13px; font-weight: 800;");
		}
		break;
	}
}

void MainWindow::updateCameraCards(const EngineSnapshot &snap)
{
	const bool empty = snap.cameras.empty();
	emptyStateCard_->setVisible(empty);

	while (cameraCards_.size() < snap.cameras.size()) {
		auto *card = new CameraCard(this);
		connect(card, &CameraCard::manualTallyClicked, this,
			[this](const QString &id,
			       camstream::protocol::TallyState state) {
				engine_.setCameraManualTally(id.toStdString(),
							     state);
			});
		connect(card, &CameraCard::muteToggled, this,
			[this](const QString &id, bool muted) {
				settings_.cameraMuted.insert(id, muted);
				engine_.setCameraAudioMuted(id.toStdString(),
							    muted);
				persistSettings();
			});
		connect(card, &CameraCard::enabledToggled, this,
			[this](const QString &id, bool enabled) {
				engine_.setCameraEnabled(id.toStdString(),
							 enabled);
			});
		connect(card, &CameraCard::renameNdiRequested, this,
			[this](const QString &id, const QString &newName) {
				settings_.cameraNdiNames.insert(id, newName);
				engine_.setCameraNdiName(id.toStdString(),
							 newName.toStdString());
				persistSettings();
			});
		// Insere antes do stretch final
		cardsLayout_->insertWidget(
			static_cast<int>(cameraCards_.size()), card);
		cameraCards_.push_back(card);
	}
	while (cameraCards_.size() > snap.cameras.size()) {
		auto *card = cameraCards_.back();
		cameraCards_.pop_back();
		cardsLayout_->removeWidget(card);
		card->deleteLater();
	}

	bool settingsChanged = false;
	for (std::size_t i = 0; i < snap.cameras.size(); ++i) {
		const auto &cam = snap.cameras[i];
		const QString qId = QString::fromStdString(cam.id);
		const QString qNdi = QString::fromStdString(cam.ndiSourceName);
		if (!qId.isEmpty() && !qNdi.isEmpty() &&
		    !settings_.cameraNdiNames.contains(qId)) {
			settings_.cameraNdiNames.insert(qId, qNdi);
			settingsChanged = true;
		}
		cameraCards_[i]->updateFromSnapshot(cam, snap.tallyMode);
	}
	if (settingsChanged)
		persistSettings();
}

void MainWindow::updateTrayState(const EngineSnapshot &snap)
{
	if (!trayIcon_)
		return;
	TrayIndicator ind = TrayIndicator::Gray;
	QString tip = "CamStream Bridge — Aguardando celular";
	if (snap.overallStatus == OverallStatus::OnAir) {
		ind = TrayIndicator::Green;
		tip = snap.activeCameraCount > 1
			      ? QString("CamStream Bridge — NO AR (%1 câmeras)")
					.arg(snap.activeCameraCount)
			      : QString("CamStream Bridge — NO AR");
	} else if (snap.overallStatus == OverallStatus::NoSignal) {
		ind = TrayIndicator::Red;
		tip = "CamStream Bridge — SEM SINAL (placeholder no ar)";
	} else if (snap.ndiAvailable) {
		ind = TrayIndicator::Amber;
		tip = "CamStream Bridge — Aguardando transmissão";
	}

	if (ind != lastTrayIndicator_) {
		lastTrayIndicator_ = ind;
		const QIcon ic = makeAppIcon(ind);
		trayIcon_->setIcon(ic);
		setWindowIcon(ic);
	}
	trayIcon_->setToolTip(tip);
}

void MainWindow::checkCriticalNotifications(const EngineSnapshot &snap)
{
	if (!trayIcon_ || !trayIcon_->supportsMessages())
		return;

	for (const auto &c : snap.cameras) {
		auto &st = alertStates_[c.id];
		if (!c.enabled) {
			st.prevStreaming = false;
			continue;
		}
		const QString camName = QString::fromStdString(c.name);
		if (c.hasStatus) {
			if (c.batteryPct >= 0 && c.batteryPct < 12 &&
			    !c.charging) {
				if (!st.alertedLowBat) {
					st.alertedLowBat = true;
					trayIcon_->showMessage(
						"Bateria crítica no celular",
						QString("%1 está com %2% de bateria.")
							.arg(camName)
							.arg(c.batteryPct),
						QSystemTrayIcon::Warning, 5000);
				}
			} else if (c.batteryPct >= 18 || c.charging) {
				st.alertedLowBat = false;
			}

			const double tempC = c.batteryTempTenthsC > -9000
						     ? c.batteryTempTenthsC /
							       10.0
						     : 0.0;
			if (tempC >= 45.0) {
				if (!st.alertedHighTemp) {
					st.alertedHighTemp = true;
					trayIcon_->showMessage(
						"Temperatura alta no celular",
						QString("%1 atingiu %2 °C.")
							.arg(camName)
							.arg(tempC, 0, 'f', 1),
						QSystemTrayIcon::Warning, 5000);
				}
			} else if (tempC > 0.0 && tempC <= 42.0) {
				st.alertedHighTemp = false;
			}
		}

		if (st.prevStreaming && !c.streaming && c.placeholderOnAir) {
			trayIcon_->showMessage(
				"Sinal da câmera interrompido",
				QString("%1 caiu — placeholder animado no ar. Aguardando reconexão.")
					.arg(camName),
				QSystemTrayIcon::Warning, 4500);
		}
		st.prevStreaming = c.streaming;
	}
}

void MainWindow::openLogsFolder()
{
	QDir().mkpath(logsDir_);
	QDesktopServices::openUrl(QUrl::fromLocalFile(logsDir_));
}

void MainWindow::exportDiagnostics()
{
	const QString defaultName =
		QString("camstream-bridge-diagnostico-%1.zip")
			.arg(QDateTime::currentDateTime().toString(
				"yyyyMMdd-HHmmss"));
	const QString path = QFileDialog::getSaveFileName(
		this, "Exportar diagnóstico do CamStream Bridge", defaultName,
		"Pacote ZIP (*.zip)");
	if (path.isEmpty())
		return;

	if (!engine_.exportDiagnosticZip(path.toStdString())) {
		QMessageBox::warning(this, "Erro ao exportar",
				     "Não foi possível gravar o arquivo ZIP de diagnóstico.");
		return;
	}
	QMessageBox::information(this, "Diagnóstico exportado",
				 "Pacote ZIP de diagnóstico salvo em:\n" + path);
}

void MainWindow::showAboutDialog()
{
	QMessageBox box(this);
	box.setWindowTitle("Sobre o CamStream Bridge");
	box.setIcon(QMessageBox::Information);
	box.setText(QString("<b>CamStream Bridge v%1</b><br/>"
			    "Duo Mídia &amp; Apps — Cliente desktop para o CamStream Pro")
			    .arg(kAppVersion));
	box.setInformativeText(
		"Componentes de terceiros e licenças:\n\n"
		"• Qt 6 Widgets / Network: licenciado sob LGPL v3 (ligação dinâmica).\n"
		"• FFmpeg: bibliotecas sob LGPL v2.1+ (ligação dinâmica; https://ffmpeg.org).\n"
		"• NDI®: utiliza o runtime NDI instalado no computador do usuário; "
		"nenhum binário NDI é redistribuído. NDI® é marca registrada da Vizrt NDI AB (https://ndi.video).\n"
		"• CamStream Core: licença MIT.\n"
		"• CamStream Link (plugin OBS): licença GPL v2+.");
	box.exec();
}

} // namespace bridge::ui
