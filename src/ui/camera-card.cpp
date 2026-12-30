/* CamStream Bridge — implementacao do cartao multicamera. */
#include "camera-card.hpp"

#include "theme.hpp"

#include <QApplication>
#include <QClipboard>
#include <QHBoxLayout>
#include <QImage>
#include <QInputDialog>
#include <QLineEdit>
#include <QPainter>
#include <QPixmap>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

namespace bridge::ui {

MiniAudioMeter::MiniAudioMeter(QWidget *parent) : QWidget(parent)
{
	setFixedSize(96, 12);
}

void MiniAudioMeter::setLevelDb(float db, bool muted)
{
	if (std::fabs(db - levelDb_) < 0.3f && muted == muted_)
		return;
	levelDb_ = std::clamp(db, -60.0f, 0.0f);
	muted_ = muted;
	update();
}

void MiniAudioMeter::paintEvent(QPaintEvent *)
{
	QPainter p(this);
	p.setRenderHint(QPainter::Antialiasing, true);

	p.setPen(QPen(QColor(color::kBorder), 1));
	p.setBrush(QColor(color::kBgMain));
	p.drawRoundedRect(rect().adjusted(0, 0, -1, -1), 4, 4);

	if (muted_ || levelDb_ <= -59.5f)
		return;

	const float norm = std::clamp((levelDb_ + 60.0f) / 60.0f, 0.0f, 1.0f);
	const int fillW = static_cast<int>((width() - 4) * norm);
	if (fillW <= 0)
		return;

	QColor barColor(color::kPreviewText);
	if (levelDb_ >= -2.0f)
		barColor = QColor(color::kProgram);
	else if (levelDb_ >= -10.0f)
		barColor = QColor(color::kAccent);

	p.setPen(Qt::NoPen);
	p.setBrush(barColor);
	p.drawRoundedRect(2, 2, fillW, height() - 4, 3, 3);
}

CameraCard::CameraCard(QWidget *parent) : QFrame(parent)
{
	setObjectName("CameraCard");

	auto *root = new QVBoxLayout(this);
	root->setContentsMargins(16, 14, 16, 14);
	root->setSpacing(10);

	// Bloco superior: miniatura 16:9 a esquerda + nome/status/telemetria a direita
	auto *headerGrid = new QHBoxLayout();
	headerGrid->setSpacing(14);

	lblThumb_ = new QLabel("Sem vídeo", this);
	lblThumb_->setFixedSize(144, 81);
	lblThumb_->setAlignment(Qt::AlignCenter);
	lblThumb_->setStyleSheet(
		"background-color: #14101D; border: 1px solid #372A52; "
		"border-radius: 6px; color: #8E84A3; font-size: 11px;");
	headerGrid->addWidget(lblThumb_, 0, Qt::AlignTop);

	auto *infoCol = new QVBoxLayout();
	infoCol->setSpacing(8);

	// Linha 1: Nome da camera + Renomear NDI + Placeholder + Selo de Tally
	auto *topRow = new QHBoxLayout();
	topRow->setSpacing(8);
	lblName_ = new QLabel("Câmera", this);
	lblName_->setStyleSheet(
		"font-size: 16px; font-weight: 800; color: #F2EEF8;");
	topRow->addWidget(lblName_);

	btnRename_ = new QPushButton("Renomear", this);
	btnRename_->setCursor(Qt::PointingHandCursor);
	btnRename_->setToolTip("Alterar o nome da fonte NDI desta câmera");
	btnRename_->setStyleSheet(
		"padding: 3px 8px; font-size: 11px; color: #B8AEC9;");
	connect(btnRename_, &QPushButton::clicked, this,
		&CameraCard::promptRenameNdi);
	topRow->addWidget(btnRename_);
	topRow->addStretch(1);

	lblPlaceholderBadge_ = new QLabel("PLACEHOLDER NO AR", this);
	lblPlaceholderBadge_->setObjectName("BadgeLabel");
	lblPlaceholderBadge_->setStyleSheet(
		"background-color: #3B2810; color: #F5A623; "
		"border: 1px solid #F5A623; border-radius: 8px; "
		"padding: 3px 9px; font-size: 11px; font-weight: 800;");
	lblPlaceholderBadge_->setVisible(false);
	topRow->addWidget(lblPlaceholderBadge_);

	lblTallyBadge_ = new QLabel("STANDBY", this);
	lblTallyBadge_->setObjectName("BadgeLabel");
	topRow->addWidget(lblTallyBadge_);
	infoCol->addLayout(topRow);

	// Linha 2: Info tecnica + nivel de audio com mini-medidor + mute individual
	auto *techRow = new QHBoxLayout();
	techRow->setSpacing(8);
	lblTechLine_ = new QLabel("Aguardando dados...", this);
	lblTechLine_->setObjectName("MutedLabel");
	techRow->addWidget(lblTechLine_, 1);

	lblAudioDb_ = new QLabel("Áudio: — dB", this);
	lblAudioDb_->setObjectName("MutedLabel");
	techRow->addWidget(lblAudioDb_);

	audioMeter_ = new MiniAudioMeter(this);
	techRow->addWidget(audioMeter_);

	btnMuteCam_ = new QPushButton("Mudo", this);
	btnMuteCam_->setCursor(Qt::PointingHandCursor);
	btnMuteCam_->setToolTip("Silenciar o áudio apenas desta câmera");
	connect(btnMuteCam_, &QPushButton::clicked, this, [this] {
		emit muteToggled(QString::fromStdString(deviceId_),
				 !lastCameraMuted_);
	});
	techRow->addWidget(btnMuteCam_);
	infoCol->addLayout(techRow);

	// Linha 3: Bateria + Temperatura
	auto *healthRow = new QHBoxLayout();
	healthRow->setSpacing(10);
	auto *lblBatTitle = new QLabel("Bateria:", this);
	lblBatTitle->setObjectName("MutedLabel");
	healthRow->addWidget(lblBatTitle);

	barBattery_ = new QProgressBar(this);
	barBattery_->setRange(0, 100);
	barBattery_->setValue(0);
	barBattery_->setFixedHeight(16);
	barBattery_->setFixedWidth(130);
	barBattery_->setFormat("—");
	healthRow->addWidget(barBattery_);

	lblHealthText_ = new QLabel("Aguardando telemetria do celular", this);
	lblHealthText_->setObjectName("MutedLabel");
	healthRow->addWidget(lblHealthText_, 1);
	infoCol->addLayout(healthRow);

	headerGrid->addLayout(infoCol, 1);
	root->addLayout(headerGrid);

	// Linha 4: Nome exato da fonte NDI + botao Copiar
	auto *ndiRow = new QHBoxLayout();
	ndiRow->setSpacing(8);
	auto *lblNdiTag = new QLabel("Fonte NDI:", this);
	lblNdiTag->setObjectName("MutedLabel");
	ndiRow->addWidget(lblNdiTag);

	lblNdiName_ = new QLabel("—", this);
	lblNdiName_->setTextInteractionFlags(Qt::TextSelectableByMouse);
	lblNdiName_->setStyleSheet(
		"background-color: #14101D; border: 1px solid #372A52; "
		"border-radius: 6px; padding: 4px 10px; "
		"font-family: Consolas, monospace; font-size: 12px; "
		"color: #F2EEF8;");
	ndiRow->addWidget(lblNdiName_, 1);

	btnCopyNdi_ = new QPushButton("Copiar", this);
	btnCopyNdi_->setCursor(Qt::PointingHandCursor);
	connect(btnCopyNdi_, &QPushButton::clicked, this,
		&CameraCard::copyNdiName);
	ndiRow->addWidget(btnCopyNdi_);
	root->addLayout(ndiRow);

	// Linha 5: Botoes de Tally manual + status do switcher + Ligar/Desligar camera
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
	lblTallyHint_->setStyleSheet("color: #B8AEC9; font-size: 12px;");
	tallyRow->addWidget(lblTallyHint_, 1);

	btnToggleRemote_ = new QPushButton("Controle ▾", this);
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
		"QFrame { background-color: #14101D; border: 1px solid #372A52; "
		"border-radius: 8px; }");
	auto *rl = new QVBoxLayout(remotePanel_);
	rl->setContentsMargins(12, 10, 12, 10);
	rl->setSpacing(8);

	lblRemoteStatus_ = new QLabel(
		"Ative \"Controle remoto\" no CamStream Pro do celular para liberar.",
		remotePanel_);
	lblRemoteStatus_->setStyleSheet(
		"color: #F5A623; font-size: 12px; border: none;");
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
	lblLens->setStyleSheet("color: #B8AEC9; font-size: 12px; border: none;");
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
	lblImg->setStyleSheet("color: #B8AEC9; font-size: 12px; border: none;");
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
			lblThumb_->setText(
				!cam.enabled ? "Desligada" : "Aguardando vídeo");
		}
	}

	// Borda de destaque para leitura a 2 metros (Program=vermelho, Preview=verde)
	int borderState = 0;
	if (cam.enabled) {
		if (cam.tallyState == camstream::protocol::TallyState::Program)
			borderState = 2;
		else if (cam.tallyState ==
			 camstream::protocol::TallyState::Preview)
			borderState = 1;
	}
	if (borderState != lastCardBorderState_) {
		lastCardBorderState_ = borderState;
		if (borderState == 2) {
			setStyleSheet(
				"QFrame#CameraCard { background-color: #1E1730; "
				"border: 2px solid #C81E2B; border-radius: 10px; }");
		} else if (borderState == 1) {
			setStyleSheet(
				"QFrame#CameraCard { background-color: #1E1730; "
				"border: 2px solid #1E7A3C; border-radius: 10px; }");
		} else {
			setStyleSheet("");
		}
	}

	// Selo de Tally
	if (!cam.enabled) {
		lblTallyBadge_->setText("DESLIGADA");
		lblTallyBadge_->setStyleSheet(
			"background-color: #2C2440; color: #8E84A3; "
			"border-radius: 8px; padding: 4px 10px; "
			"font-size: 11px; font-weight: 800;");
	} else {
		switch (cam.tallyState) {
		case camstream::protocol::TallyState::Program:
			lblTallyBadge_->setText("PROGRAM");
			lblTallyBadge_->setStyleSheet(
				"background-color: #C81E2B; color: #FFFFFF; "
				"border-radius: 8px; padding: 4px 10px; "
				"font-size: 11px; font-weight: 800;");
			break;
		case camstream::protocol::TallyState::Preview:
			lblTallyBadge_->setText("PREVIEW");
			lblTallyBadge_->setStyleSheet(
				"background-color: #1E7A3C; color: #5EE07D; "
				"border-radius: 8px; padding: 4px 10px; "
				"font-size: 11px; font-weight: 800;");
			break;
		default:
			lblTallyBadge_->setText(cam.streaming ? "STANDBY"
							      : "AGUARDANDO");
			lblTallyBadge_->setStyleSheet(
				"background-color: #2C2440; color: #B8AEC9; "
				"border-radius: 8px; padding: 4px 10px; "
				"font-size: 11px; font-weight: 800;");
			break;
		}
	}

	// Indicador de placeholder animado no ar
	lblPlaceholderBadge_->setVisible(cam.enabled && cam.placeholderOnAir);

	// Linha tecnica: linguagem simples para leigos (esconde latencia quando sem video)
	const QString resStr =
		(cam.width > 0 && cam.height > 0)
			? QString("%1×%2").arg(cam.width).arg(cam.height)
			: QString("1920×1080");
	QString tech;
	if (!cam.enabled) {
		tech = QString("IP %1  •  desligada")
			       .arg(QString::fromStdString(cam.ip));
	} else if (cam.streaming) {
		tech = QString("IP %1  •  %2  •  %3 fps  •  latência ~%4 ms")
			       .arg(QString::fromStdString(cam.ip), resStr)
			       .arg(cam.fps)
			       .arg(cam.estimatedLatencyMs > 0
					    ? cam.estimatedLatencyMs
					    : 225);
		if (!cam.lens.empty())
			tech += QString("  •  lente %1")
					.arg(QString::fromStdString(cam.lens));
	} else {
		tech = QString("IP %1  •  sem vídeo")
			       .arg(QString::fromStdString(cam.ip));
	}
	if (cam.enabled) {
		if (cam.ndiConnections == 1)
			tech += "  •  1 programa recebendo";
		else if (cam.ndiConnections > 1)
			tech += QString("  •  %1 programas recebendo")
					.arg(cam.ndiConnections);
		else
			tech += "  •  nenhum programa recebendo ainda";
	}
	lblTechLine_->setText(tech);

	// Audio dB + mini-medidor + botao Mute individual (ocultos quando sem video)
	const bool showAudio = cam.enabled && cam.streaming;
	lblAudioDb_->setVisible(showAudio);
	audioMeter_->setVisible(showAudio);
	btnMuteCam_->setVisible(cam.enabled);
	btnMuteCam_->setEnabled(cam.enabled);
	btnMuteCam_->setText(cam.cameraMuted ? "Mutado" : "Mudo");
	btnMuteCam_->setStyleSheet(
		cam.cameraMuted
			? "background-color: #C81E2B; color: #FFFFFF; padding: 4px 10px;"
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

	// Bateria e temperatura (alertas: ambar <25% ou >=42C; vermelho <12% ou >=45C)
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

		barBattery_->setValue(pct);
		barBattery_->setFormat(cam.charging
					       ? QString("%1% ⚡").arg(pct)
					       : QString("%1%").arg(pct));

		const char *chunkColor = redAlert     ? "#C81E2B"
					 : amberAlert ? "#F5A623"
						      : "#1E7A3C";
		barBattery_->setStyleSheet(
			QString("QProgressBar { background-color: #14101D; "
				"border: 1px solid %1; border-radius: 5px; "
				"text-align: center; font-size: 11px; "
				"font-weight: 700; color: #F2EEF8; }"
				"QProgressBar::chunk { border-radius: 4px; "
				"background-color: %1; }")
				.arg(chunkColor));

		QString health;
		if (tempC > 0.0) {
			health = QString("Temp: %1 °C").arg(tempC, 0, 'f', 1);
		} else {
			health = "Temp: —";
		}
		if (redAlert)
			health += "  •  ALERTA CRÍTICO";
		else if (amberAlert)
			health += "  •  Atenção";
		lblHealthText_->setText(health);
		lblHealthText_->setStyleSheet(
			redAlert     ? "color: #FF6B77; font-weight: 700;"
			: amberAlert ? "color: #F5A623; font-weight: 700;"
				     : "color: #B8AEC9;");
	} else {
		barBattery_->setValue(0);
		barBattery_->setFormat("—");
		barBattery_->setStyleSheet("");
		lblHealthText_->setText(
			cam.enabled
				? "Aguardando telemetria (bateria/temperatura)"
				: "Câmera desligada (porta Link livre para OBS)");
		lblHealthText_->setStyleSheet("color: #B8AEC9;");
	}

	// Fonte NDI
	lastFullNdiName_ = QString::fromStdString(cam.fullNdiName);
	lblNdiName_->setText(lastFullNdiName_);

	// Botao Ligar / Desligar individual
	btnTogglePower_->setText(cam.enabled ? "Desligar" : "Ligar");
	btnTogglePower_->setObjectName(cam.enabled ? "" : "AccentButton");
	btnTogglePower_->setStyleSheet(
		cam.enabled
			? ""
			: "background-color: #F5A623; color: #14101D; border: none;");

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
			isPgm ? "background-color: #C81E2B; color: #FFFFFF; "
				"border: 1px solid #FF5C67;"
			      : "");
		btnPreview_->setStyleSheet(
			isPrv ? "background-color: #1E7A3C; color: #5EE07D; "
				"border: 1px solid #5EE07D;"
			      : "");
		btnStandby_->setStyleSheet(
			isStd ? "border: 1px solid #F5A623;" : "");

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

	// Estado do painel retratil de controle remoto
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
		"background-color: #F5A623; color: #14101D; border: none;";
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
			? "background-color: #3B2810; color: #F5A623; border: 1px solid #F5A623;"
			: "");

	btnStreamToggle_->setText(cam.phoneStreaming ? "Parar Stream"
						     : "Iniciar Stream");
	btnStreamToggle_->setStyleSheet(
		cam.phoneStreaming
			? "background-color: #C81E2B; color: #FFFFFF; border: 1px solid #FF5C67;"
			: "background-color: #1E7A3C; color: #5EE07D; border: 1px solid #5EE07D;");
}

} // namespace bridge::ui
