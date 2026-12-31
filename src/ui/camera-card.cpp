/* CamStream Bridge — implementacao do cartao Liquid Glass Broadcast. */
#include "camera-card.hpp"

#include "theme.hpp"

#include <QApplication>
#include <QClipboard>
#include <QHBoxLayout>
#include <QImage>
#include <QInputDialog>
#include <QLineEdit>
#include <QPixmap>
#include <QStyle>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

namespace bridge::ui {

CameraCard::CameraCard(QWidget *parent) : QFrame(parent)
{
	setProperty("class", "glassCard");
	setProperty("tally", "standby");

	auto *root = new QVBoxLayout(this);
	root->setContentsMargins(16, 14, 16, 14);
	root->setSpacing(10);

	// Bloco superior: miniatura 16:9 a esquerda + cabecalho/telemetria a direita
	auto *headerGrid = new QHBoxLayout();
	headerGrid->setSpacing(14);

	lblThumb_ = new QLabel("Aguardando vídeo", this);
	lblThumb_->setFixedSize(168, 94);
	lblThumb_->setAlignment(Qt::AlignCenter);
	lblThumb_->setStyleSheet(
		"background-color: #07090D; border: 1px solid rgba(255,255,255,0.10); "
		"border-radius: 8px; color: #6B7280; font-size: 11px;");
	headerGrid->addWidget(lblThumb_, 0, Qt::AlignTop);

	auto *infoCol = new QVBoxLayout();
	infoCol->setSpacing(8);

	// Linha 1: Selo Tally + Nome + Renomear + Placeholder
	auto *topRow = new QHBoxLayout();
	topRow->setSpacing(8);

	lblTallyBadge_ = new QLabel("AGUARDANDO", this);
	lblTallyBadge_->setProperty("class", "statusBadge");
	lblTallyBadge_->setProperty("type", "standby");
	topRow->addWidget(lblTallyBadge_);

	lblName_ = new QLabel("Câmera", this);
	lblName_->setStyleSheet(
		"font-size: 16px; font-weight: 800; color: #FFFFFF;");
	topRow->addWidget(lblName_);

	btnRename_ = new QPushButton("Renomear", this);
	btnRename_->setProperty("class", "btnSecondary");
	btnRename_->setCursor(Qt::PointingHandCursor);
	btnRename_->setStyleSheet("padding: 3px 10px; font-size: 11px;");
	btnRename_->setToolTip("Alterar o nome da fonte NDI desta câmera");
	connect(btnRename_, &QPushButton::clicked, this,
		&CameraCard::promptRenameNdi);
	topRow->addWidget(btnRename_);
	topRow->addStretch(1);

	lblPlaceholderBadge_ = new QLabel("PLACEHOLDER NO AR", this);
	lblPlaceholderBadge_->setProperty("class", "statusBadge");
	lblPlaceholderBadge_->setProperty("type", "standby");
	lblPlaceholderBadge_->setVisible(false);
	topRow->addWidget(lblPlaceholderBadge_);
	infoCol->addLayout(topRow);

	// Linha 2: Tags de telemetria (Resolucao/FPS, Receptores, Bateria/Temp, Latencia)
	auto *tagsRow = new QHBoxLayout();
	tagsRow->setSpacing(6);

	lblResFpsTag_ = new QLabel("sem vídeo", this);
	lblResFpsTag_->setProperty("class", "telemetryTag");
	tagsRow->addWidget(lblResFpsTag_);

	lblHealthTag_ = new QLabel("Telemetria: —", this);
	lblHealthTag_->setProperty("class", "telemetryTag");
	tagsRow->addWidget(lblHealthTag_);

	lblLatencyTag_ = new QLabel("—", this);
	lblLatencyTag_->setProperty("class", "telemetryTag");
	lblLatencyTag_->setVisible(false);
	tagsRow->addWidget(lblLatencyTag_);

	lblReceiversTag_ = new QLabel("nenhum programa recebendo ainda", this);
	lblReceiversTag_->setProperty("class", "telemetryTag");
	tagsRow->addWidget(lblReceiversTag_);
	tagsRow->addStretch(1);
	infoCol->addLayout(tagsRow);

	// Linha 3: VU Meter segmentado estereo + dB + Mudo individual
	auto *audioRow = new QHBoxLayout();
	audioRow->setSpacing(8);

	lblAudioDb_ = new QLabel("Áudio: — dB", this);
	lblAudioDb_->setObjectName("MutedLabel");
	audioRow->addWidget(lblAudioDb_);

	audioMeter_ = new SegmentedVuMeter(this);
	audioMeter_->setFixedHeight(16);
	audioRow->addWidget(audioMeter_, 1);

	btnMuteCam_ = new QPushButton("Mudo", this);
	btnMuteCam_->setProperty("class", "btnSecondary");
	btnMuteCam_->setCursor(Qt::PointingHandCursor);
	btnMuteCam_->setToolTip("Silenciar o áudio apenas desta câmera");
	connect(btnMuteCam_, &QPushButton::clicked, this, [this] {
		emit muteToggled(QString::fromStdString(deviceId_),
				 !lastCameraMuted_);
	});
	audioRow->addWidget(btnMuteCam_);
	infoCol->addLayout(audioRow);

	headerGrid->addLayout(infoCol, 1);
	root->addLayout(headerGrid);

	// Linha 4: Fonte NDI + Copiar
	auto *ndiRow = new QHBoxLayout();
	ndiRow->setSpacing(8);
	auto *lblNdiTag = new QLabel("Fonte NDI:", this);
	lblNdiTag->setObjectName("MutedLabel");
	ndiRow->addWidget(lblNdiTag);

	lblNdiName_ = new QLabel("—", this);
	lblNdiName_->setTextInteractionFlags(Qt::TextSelectableByMouse);
	lblNdiName_->setStyleSheet(
		"background-color: #090B10; border: 1px solid rgba(255,255,255,0.09); "
		"border-radius: 6px; padding: 4px 10px; "
		"font-family: \"JetBrains Mono\", Consolas, monospace; font-size: 12px; "
		"color: #E5E7EB;");
	ndiRow->addWidget(lblNdiName_, 1);

	btnCopyNdi_ = new QPushButton("Copiar", this);
	btnCopyNdi_->setProperty("class", "btnSecondary");
	btnCopyNdi_->setCursor(Qt::PointingHandCursor);
	connect(btnCopyNdi_, &QPushButton::clicked, this,
		&CameraCard::copyNdiName);
	ndiRow->addWidget(btnCopyNdi_);
	root->addLayout(ndiRow);

	// Linha 5: Botoes de Tally + status + Controle Remoto + Desligar/Ligar
	auto *tallyRow = new QHBoxLayout();
	tallyRow->setSpacing(8);

	auto *lblTallyTitle = new QLabel("Tally:", this);
	lblTallyTitle->setObjectName("MutedLabel");
	tallyRow->addWidget(lblTallyTitle);

	btnProgram_ = new QPushButton("Program", this);
	btnPreview_ = new QPushButton("Preview", this);
	btnStandby_ = new QPushButton("Standby", this);
	for (auto *btn : {btnProgram_, btnPreview_, btnStandby_})
		btn->setCursor(Qt::PointingHandCursor);

	connect(btnProgram_, &QPushButton::clicked, this, [this] {
		emit manualTallyClicked(
			QString::fromStdString(deviceId_),
			camstream::protocol::TallyState::Program);
	});
	connect(btnPreview_, &QPushButton::clicked, this, [this] {
		emit manualTallyClicked(
			QString::fromStdString(deviceId_),
			camstream::protocol::TallyState::Preview);
	});
	connect(btnStandby_, &QPushButton::clicked, this, [this] {
		emit manualTallyClicked(
			QString::fromStdString(deviceId_),
			camstream::protocol::TallyState::Standby);
	});

	tallyRow->addWidget(btnProgram_);
	tallyRow->addWidget(btnPreview_);
	tallyRow->addWidget(btnStandby_);

	lblTallyHint_ = new QLabel(this);
	lblTallyHint_->setObjectName("MutedLabel");
	tallyRow->addWidget(lblTallyHint_, 1);

	btnToggleRemote_ = new QPushButton("Controle ▾", this);
	btnToggleRemote_->setProperty("class", "btnSecondary");
	btnToggleRemote_->setCheckable(true);
	btnToggleRemote_->setCursor(Qt::PointingHandCursor);
	btnToggleRemote_->setToolTip(
		"Abrir ou recolher controles remotos da câmera (lente, foco, exposição, WB, blackout)");
	connect(btnToggleRemote_, &QPushButton::toggled, this,
		[this](bool open) {
			if (remotePanel_)
				remotePanel_->setVisible(open);
			btnToggleRemote_->setText(open ? "Controle ▴"
						       : "Controle ▾");
		});
	tallyRow->addWidget(btnToggleRemote_);

	btnTogglePower_ = new QPushButton("Desligar", this);
	btnTogglePower_->setProperty("class", "btnSecondary");
	btnTogglePower_->setCursor(Qt::PointingHandCursor);
	btnTogglePower_->setToolTip(
		"Desconectar ou reconectar apenas esta câmera");
	connect(btnTogglePower_, &QPushButton::clicked, this, [this] {
		emit enabledToggled(QString::fromStdString(deviceId_),
				    !lastEnabled_);
	});
	tallyRow->addWidget(btnTogglePower_);
	root->addLayout(tallyRow);

	// Linha 6 (retratil): Painel de Controle Remoto (MSG_CONFIG 0x32)
	remotePanel_ = new QFrame(this);
	remotePanel_->setStyleSheet(
		"QFrame { background-color: #090B10; "
		"border: 1px solid rgba(255,255,255,0.09); border-radius: 10px; }");
	auto *rl = new QVBoxLayout(remotePanel_);
	rl->setContentsMargins(12, 10, 12, 10);
	rl->setSpacing(8);

	lblRemoteStatus_ = new QLabel(
		"Ative \"Controle remoto\" no CamStream Pro do celular para liberar.",
		remotePanel_);
	lblRemoteStatus_->setStyleSheet(
		"color: #F59E0B; font-size: 12px; border: none;");
	lblRemoteStatus_->setWordWrap(true);
	rl->addWidget(lblRemoteStatus_);

	auto emitCmd = [this](const std::string &cmd) {
		if (!deviceId_.empty()) {
			emit remoteCommandRequested(
				QString::fromStdString(deviceId_),
				QString::fromStdString(cmd));
		}
	};

	auto *lensRow = new QHBoxLayout();
	lensRow->setSpacing(6);
	auto *lblLens = new QLabel("Lente:", remotePanel_);
	lblLens->setStyleSheet("color: #9CA3AF; font-size: 12px; border: none;");
	lblLens->setFixedWidth(54);
	lensRow->addWidget(lblLens);

	btnLens06_ = new QPushButton("0.6x", remotePanel_);
	btnLens1_ = new QPushButton("1x", remotePanel_);
	btnLens3_ = new QPushButton("3x", remotePanel_);
	btnLensFront_ = new QPushButton("Frontal", remotePanel_);
	connect(btnLens06_, &QPushButton::clicked, this,
		[emitCmd] { emitCmd(camstream::cmdSetLens("0.6x")); });
	connect(btnLens1_, &QPushButton::clicked, this,
		[emitCmd] { emitCmd(camstream::cmdSetLens("1x")); });
	connect(btnLens3_, &QPushButton::clicked, this,
		[emitCmd] { emitCmd(camstream::cmdSetLens("3x")); });
	connect(btnLensFront_, &QPushButton::clicked, this,
		[emitCmd] { emitCmd(camstream::cmdSetLens("front")); });
	for (auto *b : {btnLens06_, btnLens1_, btnLens3_, btnLensFront_}) {
		b->setCursor(Qt::PointingHandCursor);
		lensRow->addWidget(b);
	}
	lensRow->addStretch(1);

	btnBlackout_ = new QPushButton("Blackout OLED", remotePanel_);
	btnBlackout_->setCursor(Qt::PointingHandCursor);
	connect(btnBlackout_, &QPushButton::clicked, this, [this, emitCmd] {
		emitCmd(camstream::cmdSetBlackout(!lastBlackout_));
	});
	lensRow->addWidget(btnBlackout_);
	rl->addLayout(lensRow);

	auto *imgRow = new QHBoxLayout();
	imgRow->setSpacing(6);
	auto *lblImg = new QLabel("Imagem:", remotePanel_);
	lblImg->setStyleSheet("color: #9CA3AF; font-size: 12px; border: none;");
	lblImg->setFixedWidth(54);
	imgRow->addWidget(lblImg);

	btnFocus_ = new QPushButton("Foco AF", remotePanel_);
	btnExpMinus_ = new QPushButton("Exp -", remotePanel_);
	btnExpPlus_ = new QPushButton("Exp +", remotePanel_);
	btnWbMinus_ = new QPushButton("WB -", remotePanel_);
	btnWbPlus_ = new QPushButton("WB +", remotePanel_);
	btnStreamToggle_ = new QPushButton("Iniciar Stream", remotePanel_);

	connect(btnFocus_, &QPushButton::clicked, this,
		[emitCmd] { emitCmd(camstream::cmdFocus()); });
	connect(btnExpMinus_, &QPushButton::clicked, this,
		[emitCmd] { emitCmd(camstream::cmdExposureStep(-1)); });
	connect(btnExpPlus_, &QPushButton::clicked, this,
		[emitCmd] { emitCmd(camstream::cmdExposureStep(1)); });
	connect(btnWbMinus_, &QPushButton::clicked, this,
		[emitCmd] { emitCmd(camstream::cmdWbStep(-1)); });
	connect(btnWbPlus_, &QPushButton::clicked, this,
		[emitCmd] { emitCmd(camstream::cmdWbStep(1)); });
	connect(btnStreamToggle_, &QPushButton::clicked, this,
		[this, emitCmd] {
			emitCmd(lastPhoneStreaming_
					? camstream::cmdStopStream()
					: camstream::cmdStartStream());
		});

	for (auto *b : {btnFocus_, btnExpMinus_, btnExpPlus_, btnWbMinus_,
			btnWbPlus_, btnStreamToggle_}) {
		b->setCursor(Qt::PointingHandCursor);
	}
	imgRow->addWidget(btnFocus_);
	imgRow->addWidget(btnExpMinus_);
	imgRow->addWidget(btnExpPlus_);
	imgRow->addWidget(btnWbMinus_);
	imgRow->addWidget(btnWbPlus_);
	imgRow->addStretch(1);
	imgRow->addWidget(btnStreamToggle_);
	rl->addLayout(imgRow);

	remotePanel_->setVisible(false);
	root->addWidget(remotePanel_);
}

void CameraCard::setDynamicProperty(QWidget *w, const char *prop,
				    const QString &val)
{
	if (!w)
		return;
	w->setProperty(prop, val);
	if (w->style()) {
		w->style()->unpolish(w);
		w->style()->polish(w);
	}
}

void CameraCard::copyNdiName()
{
	if (lastFullNdiName_.isEmpty())
		return;
	if (auto *cb = QApplication::clipboard())
		cb->setText(lastFullNdiName_);
	btnCopyNdi_->setText("Copiado!");
	QTimer::singleShot(1400, this, [this] {
		if (btnCopyNdi_)
			btnCopyNdi_->setText("Copiar");
	});
}

void CameraCard::promptRenameNdi()
{
	if (deviceId_.empty())
		return;
	bool ok = false;
	const QString current =
		lastNdiSourceName_.isEmpty() ? lblName_->text() : lastNdiSourceName_;
	const QString text = QInputDialog::getText(
		this, "Renomear fonte NDI da câmera",
		"Nome da fonte NDI no switcher (Corte / vMix / SMIX / OBS):",
		QLineEdit::Normal, current, &ok);
	const QString trimmed = text.trimmed();
	if (ok && !trimmed.isEmpty() && trimmed != lastNdiSourceName_) {
		emit renameNdiRequested(QString::fromStdString(deviceId_),
					trimmed);
	}
}

void CameraCard::updateFromSnapshot(const CameraSnapshot &cam,
				    TallyMode tallyMode,
				    bool showPreviewThumbnail)
{
	deviceId_ = cam.id;
	lastEnabled_ = cam.enabled;
	lastCameraMuted_ = cam.cameraMuted;
	lastBlackout_ = cam.blackoutActive;
	lastPhoneStreaming_ = cam.phoneStreaming;
	lastNdiSourceName_ = QString::fromStdString(cam.ndiSourceName);
	lblName_->setText(QString::fromStdString(cam.name));

	// Miniatura de preview ao vivo (160x90 @5 fps, 0 ms no NDI)
	lblThumb_->setVisible(showPreviewThumbnail);
	if (showPreviewThumbnail) {
		if (cam.streaming && cam.thumbWidth > 0 && cam.thumbHeight > 0 &&
		    !cam.thumbRgb.empty()) {
			if (cam.thumbSeq != lastThumbSeq_) {
				lastThumbSeq_ = cam.thumbSeq;
				QImage img(cam.thumbRgb.data(), cam.thumbWidth,
					   cam.thumbHeight, cam.thumbWidth * 3,
					   QImage::Format_RGB888);
				lblThumb_->setPixmap(
					QPixmap::fromImage(img).scaled(
						lblThumb_->size(),
						Qt::KeepAspectRatio,
						Qt::SmoothTransformation));
			}
		} else {
			if (lastThumbSeq_ != 0) {
				lastThumbSeq_ = 0;
				lblThumb_->setPixmap(QPixmap());
			}
			lblThumb_->setText(!cam.enabled ? "Desligada"
							: "Aguardando vídeo");
		}
	}

	// Borda dinamica Tally no cartao + badge
	QString tallyProp = "standby";
	QString badgeType = "standby";
	QString badgeText = "AGUARDANDO";
	if (!cam.enabled) {
		badgeType = "off";
		badgeText = "DESLIGADA";
	} else if (cam.authRejected) {
		tallyProp = "program";
		badgeType = "program";
		badgeText = "🔒 PIN INCORRETO";
	} else if (cam.tallyState == camstream::protocol::TallyState::Program) {
		tallyProp = "program";
		badgeType = "program";
		badgeText = "● PROGRAM";
	} else if (cam.tallyState == camstream::protocol::TallyState::Preview) {
		tallyProp = "preview";
		badgeType = "preview";
		badgeText = "● PREVIEW";
	} else {
		badgeText = cam.streaming ? "STANDBY" : "AGUARDANDO";
	}

	if (tallyProp != lastTallyProp_) {
		lastTallyProp_ = tallyProp;
		setDynamicProperty(this, "tally", tallyProp);
	}
	if (badgeType != lastBadgeType_) {
		lastBadgeType_ = badgeType;
		setDynamicProperty(lblTallyBadge_, "type", badgeType);
	}
	lblTallyBadge_->setText(badgeText);
	lblPlaceholderBadge_->setVisible(cam.enabled && cam.placeholderOnAir);

	// Tags de telemetria (sem jargao tecnico para leigos)
	const QString resStr =
		(cam.width > 0 && cam.height > 0)
			? QString("%1×%2").arg(cam.width).arg(cam.height)
			: QString("1920×1080");
	if (!cam.enabled) {
		lblResFpsTag_->setText(QString("IP %1 • desligada")
					       .arg(QString::fromStdString(cam.ip)));
		lblLatencyTag_->setVisible(false);
	} else if (cam.streaming) {
		QString resFps = QString("%1 • %2 fps").arg(resStr).arg(cam.fps);
		if (!cam.lens.empty())
			resFps += QString(" • %1")
					  .arg(QString::fromStdString(cam.lens));
		lblResFpsTag_->setText(resFps);
		lblLatencyTag_->setText(
			QString("Latência ~%1 ms")
				.arg(cam.estimatedLatencyMs > 0
					     ? cam.estimatedLatencyMs
					     : 225));
		lblLatencyTag_->setVisible(true);
	} else {
		lblResFpsTag_->setText(QString("IP %1 • sem vídeo")
					       .arg(QString::fromStdString(cam.ip)));
		lblLatencyTag_->setVisible(false);
	}

	if (!cam.enabled) {
		lblReceiversTag_->setText("porta Link livre");
	} else if (cam.ndiConnections == 1) {
		lblReceiversTag_->setText("1 programa recebendo");
	} else if (cam.ndiConnections > 1) {
		lblReceiversTag_->setText(
			QString("%1 programas recebendo").arg(cam.ndiConnections));
	} else {
		lblReceiversTag_->setText("nenhum programa recebendo ainda");
	}

	// Bateria e temperatura com alertas visuais ambar / vermelho
	QString healthAlert;
	if (cam.hasStatus && cam.batteryPct >= 0) {
		const int pct = std::clamp(cam.batteryPct, 0, 100);
		const double tempC = cam.batteryTempTenthsC > -9000
					     ? cam.batteryTempTenthsC / 10.0
					     : -1.0;
		const bool redAlert =
			(pct < 12 && !cam.charging) || (tempC >= 45.0);
		const bool amberAlert =
			!redAlert &&
			((pct < 25 && !cam.charging) || (tempC >= 42.0));
		if (redAlert)
			healthAlert = "red";
		else if (amberAlert)
			healthAlert = "amber";

		QString hText = QString("Bat %1%%2")
					.arg(pct)
					.arg(cam.charging ? " ⚡" : "");
		if (tempC > 0.0)
			hText += QString(" • %1 °C").arg(tempC, 0, 'f', 1);
		lblHealthTag_->setText(hText);
	} else {
		lblHealthTag_->setText(cam.enabled ? "Telemetria: aguardando"
						   : "Telemetria: —");
	}
	if (healthAlert != lastHealthAlert_) {
		lastHealthAlert_ = healthAlert;
		setDynamicProperty(lblHealthTag_, "alert", healthAlert);
	}

	// Audio VU + Mudo (ocultos quando sem video)
	const bool showAudio = cam.enabled && cam.streaming;
	lblAudioDb_->setVisible(showAudio);
	audioMeter_->setVisible(showAudio);
	btnMuteCam_->setVisible(cam.enabled);
	btnMuteCam_->setEnabled(cam.enabled);
	btnMuteCam_->setText(cam.cameraMuted ? "Mutado" : "Mudo");
	btnMuteCam_->setStyleSheet(
		cam.cameraMuted
			? "background-color: #FF3B30; color: #FFFFFF; border: none; padding: 4px 10px;"
			: "padding: 4px 10px;");
	if (!showAudio) {
		audioMeter_->setLevelDb(-60.0f, true);
	} else if (cam.audioMuted) {
		lblAudioDb_->setText("Áudio: MUDO");
		audioMeter_->setLevelDb(-60.0f, true);
	} else {
		lblAudioDb_->setText(
			QString("Áudio: %1 dB")
				.arg(static_cast<int>(std::lround(cam.audioDb))));
		audioMeter_->setLevelDb(cam.audioDb, false);
	}

	// Fonte NDI
	lastFullNdiName_ = QString::fromStdString(cam.fullNdiName);
	lblNdiName_->setText(lastFullNdiName_);

	// Botao Ligar / Desligar
	btnTogglePower_->setText(cam.enabled ? "Desligar" : "Ligar");
	btnTogglePower_->setStyleSheet(
		cam.enabled
			? ""
			: "background-color: #F59E0B; color: #090B0F; border: none; font-weight: 700;");

	// Botoes de Tally manual vs switcher no comando
	btnProgram_->setVisible(cam.enabled);
	btnPreview_->setVisible(cam.enabled);
	btnStandby_->setVisible(cam.enabled);

	if (cam.enabled) {
		const bool lockedBySwitcher =
			(tallyMode == TallyMode::Auto &&
			 cam.switcherControllingTally);
		const bool disabled =
			lockedBySwitcher || (tallyMode == TallyMode::Off);

		btnProgram_->setEnabled(!disabled);
		btnPreview_->setEnabled(!disabled);
		btnStandby_->setEnabled(!disabled);

		const bool isPgm = cam.tallyState ==
				   camstream::protocol::TallyState::Program;
		const bool isPrv = cam.tallyState ==
				   camstream::protocol::TallyState::Preview;
		const bool isStd = cam.tallyState ==
				   camstream::protocol::TallyState::Standby;

		btnProgram_->setStyleSheet(
			isPgm ? "background-color: #FF3B30; color: #FFFFFF; border: none;"
			      : "");
		btnPreview_->setStyleSheet(
			isPrv ? "background-color: #22C55E; color: #090B0F; border: none; font-weight: 700;"
			      : "");
		btnStandby_->setStyleSheet(
			isStd ? "border: 1px solid #F59E0B; color: #F59E0B;" : "");

		if (tallyMode == TallyMode::Off) {
			lblTallyHint_->setText("Tally desligado nas Configurações.");
		} else if (lockedBySwitcher) {
			const char *who =
				cam.tallySource == TallySource::CorteApi
					? "Switcher (Corte/vMix/SMIX) no comando"
					: "Switcher NDI no comando";
			lblTallyHint_->setText(who);
		} else if (tallyMode == TallyMode::Auto) {
			lblTallyHint_->setText(
				"Automático aguardando switcher (manual liberado)");
		} else {
			lblTallyHint_->setText("Controle manual ativo");
		}
	} else {
		lblTallyHint_->setText(
			"Desligada — clique em Ligar para retomar NDI.");
	}

	// Painel retratil de controle remoto
	btnToggleRemote_->setEnabled(cam.enabled);
	if (!cam.enabled && btnToggleRemote_->isChecked())
		btnToggleRemote_->setChecked(false);

	const bool remoteReady =
		cam.enabled && cam.connected && cam.hasStatus && cam.remoteEnabled;
	lblRemoteStatus_->setVisible(!remoteReady);
	if (!cam.connected) {
		lblRemoteStatus_->setText(
			"Aguardando conexão com o celular para liberar o controle remoto.");
	} else if (!cam.remoteEnabled) {
		lblRemoteStatus_->setText(
			"Ative \"Controle remoto\" nas configurações do CamStream Pro no celular para liberar.");
	}

	for (auto *b : {btnLens06_, btnLens1_, btnLens3_, btnLensFront_,
			btnFocus_, btnExpMinus_, btnExpPlus_, btnWbMinus_,
			btnWbPlus_, btnBlackout_, btnStreamToggle_}) {
		b->setEnabled(remoteReady);
	}

	const QString lensLower = QString::fromStdString(cam.lens).toLower();
	const char *activeLensCss =
		"background-color: #F59E0B; color: #090B0F; border: none; font-weight: 700;";
	btnLens06_->setStyleSheet(lensLower.contains("0.6") ? activeLensCss
							    : "");
	btnLens1_->setStyleSheet(lensLower == "1x" ? activeLensCss : "");
	btnLens3_->setStyleSheet(lensLower.contains("3x") ? activeLensCss : "");
	btnLensFront_->setStyleSheet(
		(lensLower.contains("front") || lensLower.contains("frontal"))
			? activeLensCss
			: "");

	btnBlackout_->setText(cam.blackoutActive ? "Blackout: ON"
						 : "Blackout OLED");
	btnBlackout_->setStyleSheet(
		cam.blackoutActive
			? "background-color: rgba(245,158,11,0.18); color: #F59E0B; border: 1px solid #F59E0B;"
			: "");

	btnStreamToggle_->setText(cam.phoneStreaming ? "Parar Stream"
						     : "Iniciar Stream");
	btnStreamToggle_->setStyleSheet(
		cam.phoneStreaming
			? "background-color: #FF3B30; color: #FFFFFF; border: none;"
			: "background-color: #22C55E; color: #090B0F; border: none; font-weight: 700;");
}

} // namespace bridge::ui
