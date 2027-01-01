/* CamStream Bridge — implementacao da janela principal Qt6 + bandeja (v2.0.0 Liquid Glass). */
#include "main-window.hpp"

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QCloseEvent>
#include <QCoreApplication>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHideEvent>
#include <QHostAddress>
#include <QInputDialog>
#include <QMessageBox>
#include <QNetworkInterface>
#include <QScrollArea>
#include <QShowEvent>
#include <QSignalBlocker>
#include <QStyle>
#include <QTextCursor>
#include <QUrl>
#include <cmath>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <dwmapi.h>
#include <windows.h>
#ifdef _MSC_VER
#pragma comment(lib, "dwmapi.lib")
#endif
#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif
#endif

namespace bridge::ui {

namespace {

QFrame *makeDivider(QWidget *parent)
{
	auto *line = new QFrame(parent);
	line->setFixedHeight(1);
	line->setStyleSheet("background-color: #20242D;");
	return line;
}

QWidget *makeToggleRow(const QString &title, const QString &desc,
		       ToggleSwitch *&outSwitch, bool initialChecked,
		       QWidget *parent)
{
	auto *row = new QWidget(parent);
	auto *hl = new QHBoxLayout(row);
	hl->setContentsMargins(0, 6, 0, 6);
	hl->setSpacing(14);

	auto *textCol = new QVBoxLayout();
	textCol->setSpacing(2);
	auto *lblTitle = new QLabel(title, row);
	lblTitle->setStyleSheet(
		"font-size: 13.5px; font-weight: 700; color: #F2F4F7;");
	auto *lblDesc = new QLabel(desc, row);
	lblDesc->setWordWrap(true);
	lblDesc->setStyleSheet("font-size: 12px; color: #8A919E;");
	textCol->addWidget(lblTitle);
	textCol->addWidget(lblDesc);
	hl->addLayout(textCol, 1);

	outSwitch = new ToggleSwitch(row);
	outSwitch->setChecked(initialChecked);
	hl->addWidget(outSwitch, 0, Qt::AlignVCenter);
	return row;
}

QString tallyModeShortLabel(TallyMode mode)
{
	switch (mode) {
	case TallyMode::Auto:
		return "Tally: Automático";
	case TallyMode::Manual:
		return "Tally: Manual";
	case TallyMode::Off:
		return "Tally: Desligado";
	}
	return "Tally: Automático";
}

bool matchesLogCategory(const QString &line, int filterIdx)
{
	if (filterIdx == 0)
		return true;
	const QString low = line.toLower();
	if (filterIdx == 1) {
		return low.contains("conect") || low.contains("descoberta") ||
		       low.contains("welcome") || low.contains("ndi") ||
		       low.contains("link:");
	}
	if (filterIdx == 2) {
		return low.contains("tally") || low.contains("corte") ||
		       low.contains("vmix") || low.contains("pgm") ||
		       low.contains("prv");
	}
	if (filterIdx == 3) {
		return low.contains("config") || low.contains("remoto") ||
		       low.contains("lente") || low.contains("blackout");
	}
	if (filterIdx == 4) {
		return low.contains("erro") || low.contains("falha") ||
		       low.contains("aviso") || low.contains("atraso") ||
		       low.contains("sem sinal") || low.contains("ausente") ||
		       low.contains("warn");
	}
	return true;
}

bool isVirtualInterfaceName(const QString &name)
{
	const QString low = name.toLower();
	static const char *kVirtualHints[] = {
		"vethernet",  "hyper-v",   "wsl",      "vmware",
		"virtualbox", "vbox",      "docker",   "tailscale",
		"zerotier",   "hamachi",   "radmin",   "loopback",
		"teredo",     "isatap",    "wintun",   "wireguard",
		"nordlynx",   "virtual",   "bluetooth", "npcap",
	};
	for (const char *hint : kVirtualHints) {
		if (low.contains(QLatin1String(hint)))
			return true;
	}
	return false;
}

bool isPrivateLanIpv4(const QHostAddress &addr)
{
	bool ok = false;
	const quint32 ip = addr.toIPv4Address(&ok);
	if (!ok)
		return false;
	const quint8 a = (ip >> 24) & 0xFF;
	const quint8 b = (ip >> 16) & 0xFF;
	if (a == 192 && b == 168)
		return true;
	if (a == 10)
		return true;
	if (a == 172 && b >= 16 && b <= 31)
		return true;
	return false;
}

QString resolveLocalLanIp(const std::vector<CameraSnapshot> &cameras)
{
	std::vector<QHostAddress> phoneIps;
	for (const auto &c : cameras) {
		if (c.ip.empty())
			continue;
		QHostAddress addr(QString::fromStdString(c.ip));
		if (addr.protocol() == QAbstractSocket::IPv4Protocol &&
		    !addr.isLoopback()) {
			phoneIps.push_back(addr);
		}
	}

	QString bestPrivatePhysical;
	QString bestAnyPhysical;
	QString bestFallback;

	const auto ifaces = QNetworkInterface::allInterfaces();
	for (const auto &iface : ifaces) {
		const auto flags = iface.flags();
		if (!(flags & QNetworkInterface::IsUp) ||
		    !(flags & QNetworkInterface::IsRunning) ||
		    (flags & QNetworkInterface::IsLoopBack) ||
		    (flags & QNetworkInterface::IsPointToPoint)) {
			continue;
		}
		const bool isVirtual =
			isVirtualInterfaceName(iface.humanReadableName()) ||
			isVirtualInterfaceName(iface.name());

		for (const auto &entry : iface.addressEntries()) {
			const QHostAddress ip = entry.ip();
			if (ip.protocol() != QAbstractSocket::IPv4Protocol ||
			    ip.isLoopback() || ip.isLinkLocal()) {
				continue;
			}
			const QString ipStr = ip.toString();
			const int prefix = entry.prefixLength() > 0
						   ? entry.prefixLength()
						   : 24;

			// Prioridade 1: interface na mesma sub-rede de uma camera descoberta
			for (const auto &camIp : phoneIps) {
				if (camIp.isInSubnet(ip, prefix)) {
					if (!isVirtual)
						return ipStr;
					if (bestFallback.isEmpty())
						bestFallback = ipStr;
				}
			}

			if (!isVirtual) {
				if (isPrivateLanIpv4(ip) &&
				    bestPrivatePhysical.isEmpty()) {
					bestPrivatePhysical = ipStr;
				} else if (bestAnyPhysical.isEmpty()) {
					bestAnyPhysical = ipStr;
				}
			} else if (bestFallback.isEmpty()) {
				bestFallback = ipStr;
			}
		}
	}

	if (!bestPrivatePhysical.isEmpty())
		return bestPrivatePhysical;
	if (!bestAnyPhysical.isEmpty())
		return bestAnyPhysical;
	return bestFallback;
}

} // namespace

MainWindow::MainWindow(BridgeEngine &engine,
		       const BridgeSettings &initialSettings,
		       const QString &logsDir, QWidget *parent)
	: QMainWindow(parent), engine_(engine), settings_(initialSettings),
	  logsDir_(logsDir)
{
	setWindowTitle("CamStream Bridge");
	setMinimumSize(960, 620);
	resize(1160, 740);
	setWindowIcon(makeWindowIcon());

	auto *central = new QWidget(this);
	auto *root = new QVBoxLayout(central);
	root->setContentsMargins(0, 0, 0, 0);
	root->setSpacing(0);

	// Corpo principal: Sidebar esquerda + Area de conteudo direita (sem faixa RGB)
	auto *body = new QHBoxLayout();
	body->setContentsMargins(0, 0, 0, 0);
	body->setSpacing(0);

	body->addWidget(buildSidebar(central));

	auto *contentWrap = new QWidget(central);
	auto *contentCol = new QVBoxLayout(contentWrap);
	contentCol->setContentsMargins(0, 0, 0, 0);
	contentCol->setSpacing(0);

	contentCol->addWidget(buildHeader(contentWrap));

	stack_ = new QStackedWidget(contentWrap);
	stack_->addWidget(buildCamerasPage());
	stack_->addWidget(buildAudioNdiPage());
	stack_->addWidget(buildVideoCallPage());
	stack_->addWidget(buildSettingsPage());
	stack_->addWidget(buildLogsPage());
	stack_->addWidget(buildGuidePage());
	contentCol->addWidget(stack_, 1);

	body->addWidget(contentWrap, 1);
	root->addLayout(body, 1);
	setCentralWidget(central);

	switchPage(0);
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

void MainWindow::showEvent(QShowEvent *event)
{
	QMainWindow::showEvent(event);
#ifdef _WIN32
	const HWND hwnd = reinterpret_cast<HWND>(winId());
	if (hwnd) {
		const BOOL useDark = TRUE;
		DwmSetWindowAttribute(hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE,
				      &useDark, sizeof(useDark));
	}
#endif
}

void MainWindow::hideEvent(QHideEvent *event)
{
	hideLanPinField();
	QMainWindow::hideEvent(event);
}

void MainWindow::hideLanPinField()
{
	if (btnTogglePinVisibility_ && btnTogglePinVisibility_->isChecked()) {
		QSignalBlocker b(btnTogglePinVisibility_);
		btnTogglePinVisibility_->setChecked(false);
		btnTogglePinVisibility_->setIcon(
			makeEyeIcon(false, devicePixelRatioF()));
		btnTogglePinVisibility_->setToolTip("Mostrar PIN");
	}
	if (editLanPin_ && editLanPin_->echoMode() != QLineEdit::Password) {
		editLanPin_->setEchoMode(QLineEdit::Password);
	}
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

QWidget *MainWindow::buildSidebar(QWidget *parent)
{
	auto *sidebar = new QFrame(parent);
	sidebar->setObjectName("sidebar");
	sidebar->setFixedWidth(228);

	auto *sl = new QVBoxLayout(sidebar);
	sl->setContentsMargins(0, 16, 0, 14);
	sl->setSpacing(2);

	// Marca pura Optical C-Gate Bridge (sem squircle; nitida em qualquer DPI)
	auto *brandWrap = new QWidget(sidebar);
	auto *brandRow = new QHBoxLayout(brandWrap);
	brandRow->setContentsMargins(16, 2, 16, 12);
	brandRow->setSpacing(11);
	auto *lblIcon = new QLabel(brandWrap);
	lblIcon->setPixmap(makeBrandMarkPixmap(36, devicePixelRatioF()));
	lblIcon->setFixedSize(36, 36);
	brandRow->addWidget(lblIcon, 0, Qt::AlignVCenter);

	auto *brandText = new QVBoxLayout();
	brandText->setSpacing(0);
	auto *lblBrand1 = new QLabel("CAMSTREAM", brandWrap);
	lblBrand1->setObjectName("brandTitle");
	auto *lblBrand2 = new QLabel("BRIDGE", brandWrap);
	lblBrand2->setObjectName("brandBridge");
	auto *lblSub = new QLabel("NDI® · SRT · TALLY", brandWrap);
	lblSub->setObjectName("brandSubtitle");
	brandText->addWidget(lblBrand1);
	brandText->addWidget(lblBrand2);
	brandText->addWidget(lblSub);
	brandRow->addLayout(brandText, 1);
	sl->addWidget(brandWrap);

	sl->addWidget(makeDivider(sidebar));

	// Navegacao em 2 grupos (ROUTING / SYSTEM) com barra ativa esquerda 3px #E89611
	navGroup_ = new QButtonGroup(this);
	navGroup_->setExclusive(true);

	auto addSectionHeader = [&](const QString &text) {
		auto *lbl = new QLabel(text, sidebar);
		lbl->setObjectName("navSectionLabel");
		sl->addWidget(lbl);
	};
	auto addNavBtn = [&](int idx, const QString &label) {
		auto *btn = new QPushButton(label, sidebar);
		btn->setProperty("class", "navButton");
		btn->setCheckable(true);
		btn->setCursor(Qt::PointingHandCursor);
		if (idx == 0)
			btn->setChecked(true);
		navGroup_->addButton(btn, idx);
		sl->addWidget(btn);
	};

	addSectionHeader("ROUTING");
	addNavBtn(0, "Câmeras");
	addNavBtn(1, "Áudio && Saídas");
	addNavBtn(2, "Videochamada");

	addSectionHeader("SYSTEM");
	addNavBtn(3, "Configurações");
	addNavBtn(4, "Logs de Sistema");
	addNavBtn(5, "Guia rápido");

	connect(navGroup_, &QButtonGroup::idClicked, this,
		&MainWindow::switchPage);

	sl->addStretch(1);
	sl->addWidget(makeDivider(sidebar));

	auto *footWrap = new QWidget(sidebar);
	auto *fl = new QVBoxLayout(footWrap);
	fl->setContentsMargins(14, 10, 14, 0);
	fl->setSpacing(6);

	auto *lblVer = new QLabel(
		QString("CamStream Bridge v%1").arg(kAppVersion), footWrap);
	lblVer->setObjectName("MutedLabel");
	lblVer->setAlignment(Qt::AlignCenter);
	fl->addWidget(lblVer);

	auto *btnDiag = new QPushButton("Exportar diagnóstico", footWrap);
	btnDiag->setProperty("class", "btnSecondary");
	btnDiag->setCursor(Qt::PointingHandCursor);
	connect(btnDiag, &QPushButton::clicked, this,
		&MainWindow::exportDiagnostics);
	fl->addWidget(btnDiag);

	auto *btnAbout = new QPushButton("Sobre / licenças", footWrap);
	btnAbout->setObjectName("LinkButton");
	btnAbout->setCursor(Qt::PointingHandCursor);
	connect(btnAbout, &QPushButton::clicked, this,
		&MainWindow::showAboutDialog);
	fl->addWidget(btnAbout);
	sl->addWidget(footWrap);

	return sidebar;
}

QWidget *MainWindow::buildHeader(QWidget *parent)
{
	auto *header = new QFrame(parent);
	header->setObjectName("topHeaderBar");
	auto *hl = new QHBoxLayout(header);
	hl->setContentsMargins(20, 12, 20, 12);
	hl->setSpacing(12);

	auto *titleCol = new QVBoxLayout();
	titleCol->setSpacing(2);
	lblScreenTitle_ = new QLabel("Câmeras", header);
	lblScreenTitle_->setObjectName("screenTitle");
	lblScreenSubtitle_ = new QLabel(
		"Celular → Corte / vMix / SMIX / OBS (NDI)", header);
	lblScreenSubtitle_->setObjectName("screenSubtitle");
	titleCol->addWidget(lblScreenTitle_);
	titleCol->addWidget(lblScreenSubtitle_);
	hl->addLayout(titleCol, 1);

	lblGlobalStatus_ = new QLabel("● AGUARDANDO", header);
	lblGlobalStatus_->setObjectName("statusPillGlobal");
	lblGlobalStatus_->setProperty("status", "aguardando");
	lblGlobalStatus_->setAlignment(Qt::AlignCenter);
	lblGlobalStatus_->setMinimumWidth(156);
	hl->addWidget(lblGlobalStatus_);

	return header;
}

void MainWindow::switchPage(int index)
{
	if (!stack_ || index < 0 || index >= stack_->count())
		return;
	if (index != 3)
		hideLanPinField();
	stack_->setCurrentIndex(index);
	if (navGroup_) {
		if (auto *btn = navGroup_->button(index))
			btn->setChecked(true);
	}
	switch (index) {
	case 0:
		lblScreenTitle_->setText("Câmeras");
		lblScreenSubtitle_->setText(
			"Celular → Corte / vMix / SMIX / OBS (NDI)");
		break;
	case 1:
		lblScreenTitle_->setText("Áudio & Saídas");
		lblScreenSubtitle_->setText(
			"Ganho master, fontes NDI ativas e saída SRT (MPEG-TS sem re-encode)");
		break;
	case 2:
		lblScreenTitle_->setText("Videochamada");
		lblScreenSubtitle_->setText(
			"Câmera virtual (aparece como webcam no Zoom / Teams / Meet)");
		break;
	case 3:
		lblScreenTitle_->setText("Configurações");
		lblScreenSubtitle_->setText(
			"Tally automático, comportamento e pasta de logs");
		break;
	case 4:
		lblScreenTitle_->setText("Logs de Sistema");
		lblScreenSubtitle_->setText(
			"Diagnóstico em tempo real para suporte e bancada");
		break;
	case 5:
		lblScreenTitle_->setText("Guia rápido");
		lblScreenSubtitle_->setText(
			"Passo a passo offline, legenda de cores e solução de problemas");
		break;
	}
}

QWidget *MainWindow::buildCamerasPage()
{
	auto *page = new QWidget(this);
	auto *outer = new QVBoxLayout(page);
	outer->setContentsMargins(0, 0, 0, 0);
	outer->setSpacing(0);

	auto *body = new QWidget(page);
	auto *bl = new QVBoxLayout(body);
	bl->setContentsMargins(24, 16, 24, 14);
	bl->setSpacing(12);

	// Banner NDI Runtime ausente
	auto *ndiErr = new QFrame(body);
	ndiErr->setStyleSheet(
		"QFrame { background-color: #1A0C0C; "
		"border: 1px solid #E5352B; border-radius: 2px; }");
	auto *nel = new QHBoxLayout(ndiErr);
	nel->setContentsMargins(16, 12, 16, 12);
	nel->setSpacing(12);

	auto *lblNdiErrText = new QLabel(
		"<b>NDI Runtime não encontrado neste computador.</b><br/>"
		"<span style='color:#E5C9D0;'>Instale o <b>NDI Tools</b> gratuito (oficial da Vizrt) e reabra o CamStream Bridge "
		"para publicar suas câmeras no Corte, vMix, SMIX ou OBS.</span>",
		ndiErr);
	lblNdiErrText->setWordWrap(true);
	lblNdiErrText->setStyleSheet(
		"background: transparent; border: none; color: #FFFFFF; font-size: 13px;");
	nel->addWidget(lblNdiErrText, 1);

	auto *btnDownloadNdi = new QPushButton("Baixar NDI Tools", ndiErr);
	btnDownloadNdi->setProperty("class", "btnPrimary");
	btnDownloadNdi->setCursor(Qt::PointingHandCursor);
	connect(btnDownloadNdi, &QPushButton::clicked, this, [] {
		QDesktopServices::openUrl(QUrl("https://ndi.video/tools/"));
	});
	nel->addWidget(btnDownloadNdi);

	ndiMissingBanner_ = ndiErr;
	ndiMissingBanner_->setVisible(false);
	bl->addWidget(ndiMissingBanner_);

	// Estado vazio
	auto *empty = new QFrame(body);
	empty->setProperty("class", "deckCard");
	auto *el = new QVBoxLayout(empty);
	el->setContentsMargins(22, 20, 22, 20);
	el->setSpacing(12);

	auto *heroRow = new QHBoxLayout();
	heroRow->setSpacing(14);
	auto *lblHeroIcon = new QLabel(empty);
	lblHeroIcon->setPixmap(makeBrandMarkPixmap(44, devicePixelRatioF()));
	lblHeroIcon->setFixedSize(44, 44);
	heroRow->addWidget(lblHeroIcon, 0, Qt::AlignTop);

	auto *heroCol = new QVBoxLayout();
	heroCol->setSpacing(6);
	auto *lblEmptyTitle =
		new QLabel("Pronto para receber suas câmeras", empty);
	lblEmptyTitle->setStyleSheet(
		"font-size: 16px; font-weight: 700; color: #F2F4F7;");
	heroCol->addWidget(lblEmptyTitle);

	auto *lblFlow = new QLabel(
		"<span style='background:#07080B; border:1px solid #222630; padding:2px 8px; color:#F2F4F7;'>Celular (CamStream Pro)</span>"
		"  <span style='color:#E89611; font-weight:700;'>→</span>  "
		"<span style='background:#07080B; border:1px solid #E89611; padding:2px 8px; color:#E89611; font-weight:700;'>CamStream Bridge</span>"
		"  <span style='color:#E89611; font-weight:700;'>→</span>  "
		"<span style='background:#07080B; border:1px solid #2A2F3A; padding:2px 8px; color:#F2F4F7;'>Corte / vMix / SMIX / OBS (NDI®)</span>",
		empty);
	lblFlow->setWordWrap(true);
	lblFlow->setStyleSheet("font-size: 12px;");
	heroCol->addWidget(lblFlow);
	heroRow->addLayout(heroCol, 1);
	el->addLayout(heroRow);

	auto *lblSteps = new QLabel(
		"<b>1.</b> Abra o <b>CamStream Pro</b> no(s) celular(es), na mesma rede Wi-Fi (ou cabo USB) deste PC.<br/>"
		"<b>2.</b> Selecione o protocolo <b>Link</b> e toque em <b>Transmitir</b> — cada aparelho aparece automaticamente como um cartão aqui.<br/>"
		"<b>3.</b> No Corte, vMix, SMIX ou OBS, adicione a fonte NDI <b>CamStream Bridge</b> (e <b>CamStream - Nome</b> para câmeras adicionais).",
		empty);
	lblSteps->setWordWrap(true);
	lblSteps->setStyleSheet(
		"color: #8A919E; font-size: 13px; line-height: 1.55;");
	el->addWidget(lblSteps);

	auto *btnRow = new QHBoxLayout();
	btnRow->setSpacing(10);
	auto *btnVerGuia = new QPushButton("Abrir guia completo", empty);
	btnVerGuia->setProperty("class", "btnPrimary");
	btnVerGuia->setCursor(Qt::PointingHandCursor);
	connect(btnVerGuia, &QPushButton::clicked, this,
		[this] { switchPage(5); });
	btnRow->addWidget(btnVerGuia);

	auto *lblHintWait = new QLabel(
		"Escutando descoberta automática na rede local (UDP 47810)...",
		empty);
	lblHintWait->setStyleSheet("color: #636A76; font-size: 12px;");
	btnRow->addWidget(lblHintWait);
	btnRow->addStretch(1);
	el->addLayout(btnRow);

	emptyStateCard_ = empty;
	bl->addWidget(emptyStateCard_);

	// Area rolavel de cartoes
	auto *scroll = new QScrollArea(body);
	scroll->setWidgetResizable(true);
	auto *container = new QWidget(scroll);
	cardsLayout_ = new QVBoxLayout(container);
	cardsLayout_->setContentsMargins(0, 0, 4, 0);
	cardsLayout_->setSpacing(12);
	cardsLayout_->addStretch(1);
	scroll->setWidget(container);
	bl->addWidget(scroll, 1);

	outer->addWidget(body, 1);

	// Barra de status horizontal compacta (broadcast laptop friendly)
	auto *dock = new QFrame(page);
	dock->setObjectName("bottomDock");
	dock->setFixedHeight(38);
	auto *dl = new QHBoxLayout(dock);
	dl->setContentsMargins(20, 4, 20, 4);
	dl->setSpacing(10);

	const int initGain = static_cast<int>(std::lround(settings_.audioGainDb));
	dockLblGain_ = new QLabel(
		QString("Ganho %1%2 dB")
			.arg(initGain >= 0 ? "+" : "")
			.arg(initGain),
		dock);
	dockLblGain_->setFixedWidth(92);
	dockLblGain_->setStyleSheet("font-weight: 700; font-size: 12px;");
	dl->addWidget(dockLblGain_);

	dockSliderGain_ = new QSlider(Qt::Horizontal, dock);
	dockSliderGain_->setRange(-12, 30);
	dockSliderGain_->setValue(initGain);
	dockSliderGain_->setFixedWidth(130);
	connect(dockSliderGain_, &QSlider::valueChanged, this,
		&MainWindow::applyGainChange);
	dl->addWidget(dockSliderGain_);

	dockVuMeter_ = new SegmentedVuMeter(dock);
	dockVuMeter_->setFixedSize(110, 22);
	dl->addWidget(dockVuMeter_);

	dockBtnMute_ = new QPushButton(
		settings_.audioMuted ? "Mutado" : "Mudo", dock);
	dockBtnMute_->setCheckable(true);
	dockBtnMute_->setChecked(settings_.audioMuted);
	dockBtnMute_->setCursor(Qt::PointingHandCursor);
	if (settings_.audioMuted) {
		dockBtnMute_->setStyleSheet(
			"background-color: #E5352B; color: #FFFFFF; border-color: #E5352B;");
	}
	connect(dockBtnMute_, &QPushButton::toggled, this,
		&MainWindow::applyMuteChange);
	dl->addWidget(dockBtnMute_);

	dl->addStretch(1);

	dockLblTallyMode_ =
		new QLabel(tallyModeShortLabel(settings_.tallyMode), dock);
	dockLblTallyMode_->setProperty("class", "telemetryTag");
	dl->addWidget(dockLblTallyMode_);

	auto *lblUdp = new QLabel("UDP 47810", dock);
	lblUdp->setProperty("class", "telemetryTag");
	dl->addWidget(lblUdp);

	auto *btnAddCam = new QPushButton("+ Adicionar IP", dock);
	btnAddCam->setProperty("class", "btnPrimary");
	btnAddCam->setCursor(Qt::PointingHandCursor);
	btnAddCam->setToolTip(
		"Conectar manualmente a um celular digitando o IP (caso a rede bloqueie descoberta UDP).");
	connect(btnAddCam, &QPushButton::clicked, this,
		&MainWindow::addManualCameraDialog);
	dl->addWidget(btnAddCam);

	outer->addWidget(dock);
	return page;
}

QWidget *MainWindow::buildAudioNdiPage()
{
	auto *scroll = new QScrollArea(this);
	scroll->setWidgetResizable(true);
	auto *page = new QWidget(scroll);
	auto *layout = new QVBoxLayout(page);
	layout->setContentsMargins(24, 18, 24, 18);
	layout->setSpacing(14);

	// Card Master Audio
	auto *masterCard = new QFrame(page);
	masterCard->setProperty("class", "deckCard");
	auto *ml = new QVBoxLayout(masterCard);
	ml->setContentsMargins(20, 18, 20, 18);
	ml->setSpacing(12);

	auto *topRow = new QHBoxLayout();
	auto *lblTitle = new QLabel("Áudio Master (Saída NDI)", masterCard);
	lblTitle->setProperty("class", "sectionTitle");
	topRow->addWidget(lblTitle, 1);

	auto *tagFmt = new QLabel("48 kHz  •  Estéreo  •  Float Planar", masterCard);
	tagFmt->setProperty("class", "telemetryTag");
	topRow->addWidget(tagFmt);
	ml->addLayout(topRow);

	auto *gainRow = new QHBoxLayout();
	gainRow->setSpacing(14);

	const int initGain = static_cast<int>(std::lround(settings_.audioGainDb));
	lblGainValue_ = new QLabel(
		QString("Ganho: %1%2 dB")
			.arg(initGain >= 0 ? "+" : "")
			.arg(initGain),
		masterCard);
	lblGainValue_->setFixedWidth(116);
	lblGainValue_->setStyleSheet("font-weight: 700; font-size: 13.5px;");
	gainRow->addWidget(lblGainValue_);

	auto *sliderCol = new QVBoxLayout();
	sliderCol->setSpacing(4);
	sliderGain_ = new QSlider(Qt::Horizontal, masterCard);
	sliderGain_->setRange(-12, 30);
	sliderGain_->setValue(initGain);
	connect(sliderGain_, &QSlider::valueChanged, this,
		&MainWindow::applyGainChange);
	sliderCol->addWidget(sliderGain_);

	auto *scaleRow = new QHBoxLayout();
	scaleRow->setContentsMargins(0, 0, 0, 0);
	auto *lblMin = new QLabel("-12 dB", masterCard);
	auto *lblMid = new QLabel("0 dB", masterCard);
	auto *lblMax = new QLabel("+30 dB", masterCard);
	for (auto *l : {lblMin, lblMid, lblMax})
		l->setStyleSheet("color: #636A76; font-size: 11px;");
	scaleRow->addWidget(lblMin);
	scaleRow->addStretch(1);
	scaleRow->addWidget(lblMid);
	scaleRow->addStretch(2);
	scaleRow->addWidget(lblMax);
	sliderCol->addLayout(scaleRow);
	gainRow->addLayout(sliderCol, 1);

	masterVuMeter_ = new SegmentedVuMeter(masterCard);
	masterVuMeter_->setFixedSize(160, 26);
	gainRow->addWidget(masterVuMeter_);

	auto *btnResetGain = new QPushButton("0 dB", masterCard);
	btnResetGain->setProperty("class", "btnSecondary");
	btnResetGain->setCursor(Qt::PointingHandCursor);
	btnResetGain->setToolTip("Voltar o ganho mestre para 0 dB");
	connect(btnResetGain, &QPushButton::clicked, this, [this] {
		if (sliderGain_)
			sliderGain_->setValue(0);
	});
	gainRow->addWidget(btnResetGain);

	btnMuteAudio_ = new QPushButton(
		settings_.audioMuted ? "Mutado" : "Mudo", masterCard);
	btnMuteAudio_->setCheckable(true);
	btnMuteAudio_->setChecked(settings_.audioMuted);
	btnMuteAudio_->setCursor(Qt::PointingHandCursor);
	if (settings_.audioMuted) {
		btnMuteAudio_->setStyleSheet(
			"background-color: #E5352B; color: #FFFFFF; border-color: #E5352B;");
	}
	connect(btnMuteAudio_, &QPushButton::toggled, this,
		&MainWindow::applyMuteChange);
	gainRow->addWidget(btnMuteAudio_);
	ml->addLayout(gainRow);
	layout->addWidget(masterCard);

	// Grid 2 colunas: Canais por Camera (esq) + Saidas NDI Ativas (dir)
	auto *grid = new QHBoxLayout();
	grid->setSpacing(14);

	auto *chCard = new QFrame(page);
	chCard->setProperty("class", "glassCard");
	auto *chl = new QVBoxLayout(chCard);
	chl->setContentsMargins(18, 16, 18, 16);
	chl->setSpacing(10);
	auto *lblChTitle = new QLabel("Canais por Câmera", chCard);
	lblChTitle->setProperty("class", "sectionTitle");
	chl->addWidget(lblChTitle);
	audioChannelsLayout_ = new QVBoxLayout();
	audioChannelsLayout_->setSpacing(8);
	chl->addLayout(audioChannelsLayout_);
	chl->addStretch(1);
	grid->addWidget(chCard, 1);

	auto *ndiCard = new QFrame(page);
	ndiCard->setProperty("class", "glassCard");
	auto *ndl = new QVBoxLayout(ndiCard);
	ndl->setContentsMargins(18, 16, 18, 16);
	ndl->setSpacing(10);
	auto *lblNdiTitle = new QLabel("Saídas NDI Ativas", ndiCard);
	lblNdiTitle->setProperty("class", "sectionTitle");
	ndl->addWidget(lblNdiTitle);
	ndiOutputsLayout_ = new QVBoxLayout();
	ndiOutputsLayout_->setSpacing(8);
	ndl->addLayout(ndiOutputsLayout_);
	ndl->addStretch(1);
	grid->addWidget(ndiCard, 1);

	layout->addLayout(grid);

	// Card Saida SRT (MPEG-TS sem re-encode, paralela ao NDI)
	auto *srtCard = new QFrame(page);
	srtCard->setProperty("class", "glassCard");
	auto *srl = new QVBoxLayout(srtCard);
	srl->setContentsMargins(20, 18, 20, 18);
	srl->setSpacing(12);

	auto *srtTopRow = new QHBoxLayout();
	srtTopRow->setSpacing(12);
	auto *lblSrtTitle =
		new QLabel("Saída SRT (MPEG-TS sem re-encode)", srtCard);
	lblSrtTitle->setProperty("class", "sectionTitle");
	srtTopRow->addWidget(lblSrtTitle);

	lblSrtStatus_ = new QLabel("● DESLIGADA", srtCard);
	lblSrtStatus_->setProperty("class", "telemetryTag");
	srtTopRow->addWidget(lblSrtStatus_);
	srtTopRow->addStretch(1);

	auto *lblSrtToggle = new QLabel("Ativar SRT", srtCard);
	lblSrtToggle->setStyleSheet("font-weight: 700; color: #F2F4F7;");
	srtTopRow->addWidget(lblSrtToggle);
	swSrtEnabled_ = new ToggleSwitch(srtCard);
	swSrtEnabled_->setChecked(settings_.srtEnabled);
	connect(swSrtEnabled_, &ToggleSwitch::toggled, this,
		[this](bool) { applySrtSettings(); });
	srtTopRow->addWidget(swSrtEnabled_);
	srl->addLayout(srtTopRow);

	auto *srtCfgRow = new QHBoxLayout();
	srtCfgRow->setSpacing(10);

	comboSrtMode_ = new QComboBox(srtCard);
	comboSrtMode_->addItem("Listener (aguardar OBS / vMix / Corte)",
			       "listener");
	comboSrtMode_->addItem("Caller (enviar para servidor)", "caller");
	comboSrtMode_->setCurrentIndex(settings_.srtMode == "caller" ? 1 : 0);
	srtCfgRow->addWidget(comboSrtMode_, 2);

	editSrtHost_ = new QLineEdit(settings_.srtHost, srtCard);
	editSrtHost_->setPlaceholderText("IP/Host destino (Caller)");
	editSrtHost_->setEnabled(settings_.srtMode == "caller");
	srtCfgRow->addWidget(editSrtHost_, 2);

	connect(comboSrtMode_, &QComboBox::currentIndexChanged, this,
		[this](int idx) {
			if (editSrtHost_)
				editSrtHost_->setEnabled(idx == 1);
		});

	spinSrtPort_ = new QSpinBox(srtCard);
	spinSrtPort_->setRange(1024, 65535);
	spinSrtPort_->setValue(settings_.srtPort);
	spinSrtPort_->setPrefix("Porta: ");
	srtCfgRow->addWidget(spinSrtPort_);

	spinSrtLatency_ = new QSpinBox(srtCard);
	spinSrtLatency_->setRange(20, 2000);
	spinSrtLatency_->setSingleStep(10);
	spinSrtLatency_->setValue(settings_.srtLatencyMs);
	spinSrtLatency_->setSuffix(" ms");
	srtCfgRow->addWidget(spinSrtLatency_);

	auto *btnApplySrt = new QPushButton("Aplicar", srtCard);
	btnApplySrt->setProperty("class", "btnPrimary");
	btnApplySrt->setCursor(Qt::PointingHandCursor);
	connect(btnApplySrt, &QPushButton::clicked, this,
		&MainWindow::applySrtSettings);
	srtCfgRow->addWidget(btnApplySrt);
	srl->addLayout(srtCfgRow);

	auto *srtUrlRow = new QHBoxLayout();
	srtUrlRow->setSpacing(10);
	auto *lblUrl = new QLabel("URL SRT:", srtCard);
	lblUrl->setStyleSheet("color: #8A919E; font-weight: 700;");
	srtUrlRow->addWidget(lblUrl);

	srt::Config initSrtCfg;
	initSrtCfg.enabled = settings_.srtEnabled;
	initSrtCfg.mode = settings_.srtMode.toStdString();
	initSrtCfg.host = settings_.srtHost.toStdString();
	initSrtCfg.port = static_cast<std::uint16_t>(settings_.srtPort);
	initSrtCfg.latencyMs = settings_.srtLatencyMs;
	lastResolvedLanIp_ = resolveLocalLanIp({});
	lastSrtDisplayUrl_ = QString::fromStdString(srt::Output::buildUrl(
		initSrtCfg, true, lastResolvedLanIp_.toStdString()));
	editSrtUrl_ = new QLineEdit(lastSrtDisplayUrl_, srtCard);
	editSrtUrl_->setReadOnly(true);
	srtUrlRow->addWidget(editSrtUrl_, 1);

	btnCopySrt_ = new QPushButton("Copiar URL", srtCard);
	btnCopySrt_->setProperty("class", "btnSecondary");
	btnCopySrt_->setCursor(Qt::PointingHandCursor);
	connect(btnCopySrt_, &QPushButton::clicked, this, [this] {
		if (!editSrtUrl_)
			return;
		QApplication::clipboard()->setText(editSrtUrl_->text());
		if (btnCopySrt_) {
			btnCopySrt_->setText("Copiado!");
			QTimer::singleShot(1400, this, [this] {
				if (btnCopySrt_)
					btnCopySrt_->setText("Copiar URL");
			});
		}
	});
	srtUrlRow->addWidget(btnCopySrt_);
	srl->addLayout(srtUrlRow);

	auto *lblSrtHelp = new QLabel(
		"Cole esta URL como Fonte de Mídia no OBS ou Entrada Stream/SRT no vMix (já preenchida com o IP deste PC).",
		srtCard);
	lblSrtHelp->setWordWrap(true);
	lblSrtHelp->setStyleSheet("color: #8A919E; font-size: 11.5px;");
	srl->addWidget(lblSrtHelp);

	layout->addWidget(srtCard);
	layout->addStretch(1);

	scroll->setWidget(page);
	return scroll;
}

QWidget *MainWindow::buildVideoCallPage()
{
	auto *scroll = new QScrollArea(this);
	scroll->setWidgetResizable(true);
	auto *page = new QWidget(scroll);
	auto *layout = new QVBoxLayout(page);
	layout->setContentsMargins(24, 18, 24, 18);
	layout->setSpacing(14);

	// A) Cartao principal "Camera virtual"
	auto *mainCard = new QFrame(page);
	mainCard->setProperty("class", "deckCard");
	auto *ml = new QVBoxLayout(mainCard);
	ml->setContentsMargins(20, 18, 20, 18);
	ml->setSpacing(12);

	auto *topRow = new QHBoxLayout();
	topRow->setSpacing(12);
	auto *lblTitle = new QLabel(
		"Câmera virtual (aparece como webcam no Zoom / Teams / Meet)",
		mainCard);
	lblTitle->setProperty("class", "sectionTitle");
	topRow->addWidget(lblTitle);

	lblVcamStatus_ = new QLabel("● DESLIGADA", mainCard);
	lblVcamStatus_->setProperty("class", "telemetryTag");
	topRow->addWidget(lblVcamStatus_);
	topRow->addStretch(1);

	auto *lblSw = new QLabel("Ativar câmera virtual", mainCard);
	lblSw->setStyleSheet("font-weight: 700; color: #F2F4F7;");
	topRow->addWidget(lblSw);

	swVcamEnabled_ = new ToggleSwitch(mainCard);
	swVcamEnabled_->setChecked(settings_.vcamEnabled);
	connect(swVcamEnabled_, &ToggleSwitch::toggled, this,
		[this](bool enabled) {
			settings_.vcamEnabled = enabled;
			engine_.setVcamEnabled(enabled);
			persistSettings();
			updateVideoCallPage(engine_.snapshot());
		});
	topRow->addWidget(swVcamEnabled_);
	ml->addLayout(topRow);

	auto *lblConcept = new QLabel(
		"O Bridge disponibiliza a webcam virtual <b>\"CamStream Bridge Camera\"</b> (1280×720 · 30 fps). "
		"Funciona ao mesmo tempo que o NDI e <b>não precisa de switcher</b> para videochamadas. "
		"Nesta fase V1, use o <b>microfone do PC</b> no Zoom/Teams/Meet (sem microfone virtual).",
		mainCard);
	lblConcept->setWordWrap(true);
	lblConcept->setStyleSheet("color: #8A919E; font-size: 12.5px;");
	ml->addWidget(lblConcept);

#ifndef _WIN32
	auto *lblLinux = new QLabel(
		"No Linux, a câmera virtual usa o módulo <b>v4l2loopback</b>. "
		"Instale com <code>sudo apt install v4l2loopback-dkms</code> e carregue com "
		"<code>sudo modprobe v4l2loopback exclusive_caps=1 card_label=\"CamStream Bridge Camera\"</code>.",
		mainCard);
	lblLinux->setWordWrap(true);
	lblLinux->setStyleSheet(
		"background-color: #1F1608; border: 1px solid #E89611; border-radius: 2px; "
		"color: #E89611; padding: 10px 12px; font-size: 12px;");
	ml->addWidget(lblLinux);
#endif

	lblVcamNoVideoHint_ = new QLabel(
		"● Nenhum celular transmitindo agora. Você pode ligar a câmera virtual mesmo assim: "
		"a chamada exibirá o placeholder animado até o celular começar a transmitir.",
		mainCard);
	lblVcamNoVideoHint_->setWordWrap(true);
	lblVcamNoVideoHint_->setStyleSheet(
		"background-color: #1F1608; border: 1px solid #E89611; border-radius: 2px; "
		"color: #E89611; padding: 9px 12px; font-size: 12px;");
	ml->addWidget(lblVcamNoVideoHint_);

	auto *selRow = new QHBoxLayout();
	selRow->setSpacing(10);
	auto *lblSel = new QLabel("Qual celular usar:", mainCard);
	lblSel->setFixedWidth(140);
	selRow->addWidget(lblSel);

	comboVcamCamera_ = new QComboBox(mainCard);
	comboVcamCamera_->addItem("Automático (primeiro transmitindo)", "");
	connect(comboVcamCamera_, &QComboBox::currentIndexChanged, this,
		[this](int idx) {
			if (idx < 0 || !comboVcamCamera_)
				return;
			const QString id =
				comboVcamCamera_->itemData(idx).toString();
			settings_.vcamCameraId = id;
			engine_.setVcamCameraId(id.toStdString());
			persistSettings();
		});
	selRow->addWidget(comboVcamCamera_, 1);
	ml->addLayout(selRow);
	layout->addWidget(mainCard);

	// B) Cartao "Como conectar no seu programa"
	auto *guideCard = new QFrame(page);
	guideCard->setProperty("class", "glassCard");
	auto *gl = new QVBoxLayout(guideCard);
	gl->setContentsMargins(20, 18, 20, 18);
	gl->setSpacing(12);

	auto *lblGuideTitle =
		new QLabel("Como conectar no seu programa", guideCard);
	lblGuideTitle->setProperty("class", "sectionTitle");
	gl->addWidget(lblGuideTitle);

	auto *appRow = new QHBoxLayout();
	appRow->setSpacing(8);
	vcamAppGroup_ = new QButtonGroup(this);
	vcamAppGroup_->setExclusive(true);
	const QStringList apps = {"Zoom", "Teams", "Meet", "Outro"};
	for (int i = 0; i < apps.size(); ++i) {
		auto *pill = new QPushButton(apps[i], guideCard);
		pill->setProperty("class", "filterPill");
		pill->setCheckable(true);
		pill->setCursor(Qt::PointingHandCursor);
		if (i == 0)
			pill->setChecked(true);
		vcamAppGroup_->addButton(pill, i);
		appRow->addWidget(pill);
	}
	appRow->addStretch(1);
	connect(vcamAppGroup_, &QButtonGroup::idClicked, this,
		[this](int idx) {
			vcamAppIndex_ = idx;
			updateVideoCallGuideText();
		});
	gl->addLayout(appRow);

	lblVcamSteps_ = new QLabel(guideCard);
	lblVcamSteps_->setWordWrap(true);
	lblVcamSteps_->setStyleSheet(
		"background-color: #07080B; border: 1px solid #222630; border-radius: 2px; "
		"color: #F2F4F7; padding: 12px 14px; font-size: 12.5px; line-height: 1.55;");
	gl->addWidget(lblVcamSteps_);
	updateVideoCallGuideText();

	auto *lblLimits = new QLabel(
		"<b>Problemas comuns e limites desta versão (V1):</b><br/>"
		"• <b>Não apareceu na lista:</b> ligue a câmera virtual aqui e feche/reabra o programa de chamada.<br/>"
		"• <b>Windows bloqueou:</b> Configurações &gt; Privacidade &gt; Câmera &gt; permitir aplicativos da área de trabalho.<br/>"
		"• <b>Apps só Media Foundation</b> (Câmera do Windows e algumas versões novas do Teams) não enxergam DirectShow — use o <b>Teams Web</b> no navegador.<br/>"
		"• <b>Dependência do pacote NDI Tools:</b> a câmera virtual <i>CamStream Bridge Camera</i> é nativa do instalador do Bridge e funciona sozinha, <b>mas</b> o fluxo principal para switchers (Corte / vMix / SMIX) e o <i>NDI Webcam</i> alternativo exigem o <b>NDI Tools</b> gratuito instalado (<a style='color:#E89611;' href='https://ndi.video/tools/'>ndi.video/tools</a>).",
		guideCard);
	lblLimits->setWordWrap(true);
	lblLimits->setOpenExternalLinks(true);
	lblLimits->setStyleSheet("color: #8A919E; font-size: 12px; line-height: 1.5;");
	gl->addWidget(lblLimits);
	layout->addWidget(guideCard);

	// C) Resumo em uma linha no rodape da aba
	lblVcamSummary_ = new QLabel(
		"Câmera virtual desligada — 720p30 — microfone do PC", page);
	lblVcamSummary_->setProperty("class", "telemetryTag");
	layout->addWidget(lblVcamSummary_);

	layout->addStretch(1);
	scroll->setWidget(page);
	return scroll;
}

void MainWindow::updateVideoCallGuideText()
{
	if (!lblVcamSteps_)
		return;
	switch (vcamAppIndex_) {
	case 0: // Zoom
		lblVcamSteps_->setText(
			"<b>1.</b> Abra o <b>Zoom</b> &gt; Configurações &gt; Vídeo.<br/>"
			"<b>2.</b> Em Câmera, selecione <b>\"CamStream Bridge Camera\"</b>.<br/>"
			"<b>3.</b> Em Áudio &gt; Microfone, mantenha o <b>microfone do seu PC</b>.<br/>"
			"<b>4.</b> Se não aparecer, feche e reabra o Zoom.");
		break;
	case 1: // Teams
		lblVcamSteps_->setText(
			"<b>1.</b> Abra o <b>Microsoft Teams</b> &gt; Configurações &gt; Dispositivos.<br/>"
			"<b>2.</b> Em Câmera, selecione <b>\"CamStream Bridge Camera\"</b>.<br/>"
			"<b>3.</b> Em Microfone, mantenha o <b>microfone do seu PC</b>.<br/>"
			"<b>4.</b> No Teams novo (MSIX), se a câmera virtual não aparecer, abra o <b>Teams Web</b> no Chrome/Edge.");
		break;
	case 2: // Meet
		lblVcamSteps_->setText(
			"<b>1.</b> No <b>Google Meet</b> (Chrome ou Edge), clique na engrenagem da chamada.<br/>"
			"<b>2.</b> Em Vídeo, escolha <b>\"CamStream Bridge Camera\"</b>.<br/>"
			"<b>3.</b> Em Áudio, mantenha o <b>microfone do seu PC</b>.<br/>"
			"<b>4.</b> Permita o acesso à câmera quando o navegador pedir.");
		break;
	default: // Outro
		lblVcamSteps_->setText(
			"<b>1.</b> Abra qualquer programa que aceite webcam USB.<br/>"
			"<b>2.</b> Selecione <b>\"CamStream Bridge Camera\"</b> na lista de câmeras.<br/>"
			"<b>3.</b> Use o <b>microfone do PC</b> (sem microfone virtual nesta fase).");
		break;
	}
}

void MainWindow::updateVideoCallPage(const EngineSnapshot &snap)
{
	if (!lblVcamStatus_ || !comboVcamCamera_)
		return;

	QString sig;
	for (const auto &c : snap.cameras) {
		sig += QString::fromStdString(c.id) + "|" +
		       QString::fromStdString(c.name) + "|" +
		       (c.streaming ? "1" : "0") + ";";
	}
	if (sig != lastVcamListSig_) {
		lastVcamListSig_ = sig;
		QSignalBlocker b(comboVcamCamera_);
		const QString curId = settings_.vcamCameraId;
		comboVcamCamera_->clear();
		comboVcamCamera_->addItem("Automático (primeiro transmitindo)",
					  "");
		int targetIdx = 0;
		for (std::size_t i = 0; i < snap.cameras.size(); ++i) {
			const auto &c = snap.cameras[i];
			const QString label = QString::fromStdString(c.name) +
					      (c.streaming ? " (transmitindo)"
							   : " (em espera)");
			const QString qId = QString::fromStdString(c.id);
			comboVcamCamera_->addItem(label, qId);
			if (!curId.isEmpty() && curId == qId)
				targetIdx = static_cast<int>(i) + 1;
		}
		comboVcamCamera_->setCurrentIndex(targetIdx);
	}

	if (lblVcamNoVideoHint_)
		lblVcamNoVideoHint_->setVisible(!snap.hasActiveVideo);

	const auto &st = snap.vcamStatus;
	QString stateWord = "desligada";
	switch (st.state) {
	case vcam::State::Off:
		lblVcamStatus_->setText("● DESLIGADA");
		lblVcamStatus_->setStyleSheet("");
		stateWord = "desligada";
		break;
	case vcam::State::Ready:
		lblVcamStatus_->setText("● PRONTA");
		lblVcamStatus_->setStyleSheet(
			"color: #E89611; border-color: #E89611; background-color: #1F1608; font-weight: 700;");
		stateWord = "pronta";
		break;
	case vcam::State::InUse:
		lblVcamStatus_->setText(
			QString("● EM USO (%1)").arg(st.consumerCount));
		lblVcamStatus_->setStyleSheet(
			"color: #1DB954; border-color: #1DB954; background-color: #0A1910; font-weight: 700;");
		stateWord = "em uso";
		break;
	case vcam::State::Unavailable:
		lblVcamStatus_->setText("● INDISPONÍVEL");
		lblVcamStatus_->setStyleSheet("");
		stateWord = "indisponível";
		break;
	}

	if (lblVcamSummary_) {
		const QString camText = comboVcamCamera_->currentText().isEmpty()
						? "Automático"
						: comboVcamCamera_->currentText();
		lblVcamSummary_->setText(
			QString("Câmera virtual %1 — %2 — 720p30 — microfone do PC")
				.arg(stateWord, camText));
	}
}

QWidget *MainWindow::buildSettingsPage()
{
	auto *scroll = new QScrollArea(this);
	scroll->setWidgetResizable(true);
	auto *page = new QWidget(scroll);
	auto *layout = new QVBoxLayout(page);
	layout->setContentsMargins(24, 18, 24, 18);
	layout->setSpacing(14);

	// Card 1: Tally e Fonte NDI
	auto *ndiCard = new QFrame(page);
	ndiCard->setProperty("class", "deckCard");
	auto *nl = new QVBoxLayout(ndiCard);
	nl->setContentsMargins(20, 18, 20, 18);
	nl->setSpacing(12);

	auto *lblNdiHeader = new QLabel("Tally e Fonte NDI", ndiCard);
	lblNdiHeader->setProperty("class", "sectionTitle");
	nl->addWidget(lblNdiHeader);

	auto *tallyModeRow = new QHBoxLayout();
	auto *lblTallyMode = new QLabel("Modo de Tally:", ndiCard);
	lblTallyMode->setFixedWidth(140);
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
			if (dockLblTallyMode_)
				dockLblTallyMode_->setText(
					tallyModeShortLabel(mode));
			persistSettings();
		});
	tallyModeRow->addWidget(comboTallyMode_, 1);
	nl->addLayout(tallyModeRow);

	auto *ndiNameRow = new QHBoxLayout();
	auto *lblNdiName = new QLabel("Prefixo NDI padrão:", ndiCard);
	lblNdiName->setFixedWidth(140);
	ndiNameRow->addWidget(lblNdiName);

	editNdiName_ = new QLineEdit(settings_.ndiSourceName, ndiCard);
	editNdiName_->setToolTip(
		"Prefixo padrão para novas câmeras. Cada câmera pode ser renomeada individualmente na tela Câmeras.");
	ndiNameRow->addWidget(editNdiName_, 1);

	btnApplyNdiName_ = new QPushButton("Aplicar", ndiCard);
	btnApplyNdiName_->setProperty("class", "btnPrimary");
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

	auto *pinRow = new QHBoxLayout();
	auto *lblPin = new QLabel("PIN LAN (opcional):", ndiCard);
	lblPin->setFixedWidth(140);
	pinRow->addWidget(lblPin);

	editLanPin_ = new QLineEdit(settings_.lanPin, ndiCard);
	editLanPin_->setMaxLength(8);
	editLanPin_->setEchoMode(QLineEdit::Password);
	editLanPin_->setPlaceholderText(
		"Vazio = sem PIN (igual ao celular quando 'Exigir PIN' estiver ligado)");
	pinRow->addWidget(editLanPin_, 1);

	btnTogglePinVisibility_ = new QPushButton(ndiCard);
	btnTogglePinVisibility_->setProperty("class", "btnSecondary");
	btnTogglePinVisibility_->setCheckable(true);
	btnTogglePinVisibility_->setFixedSize(36, 30);
	btnTogglePinVisibility_->setIcon(makeEyeIcon(false, devicePixelRatioF()));
	btnTogglePinVisibility_->setIconSize(QSize(16, 16));
	btnTogglePinVisibility_->setToolTip("Mostrar PIN");
	btnTogglePinVisibility_->setCursor(Qt::PointingHandCursor);
	connect(btnTogglePinVisibility_, &QPushButton::toggled, this,
		[this](bool show) {
			if (editLanPin_) {
				editLanPin_->setEchoMode(
					show ? QLineEdit::Normal
					     : QLineEdit::Password);
			}
			if (btnTogglePinVisibility_) {
				btnTogglePinVisibility_->setIcon(
					makeEyeIcon(show, devicePixelRatioF()));
				btnTogglePinVisibility_->setToolTip(
					show ? "Ocultar PIN" : "Mostrar PIN");
			}
		});
	pinRow->addWidget(btnTogglePinVisibility_);

	auto *btnApplyPin = new QPushButton("Aplicar PIN", ndiCard);
	btnApplyPin->setProperty("class", "btnPrimary");
	btnApplyPin->setCursor(Qt::PointingHandCursor);
	connect(btnApplyPin, &QPushButton::clicked, this, [this] {
		const QString clean = editLanPin_->text().trimmed();
		settings_.lanPin = clean;
		engine_.setLanPin(clean.toStdString());
		persistSettings();
	});
	pinRow->addWidget(btnApplyPin);
	nl->addLayout(pinRow);
	layout->addWidget(ndiCard);

	// Card 2: Comportamento do Aplicativo (4 ToggleSwitches)
	auto *behCard = new QFrame(page);
	behCard->setProperty("class", "glassCard");
	auto *bl = new QVBoxLayout(behCard);
	bl->setContentsMargins(20, 18, 20, 18);
	bl->setSpacing(6);

	auto *lblBehHeader = new QLabel("Comportamento do Aplicativo", behCard);
	lblBehHeader->setProperty("class", "sectionTitle");
	bl->addWidget(lblBehHeader);

	bl->addWidget(makeToggleRow(
		"Minimizar para a bandeja ao fechar",
		"Mantém o Bridge rodando em segundo plano ao clicar no X da janela.",
		swMinimizeToTray_, settings_.minimizeToTray, behCard));
	connect(swMinimizeToTray_, &ToggleSwitch::toggled, this,
		[this](bool checked) {
			settings_.minimizeToTray = checked;
			persistSettings();
		});

	bl->addWidget(makeDivider(behCard));
	bl->addWidget(makeToggleRow(
		"Reconexão automática ao celular",
		"Reconecta sozinho se o Wi-Fi oscilar ou o app reiniciar a transmissão.",
		swAutoReconnect_, settings_.autoReconnect, behCard));
	connect(swAutoReconnect_, &ToggleSwitch::toggled, this,
		[this](bool checked) {
			settings_.autoReconnect = checked;
			engine_.setAutoReconnect(checked);
			persistSettings();
		});

	bl->addWidget(makeDivider(behCard));
	bl->addWidget(makeToggleRow(
		"Miniatura de preview ao vivo nos cartões",
		"Exibe preview leve 16:9 a 5 fps em cada câmera sem adicionar atraso ao NDI.",
		swPreviewThumb_, settings_.showPreviewThumbnails, behCard));
	connect(swPreviewThumb_, &ToggleSwitch::toggled, this,
		[this](bool checked) {
			settings_.showPreviewThumbnails = checked;
			engine_.setShowPreviewThumbnails(checked);
			persistSettings();
		});

	bl->addWidget(makeDivider(behCard));
#ifdef _WIN32
	const QString startTitle = "Iniciar com o Windows";
	const QString startDesc =
		"Abre o CamStream Bridge minimizado na bandeja ao ligar o PC.";
#else
	const QString startTitle = "Iniciar com o sistema";
	const QString startDesc =
		"Abre o CamStream Bridge minimizado na bandeja ao iniciar a sessão.";
#endif
	bl->addWidget(makeToggleRow(
		startTitle, startDesc, swStartWithSystem_,
		AppSettingsStore::isStartWithSystemEnabled(), behCard));
	connect(swStartWithSystem_, &ToggleSwitch::toggled, this,
		[this](bool checked) {
			if (!AppSettingsStore::setStartWithSystemEnabled(checked)) {
				QMessageBox::warning(
					this, "Inicialização automática",
					"Não foi possível alterar a opção de inicialização com o sistema.");
			}
		});

	layout->addWidget(behCard);

	// Card 3: Diagnostico e Armazenamento
	auto *diagCard = new QFrame(page);
	diagCard->setProperty("class", "glassCard");
	auto *dl = new QVBoxLayout(diagCard);
	dl->setContentsMargins(20, 18, 20, 18);
	dl->setSpacing(10);

	auto *lblDiagHeader =
		new QLabel("Diagnóstico e Armazenamento", diagCard);
	lblDiagHeader->setProperty("class", "sectionTitle");
	dl->addWidget(lblDiagHeader);

	auto *logsRow = new QHBoxLayout();
	auto *lblLogsDir = new QLabel("Pasta de logs:", diagCard);
	lblLogsDir->setFixedWidth(140);
	logsRow->addWidget(lblLogsDir);

	editLogsDir_ =
		new QLineEdit(QDir::toNativeSeparators(logsDir_), diagCard);
	editLogsDir_->setReadOnly(true);
	logsRow->addWidget(editLogsDir_, 1);

	auto *btnOpenLogs = new QPushButton("Abrir pasta", diagCard);
	btnOpenLogs->setProperty("class", "btnSecondary");
	btnOpenLogs->setCursor(Qt::PointingHandCursor);
	connect(btnOpenLogs, &QPushButton::clicked, this,
		&MainWindow::openLogsFolder);
	logsRow->addWidget(btnOpenLogs);
	dl->addLayout(logsRow);
	layout->addWidget(diagCard);

	layout->addStretch(1);
	scroll->setWidget(page);
	return scroll;
}

QWidget *MainWindow::buildLogsPage()
{
	auto *page = new QWidget(this);
	auto *layout = new QVBoxLayout(page);
	layout->setContentsMargins(24, 18, 24, 16);
	layout->setSpacing(12);

	// Barra de filtros + busca + acoes
	auto *topBar = new QHBoxLayout();
	topBar->setSpacing(8);

	logFilterGroup_ = new QButtonGroup(this);
	logFilterGroup_->setExclusive(true);
	const QStringList filters = {"Todos", "Conexão", "Tally",
				     "Controle Remoto", "Alertas"};
	for (int i = 0; i < filters.size(); ++i) {
		auto *pill = new QPushButton(filters[i], page);
		pill->setProperty("class", "filterPill");
		pill->setCheckable(true);
		pill->setCursor(Qt::PointingHandCursor);
		if (i == 0)
			pill->setChecked(true);
		logFilterGroup_->addButton(pill, i);
		topBar->addWidget(pill);
	}
	connect(logFilterGroup_, &QButtonGroup::idClicked, this,
		[this](int idx) {
			logFilterIndex_ = idx;
			updateLogsView(EngineSnapshot{}, true);
		});

	topBar->addStretch(1);

	editLogSearch_ = new QLineEdit(page);
	editLogSearch_->setPlaceholderText("Filtrar logs...");
	editLogSearch_->setFixedWidth(210);
	connect(editLogSearch_, &QLineEdit::textChanged, this, [this] {
		updateLogsView(EngineSnapshot{}, true);
	});
	topBar->addWidget(editLogSearch_);

	auto *btnCopy = new QPushButton("Copiar", page);
	btnCopy->setProperty("class", "btnSecondary");
	btnCopy->setCursor(Qt::PointingHandCursor);
	connect(btnCopy, &QPushButton::clicked, this, [this] {
		if (logViewer_)
			QApplication::clipboard()->setText(
				logViewer_->toPlainText());
	});
	topBar->addWidget(btnCopy);

	auto *btnClear = new QPushButton("Limpar", page);
	btnClear->setProperty("class", "btnSecondary");
	btnClear->setCursor(Qt::PointingHandCursor);
	connect(btnClear, &QPushButton::clicked, this, [this] {
		clearedLogOffset_ = cachedLogs_.size();
		if (logViewer_)
			logViewer_->clear();
	});
	topBar->addWidget(btnClear);

	layout->addLayout(topBar);

	// Console de logs
	logViewer_ = new QPlainTextEdit(page);
	logViewer_->setObjectName("logConsole");
	logViewer_->setReadOnly(true);
	layout->addWidget(logViewer_, 1);

	// Rodape da tela de logs
	auto *bottomBar = new QHBoxLayout();
	bottomBar->setSpacing(10);
	auto *lblDir = new QLabel(
		"Pasta de logs: " + QDir::toNativeSeparators(logsDir_), page);
	lblDir->setObjectName("MutedLabel");
	bottomBar->addWidget(lblDir, 1);

	auto *btnOpen = new QPushButton("Abrir pasta", page);
	btnOpen->setProperty("class", "btnSecondary");
	btnOpen->setCursor(Qt::PointingHandCursor);
	connect(btnOpen, &QPushButton::clicked, this,
		&MainWindow::openLogsFolder);
	bottomBar->addWidget(btnOpen);

	auto *btnExport = new QPushButton("Exportar diagnóstico (.zip)", page);
	btnExport->setProperty("class", "btnPrimary");
	btnExport->setCursor(Qt::PointingHandCursor);
	connect(btnExport, &QPushButton::clicked, this,
		&MainWindow::exportDiagnostics);
	bottomBar->addWidget(btnExport);

	layout->addLayout(bottomBar);
	return page;
}

QWidget *MainWindow::buildGuidePage()
{
	auto *scroll = new QScrollArea(this);
	scroll->setWidgetResizable(true);
	auto *page = new QWidget(scroll);
	auto *layout = new QVBoxLayout(page);
	layout->setContentsMargins(24, 18, 24, 18);
	layout->setSpacing(14);

	// Card superior: 3 passos horizontais
	auto *stepsCard = new QFrame(page);
	stepsCard->setProperty("class", "deckCard");
	auto *sl = new QVBoxLayout(stepsCard);
	sl->setContentsMargins(20, 18, 20, 18);
	sl->setSpacing(14);

	auto *guideTopRow = new QHBoxLayout();
	auto *lblStepsTitle =
		new QLabel("Como conectar em 3 passos (1 ou mais câmeras)",
			   stepsCard);
	lblStepsTitle->setProperty("class", "sectionTitle");
	guideTopRow->addWidget(lblStepsTitle, 1);

	auto *btnFullManual =
		new QPushButton("Abrir manual completo (HTML)", stepsCard);
	btnFullManual->setProperty("class", "btnPrimary");
	btnFullManual->setCursor(Qt::PointingHandCursor);
	connect(btnFullManual, &QPushButton::clicked, this, [this] {
		const QString appDir = QCoreApplication::applicationDirPath();
		const QStringList candidates = {
			QDir(appDir).filePath("manual_camstream_bridge.html"),
			QDir(appDir).filePath(
				"docs/manual_camstream_bridge.html"),
			QDir(appDir).filePath(
				"../docs/manual_camstream_bridge.html"),
		};
		for (const QString &p : candidates) {
			if (QFileInfo::exists(p)) {
				QDesktopServices::openUrl(
					QUrl::fromLocalFile(p));
				return;
			}
		}
		QMessageBox::information(
			this, "Manual completo",
			"O arquivo manual_camstream_bridge.html não foi encontrado na pasta do programa.");
	});
	guideTopRow->addWidget(btnFullManual);
	sl->addLayout(guideTopRow);

	auto *stepsRow = new QHBoxLayout();
	stepsRow->setSpacing(14);

	struct StepInfo {
		const char *num;
		const char *title;
		const char *desc;
	};
	const StepInfo steps[3] = {
		{"01", "Mesma rede Wi-Fi ou USB",
		 "Conecte o(s) celular(es) na mesma rede Wi-Fi 5 GHz deste PC (ou via cabo USB com depuração ativa)."},
		{"02", "Transmitir no modo Link",
		 "Abra o CamStream Pro no celular, selecione o protocolo Link e toque em Transmitir. O cartão aparece aqui na hora."},
		{"03", "Adicionar fonte NDI",
		 "No Corte, vMix, SMIX ou OBS, adicione a fonte NDI \"CamStream Bridge\" (e \"CamStream - Nome\" para câmeras extras)."},
	};

	for (const auto &st : steps) {
		auto *box = new QFrame(stepsCard);
		box->setStyleSheet(
			"QFrame { background-color: #07080B; "
			"border: 1px solid #222630; border-radius: 2px; }");
		auto *bl = new QVBoxLayout(box);
		bl->setContentsMargins(14, 14, 14, 14);
		bl->setSpacing(8);

		auto *badge = new QLabel(st.num, box);
		badge->setFixedSize(28, 24);
		badge->setAlignment(Qt::AlignCenter);
		badge->setStyleSheet(
			"background-color: #1F1608; color: #E89611; "
			"border: 1px solid #E89611; border-radius: 2px; "
			"font-family: \"IBM Plex Mono\", Consolas, monospace; "
			"font-weight: 700; font-size: 11px;");
		bl->addWidget(badge);

		auto *t = new QLabel(st.title, box);
		t->setStyleSheet(
			"border: none; background: transparent; font-weight: 700; font-size: 13px; color: #F2F4F7;");
		bl->addWidget(t);

		auto *d = new QLabel(st.desc, box);
		d->setWordWrap(true);
		d->setStyleSheet(
			"border: none; background: transparent; font-size: 12px; color: #8A919E; line-height: 1.45;");
		bl->addWidget(d);
		bl->addStretch(1);
		stepsRow->addWidget(box, 1);
	}
	sl->addLayout(stepsRow);
	layout->addWidget(stepsCard);

	// Grid 2 colunas inferior
	auto *grid = new QHBoxLayout();
	grid->setSpacing(14);

	// Esquerda: Cores, Tally e Switchers / Videochamada
	auto *leftCard = new QFrame(page);
	leftCard->setProperty("class", "glassCard");
	auto *ll = new QVBoxLayout(leftCard);
	ll->setContentsMargins(20, 18, 20, 18);
	ll->setSpacing(10);

	auto *lblLeftTitle =
		new QLabel("Cores, Tally e Compatibilidade", leftCard);
	lblLeftTitle->setProperty("class", "sectionTitle");
	ll->addWidget(lblLeftTitle);

	auto *lblLeftBody = new QLabel(
		"• <b style='color:#E5352B;'>● NO AR (PGM):</b> câmera transmitindo vídeo e sendo recebida no Program do switcher.<br/>"
		"• <b style='color:#1DB954;'>● PREVIEW (PVW):</b> câmera selecionada em Preview no switcher.<br/>"
		"• <b style='color:#F2F4F7;'>● VÍDEO PRONTO:</b> celular enviando vídeo; falta abrir a fonte NDI no switcher.<br/>"
		"• <b style='color:#E89611;'>● AGUARDANDO:</b> Bridge pronto (placeholder no ar), nenhuma transmissão ativa.<br/>"
		"• <b style='color:#E5352B;'>● SEM SINAL:</b> queda durante transmissão ativa — placeholder vermelho no ar.<br/>"
		"• <b>Aba Áudio &amp; Saídas:</b> \"Transmitindo\" (canais e SRT) usa branco silkscreen para não confundir com Preview (verde).<br/>"
		"• <b>Medidores VU (exceção oficial):</b> barras de nível de áudio permanecem verdes na faixa segura, âmbar perto do topo e vermelhas em pico/clip.<br/><br/>"
		"• <b>Corte / vMix / SMIX:</b> recebem vídeo + áudio via NDI com <b>Tally automático por câmera</b> (porta 8088).<br/>"
		"• <b>OBS Studio:</b> para usar só o OBS, prefira o plugin <b>CamStream Link</b> (~150 ms) e desligue a câmera no Bridge.<br/>"
		"• <b>Zoom / Teams / Meet / Discord:</b> use o <b>NDI Webcam</b> (do pacote NDI Tools) e selecione a fonte do Bridge.",
		leftCard);
	lblLeftBody->setWordWrap(true);
	lblLeftBody->setStyleSheet(
		"color: #8A919E; font-size: 12.5px; line-height: 1.55;");
	ll->addWidget(lblLeftBody);
	ll->addStretch(1);
	grid->addWidget(leftCard, 1);

	// Direita: Alertas de saude + Problemas comuns
	auto *rightCard = new QFrame(page);
	rightCard->setProperty("class", "glassCard");
	auto *rl = new QVBoxLayout(rightCard);
	rl->setContentsMargins(20, 18, 20, 18);
	rl->setSpacing(10);

	auto *lblRightTitle =
		new QLabel("Saúde do Celular e Solução de Problemas", rightCard);
	lblRightTitle->setProperty("class", "sectionTitle");
	rl->addWidget(lblRightTitle);

	auto *lblHealth = new QLabel(
		"• <b style='color:#E89611;'>Alerta Âmbar:</b> bateria abaixo de 25% ou temperatura ≥ 42 °C.<br/>"
		"• <b style='color:#E5352B;'>Alerta Vermelho + notificação:</b> bateria abaixo de 12% ou temperatura ≥ 45 °C.<br/><br/>"
		"• <b>Celular não conecta / disputa com o OBS:</b> o servidor Link do celular aceita 1 cliente por vez. Feche a fonte Link no OBS ou clique em <b>Desligar</b> no cartão.<br/>"
		"• <b>Aviso \"NDI Runtime not installed\" no Corte:</b> se o NDI Tools já está instalado, feche e reabra o Corte.<br/>"
		"• <b>Áudio baixo:</b> ajuste o ganho (-12 a +30 dB) no rodapé ou na aba <b>Áudio &amp; Saídas</b>.<br/>"
		"• <b>Suporte técnico:</b> clique em <b>Exportar diagnóstico</b> na barra lateral para gerar o arquivo <b>.zip</b>.",
		rightCard);
	lblHealth->setWordWrap(true);
	lblHealth->setStyleSheet(
		"color: #8A919E; font-size: 12.5px; line-height: 1.55;");
	rl->addWidget(lblHealth);
	rl->addStretch(1);
	grid->addWidget(rightCard, 1);

	layout->addLayout(grid);

	layout->addStretch(1);

	scroll->setWidget(page);
	return scroll;
}

void MainWindow::applyGainChange(int db)
{
	settings_.audioGainDb = static_cast<float>(db);
	engine_.setAudioGainDb(settings_.audioGainDb);

	if (dockSliderGain_ && dockSliderGain_->value() != db) {
		QSignalBlocker b(dockSliderGain_);
		dockSliderGain_->setValue(db);
	}
	if (sliderGain_ && sliderGain_->value() != db) {
		QSignalBlocker b(sliderGain_);
		sliderGain_->setValue(db);
	}
	const QString sign = db >= 0 ? "+" : "";
	if (dockLblGain_)
		dockLblGain_->setText(
			QString("Ganho %1%2 dB").arg(sign).arg(db));
	if (lblGainValue_)
		lblGainValue_->setText(
			QString("Ganho: %1%2 dB").arg(sign).arg(db));
	persistSettings();
}

void MainWindow::applyMuteChange(bool muted)
{
	settings_.audioMuted = muted;
	engine_.setAudioMuted(muted);

	const QString style =
		muted ? "background-color: #E5352B; color: #FFFFFF; border-color: #E5352B;"
		      : "";
	if (dockBtnMute_) {
		QSignalBlocker b(dockBtnMute_);
		dockBtnMute_->setChecked(muted);
		dockBtnMute_->setText(muted ? "Mutado" : "Mudo");
		dockBtnMute_->setStyleSheet(style);
	}
	if (btnMuteAudio_) {
		QSignalBlocker b(btnMuteAudio_);
		btnMuteAudio_->setChecked(muted);
		btnMuteAudio_->setText(muted ? "Mutado" : "Mudo");
		btnMuteAudio_->setStyleSheet(style);
	}
	persistSettings();
}

void MainWindow::applySrtSettings()
{
	if (!swSrtEnabled_ || !comboSrtMode_ || !editSrtHost_ ||
	    !spinSrtPort_ || !spinSrtLatency_)
		return;
	settings_.srtEnabled = swSrtEnabled_->isChecked();
	settings_.srtMode = comboSrtMode_->currentData().toString();
	settings_.srtHost = editSrtHost_->text().trimmed().isEmpty()
				    ? QString("127.0.0.1")
				    : editSrtHost_->text().trimmed();
	settings_.srtPort = spinSrtPort_->value();
	settings_.srtLatencyMs = spinSrtLatency_->value();

	srt::Config cfg;
	cfg.enabled = settings_.srtEnabled;
	cfg.mode = settings_.srtMode.toStdString();
	cfg.host = settings_.srtHost.toStdString();
	cfg.port = static_cast<std::uint16_t>(settings_.srtPort);
	cfg.latencyMs = settings_.srtLatencyMs;

	updateSrtUrlDisplay(engine_.snapshot().cameras);
	engine_.setSrtConfig(cfg);
	persistSettings();
}

void MainWindow::updateSrtUrlDisplay(
	const std::vector<CameraSnapshot> &cameras)
{
	if (!editSrtUrl_)
		return;
	const QString lanIp = resolveLocalLanIp(cameras);
	lastResolvedLanIp_ = lanIp;

	srt::Config cfg;
	cfg.enabled = settings_.srtEnabled;
	cfg.mode = settings_.srtMode.toStdString();
	cfg.host = settings_.srtHost.toStdString();
	cfg.port = static_cast<std::uint16_t>(settings_.srtPort);
	cfg.latencyMs = settings_.srtLatencyMs;

	const QString url = QString::fromStdString(
		srt::Output::buildUrl(cfg, true, lanIp.toStdString()));
	if (url != lastSrtDisplayUrl_) {
		lastSrtDisplayUrl_ = url;
		editSrtUrl_->setText(url);
	}
}

void MainWindow::addManualCameraDialog()
{
	bool ok = false;
	const QString ip = QInputDialog::getText(
		this, "Adicionar câmera por IP",
		"Digite o endereço IP do celular na rede local (ex.: 192.168.1.20):",
		QLineEdit::Normal, "", &ok);
	if (!ok)
		return;
	const QString clean = ip.trimmed();
	if (clean.isEmpty())
		return;
	engine_.addManualDevice(clean.toStdString(),
				camstream::protocol::kLinkPort);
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
	updateAudioNdiLists(snap);
	updateVideoCallPage(snap);
	updateSrtUrlDisplay(snap.cameras);
	updateLogsView(snap, false);
	updateTrayState(snap);
	checkCriticalNotifications(snap);

	// Medidores VU master (Dock + Audio & NDI)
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
	const bool muted = snap.audioMuted || !anyUnmuted;
	if (dockVuMeter_)
		dockVuMeter_->setLevelDb(peakDb, muted);
	if (masterVuMeter_)
		masterVuMeter_->setLevelDb(peakDb, muted);

	// Atualiza VU meters individuais na tela Audio & NDI a 5 Hz
	for (const auto &c : snap.cameras) {
		auto it = audioChannelRows_.find(c.id);
		if (it == audioChannelRows_.end())
			continue;
		const bool camMuted = snap.audioMuted || c.audioMuted || !c.enabled;
		if (it->second.vu)
			it->second.vu->setLevelDb(c.audioDb, camMuted);
		if (it->second.lblDb) {
			if (camMuted) {
				it->second.lblDb->setText("MUDO");
			} else if (c.streaming) {
				it->second.lblDb->setText(
					QString("%1 dB").arg(
						static_cast<int>(
							std::lround(c.audioDb))));
			} else {
				it->second.lblDb->setText("— dB");
			}
		}
	}

	// Atualiza status da saida SRT
	if (lblSrtStatus_) {
		const auto &st = snap.srtStatus;
		switch (st.state) {
		case srt::State::Disabled:
			lblSrtStatus_->setText("● DESLIGADA");
			lblSrtStatus_->setStyleSheet("");
			break;
		case srt::State::Listening:
			lblSrtStatus_->setText("● AGUARDANDO RECEPTOR");
			lblSrtStatus_->setStyleSheet(
				"color: #E89611; border-color: #E89611; background-color: #1F1608;");
			break;
		case srt::State::Connecting:
			lblSrtStatus_->setText("● CONECTANDO...");
			lblSrtStatus_->setStyleSheet(
				"color: #E89611; border-color: #E89611; background-color: #1F1608;");
			break;
		case srt::State::Streaming:
			lblSrtStatus_->setText(
				QString("● TRANSMITINDO (%1 pcts)")
					.arg(st.videoPackets));
			lblSrtStatus_->setStyleSheet(
				"color: #F2F4F7; border-color: #E89611; background-color: #161921; font-weight: 700;");
			break;
		case srt::State::Error:
			lblSrtStatus_->setText("● ERRO SRT");
			lblSrtStatus_->setToolTip(
				QString::fromStdString(st.lastError));
			lblSrtStatus_->setStyleSheet(
				"color: #E5352B; border-color: #E5352B; background-color: #1A0C0C;");
			break;
		}
	}
}

void MainWindow::updateOverallStatusBadge(const EngineSnapshot &snap)
{
	const QString camSuffix =
		snap.activeCameraCount > 1
			? QString("  •  %1 CÂM").arg(snap.activeCameraCount)
			: QString();

	bool anyPgmStreaming = false;
	bool anyPvwStreaming = false;
	for (const auto &c : snap.cameras) {
		if (!c.enabled || !c.streaming)
			continue;
		if (c.tallyState == camstream::protocol::TallyState::Program)
			anyPgmStreaming = true;
		else if (c.tallyState ==
			 camstream::protocol::TallyState::Preview)
			anyPvwStreaming = true;
	}

	QString statusProp = "aguardando";
	if (anyPgmStreaming) {
		lblGlobalStatus_->setText("● NO AR" + camSuffix);
		lblGlobalStatus_->setToolTip(
			"Câmera transmitindo e no Program (PGM) do switcher.");
		statusProp = "no-ar";
	} else if (anyPvwStreaming) {
		lblGlobalStatus_->setText("● PREVIEW" + camSuffix);
		lblGlobalStatus_->setToolTip(
			"Câmera selecionada em Preview (PVW) no switcher.");
		statusProp = "preview";
	} else {
		switch (snap.overallStatus) {
		case OverallStatus::OnAir:
			lblGlobalStatus_->setText("● NO AR" + camSuffix);
			lblGlobalStatus_->setToolTip(
				"Câmera transmitindo e sendo recebida pelo switcher.");
			statusProp = "no-ar";
			break;
		case OverallStatus::NoSignal:
			lblGlobalStatus_->setText("● SEM SINAL" + camSuffix);
			lblGlobalStatus_->setToolTip(
				"Queda durante transmissão ativa — placeholder vermelho no ar.");
			statusProp = "sem-sinal";
			break;
		case OverallStatus::Waiting:
		default:
			if (snap.hasActiveVideo && snap.ndiAvailable) {
				lblGlobalStatus_->setText("● VÍDEO PRONTO" +
							  camSuffix);
				lblGlobalStatus_->setToolTip(
					"Celular transmitindo vídeo para o Bridge. Falta abrir a fonte NDI no switcher.");
				statusProp = "video-pronto";
			} else {
				lblGlobalStatus_->setText(
					(snap.ndiAvailable
						 ? QString("● AGUARDANDO")
						 : QString("● NDI AUSENTE")) +
					camSuffix);
				lblGlobalStatus_->setToolTip(
					snap.ndiAvailable
						? "Bridge pronto, placeholder no ar — aguardando transmissão do celular."
						: "NDI Runtime não encontrado no Windows.");
				statusProp = snap.ndiAvailable ? "aguardando"
							       : "sem-sinal";
			}
			break;
		}
	}
	if (statusProp != lastStatusProp_) {
		lastStatusProp_ = statusProp;
		setDynamicProperty(lblGlobalStatus_, "status", statusProp);
	}
}

void MainWindow::updateCameraCards(const EngineSnapshot &snap)
{
	if (ndiMissingBanner_)
		ndiMissingBanner_->setVisible(!snap.ndiAvailable);
	emptyStateCard_->setVisible(snap.cameras.empty());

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
		connect(card, &CameraCard::remoteCommandRequested, this,
			[this](const QString &id, const QString &jsonCmd) {
				engine_.sendCameraConfigCommand(
					id.toStdString(),
					jsonCmd.toStdString());
			});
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
		cameraCards_[i]->updateFromSnapshot(
			cam, snap.tallyMode, settings_.showPreviewThumbnails);
	}
	if (settingsChanged)
		persistSettings();
}

void MainWindow::updateAudioNdiLists(const EngineSnapshot &snap)
{
	if (!audioChannelsLayout_ || !ndiOutputsLayout_)
		return;

	QString sig;
	for (const auto &c : snap.cameras) {
		sig += QString::fromStdString(c.id) + "|" +
		       QString::fromStdString(c.name) + "|" +
		       QString::fromStdString(c.ndiSourceName) + "|" +
		       QString::number(c.ndiConnections) + "|" +
		       QString::number(static_cast<int>(c.tallyState)) + "|" +
		       (c.audioMuted ? "1" : "0") + "|" +
		       (c.streaming ? "1" : "0") + ";";
	}
	if (sig == lastAudioListSig_)
		return;
	lastAudioListSig_ = sig;

	auto clearLayout = [](QVBoxLayout *l) {
		while (QLayoutItem *item = l->takeAt(0)) {
			if (auto *w = item->widget())
				w->deleteLater();
			delete item;
		}
	};
	clearLayout(audioChannelsLayout_);
	clearLayout(ndiOutputsLayout_);
	audioChannelRows_.clear();

	if (snap.cameras.empty()) {
		auto *l1 = new QLabel("Nenhuma câmera conectada no momento.");
		l1->setObjectName("MutedLabel");
		audioChannelsLayout_->addWidget(l1);

		auto *l2 = new QLabel("Nenhuma fonte NDI publicada ainda.");
		l2->setObjectName("MutedLabel");
		ndiOutputsLayout_->addWidget(l2);
		return;
	}

	for (const auto &c : snap.cameras) {
		const QString camName = QString::fromStdString(c.name);
		const QString camId = QString::fromStdString(c.id);
		const QString qNdiSrc = QString::fromStdString(c.ndiSourceName);
		const QString fullNdi =
			snap.computerName.empty()
				? qNdiSrc
				: QString("%1 (%2)").arg(
					  QString::fromStdString(
						  snap.computerName),
					  qNdiSrc);

		// Linha em Canais por Camera (com VU ao vivo + dB + Mudo)
		auto *rowA = new QFrame();
		rowA->setStyleSheet(
			"QFrame { background-color: #07080B; "
			"border: 1px solid #222630; border-radius: 2px; }");
		auto *al = new QHBoxLayout(rowA);
		al->setContentsMargins(12, 8, 12, 8);
		al->setSpacing(10);
		auto *lblA = new QLabel(
			QString("<b>%1</b><br/><span style='color:%2; font-size:11px;'>%3</span>")
				.arg(camName,
				     c.streaming ? "#F2F4F7" : "#8A919E",
				     c.streaming ? "● Transmitindo"
						 : "○ Em espera"),
			rowA);
		lblA->setStyleSheet("border: none; background: transparent;");
		al->addWidget(lblA, 1);

		auto *vu = new SegmentedVuMeter(rowA);
		vu->setFixedSize(96, 20);
		al->addWidget(vu);

		auto *lblDb = new QLabel("— dB", rowA);
		lblDb->setFixedWidth(48);
		lblDb->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
		lblDb->setStyleSheet(
			"border: none; background: transparent; color: #8A919E; font-size: 11.5px; font-weight: 700;");
		al->addWidget(lblDb);
		audioChannelRows_[c.id] = AudioChannelRow{vu, lblDb};

		auto *btnM = new QPushButton(c.audioMuted ? "Mutado" : "Mudo",
					     rowA);
		btnM->setCheckable(true);
		btnM->setChecked(c.audioMuted);
		btnM->setCursor(Qt::PointingHandCursor);
		if (c.audioMuted) {
			btnM->setStyleSheet(
				"background-color: #E5352B; color: #FFFFFF; border-color: #E5352B;");
		}
		connect(btnM, &QPushButton::toggled, this,
			[this, camId](bool m) {
				settings_.cameraMuted.insert(camId, m);
				engine_.setCameraAudioMuted(
					camId.toStdString(), m);
				persistSettings();
			});
		al->addWidget(btnM);
		audioChannelsLayout_->addWidget(rowA);

		// Linha em Saidas NDI Ativas (com status ao vivo + conexoes + Copiar)
		auto *rowN = new QFrame();
		rowN->setStyleSheet(
			"QFrame { background-color: #07080B; "
			"border: 1px solid #222630; border-radius: 2px; }");
		auto *nl = new QHBoxLayout(rowN);
		nl->setContentsMargins(12, 8, 12, 8);
		nl->setSpacing(10);
		const QString connText =
			c.ndiConnections == 0
				? "nenhum programa recebendo"
				: (c.ndiConnections == 1
					   ? "1 programa recebendo"
					   : QString("%1 programas recebendo")
						     .arg(c.ndiConnections));
		QString stateColor = "#E89611";
		QString stateText = "● AGUARDANDO";
		if (c.streaming) {
			if (c.tallyState ==
			    camstream::protocol::TallyState::Program) {
				stateColor = "#E5352B";
				stateText = "● NO AR (PGM)";
			} else if (c.tallyState ==
				   camstream::protocol::TallyState::Preview) {
				stateColor = "#1DB954";
				stateText = "● PREVIEW (PVW)";
			} else if (c.ndiConnections > 0) {
				stateColor = "#E5352B";
				stateText = "● NO AR";
			} else {
				stateColor = "#F2F4F7";
				stateText = "● VÍDEO PRONTO";
			}
		}
		auto *lblN = new QLabel(
			QString("<b>%1</b><br/><span style='color:%2; font-size:11px; font-weight:700;'>%3</span>"
				"  <span style='color:#8A919E; font-size:11.5px;'>• %4</span>")
				.arg(fullNdi, stateColor, stateText, connText),
			rowN);
		lblN->setStyleSheet("border: none; background: transparent;");
		nl->addWidget(lblN, 1);

		auto *btnCopy = new QPushButton("Copiar", rowN);
		btnCopy->setProperty("class", "btnSecondary");
		btnCopy->setCursor(Qt::PointingHandCursor);
		connect(btnCopy, &QPushButton::clicked, this, [fullNdi] {
			QApplication::clipboard()->setText(fullNdi);
		});
		nl->addWidget(btnCopy);
		ndiOutputsLayout_->addWidget(rowN);
	}
}

void MainWindow::updateLogsView(const EngineSnapshot &snap, bool forceRefresh)
{
	if (!logViewer_)
		return;
	if (!forceRefresh) {
		if (snap.recentLogs.size() == lastLogCount_)
			return;
		lastLogCount_ = snap.recentLogs.size();
		cachedLogs_ = snap.recentLogs;
		if (clearedLogOffset_ > cachedLogs_.size())
			clearedLogOffset_ = 0;
	}

	const QString query =
		editLogSearch_ ? editLogSearch_->text().trimmed().toLower()
			       : QString();
	QString text;
	text.reserve(static_cast<int>(cachedLogs_.size() * 64));
	for (std::size_t i = clearedLogOffset_; i < cachedLogs_.size(); ++i) {
		const QString line = QString::fromStdString(cachedLogs_[i]);
		if (!matchesLogCategory(line, logFilterIndex_))
			continue;
		if (!query.isEmpty() && !line.toLower().contains(query))
			continue;
		text += line;
		text += '\n';
	}
	logViewer_->setPlainText(text);
	logViewer_->moveCursor(QTextCursor::End);
}

void MainWindow::updateTrayState(const EngineSnapshot &snap)
{
	if (!trayIcon_)
		return;
	bool anyPgmStreaming = false;
	bool anyPvwStreaming = false;
	for (const auto &c : snap.cameras) {
		if (!c.enabled || !c.streaming)
			continue;
		if (c.tallyState == camstream::protocol::TallyState::Program)
			anyPgmStreaming = true;
		else if (c.tallyState ==
			 camstream::protocol::TallyState::Preview)
			anyPvwStreaming = true;
	}

	TrayIndicator ind = TrayIndicator::Gray;
	QString tip = "CamStream Bridge — Aguardando celular";
	if (anyPgmStreaming) {
		ind = TrayIndicator::Red;
		tip = snap.activeCameraCount > 1
			      ? QString("CamStream Bridge — NO AR (%1 câmeras)")
					.arg(snap.activeCameraCount)
			      : QString("CamStream Bridge — NO AR (PGM)");
	} else if (anyPvwStreaming) {
		ind = TrayIndicator::Green;
		tip = "CamStream Bridge — PREVIEW (PVW)";
	} else if (snap.overallStatus == OverallStatus::OnAir) {
		ind = TrayIndicator::Red;
		tip = snap.activeCameraCount > 1
			      ? QString("CamStream Bridge — NO AR (%1 câmeras)")
					.arg(snap.activeCameraCount)
			      : QString("CamStream Bridge — NO AR");
	} else if (snap.overallStatus == OverallStatus::NoSignal) {
		ind = TrayIndicator::Red;
		tip = "CamStream Bridge — SEM SINAL (placeholder no ar)";
	} else if (snap.hasActiveVideo && snap.ndiAvailable) {
		ind = TrayIndicator::White;
		tip = "CamStream Bridge — VÍDEO PRONTO (aguardando switcher)";
	} else if (snap.ndiAvailable) {
		ind = TrayIndicator::Amber;
		tip = "CamStream Bridge — Aguardando transmissão";
	} else {
		ind = TrayIndicator::Red;
		tip = "CamStream Bridge — NDI Runtime ausente";
	}

	if (ind != lastTrayIndicator_) {
		lastTrayIndicator_ = ind;
		trayIcon_->setIcon(makeAppIcon(ind));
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
		QMessageBox::warning(
			this, "Erro ao exportar",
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
