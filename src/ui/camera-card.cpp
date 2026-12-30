/* CamStream Bridge — implementacao do cartao de camera. */
#include "camera-card.hpp"

#include "theme.hpp"

#include <QApplication>
#include <QClipboard>
#include <QHBoxLayout>
#include <QPainter>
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

	// Linha 1: Nome da camera + Selo de Tally
	auto *topRow = new QHBoxLayout();
	topRow->setSpacing(10);
	lblName_ = new QLabel("Câmera", this);
	lblName_->setStyleSheet(
		"font-size: 16px; font-weight: 800; color: #F2EEF8;");
	topRow->addWidget(lblName_, 1);

	lblPlaceholderBadge_ = new QLabel("PLACEHOLDER ANIMADO NO AR", this);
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
	root->addLayout(topRow);

	// Linha 2: Info tecnica + nivel de audio com mini-medidor
	auto *techRow = new QHBoxLayout();
	techRow->setSpacing(10);
	lblTechLine_ = new QLabel("Aguardando dados...", this);
	lblTechLine_->setObjectName("MutedLabel");
	techRow->addWidget(lblTechLine_, 1);

	lblAudioDb_ = new QLabel("Áudio: — dB", this);
	lblAudioDb_->setObjectName("MutedLabel");
	techRow->addWidget(lblAudioDb_);

	audioMeter_ = new MiniAudioMeter(this);
	techRow->addWidget(audioMeter_);
	root->addLayout(techRow);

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
	root->addLayout(healthRow);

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

	// Linha 5: Botoes de Tally manual + status do switcher / seletor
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
		emit manualTallyClicked(camstream::protocol::TallyState::Program);
	});
	connect(btnPreview_, &QPushButton::clicked, this, [this] {
		emit manualTallyClicked(camstream::protocol::TallyState::Preview);
	});
	connect(btnStandby_, &QPushButton::clicked, this, [this] {
		emit manualTallyClicked(camstream::protocol::TallyState::Standby);
	});

	tallyRow->addWidget(btnProgram_);
	tallyRow->addWidget(btnPreview_);
	tallyRow->addWidget(btnStandby_);

	lblTallyHint_ = new QLabel(this);
	lblTallyHint_->setObjectName("MutedLabel");
	lblTallyHint_->setStyleSheet("color: #B8AEC9; font-size: 12px;");
	tallyRow->addWidget(lblTallyHint_, 1);

	btnSelectCam_ = new QPushButton("Usar esta câmera", this);
	btnSelectCam_->setObjectName("AccentButton");
	btnSelectCam_->setCursor(Qt::PointingHandCursor);
	btnSelectCam_->setVisible(false);
	connect(btnSelectCam_, &QPushButton::clicked, this, [this] {
		emit connectRequested(QString::fromStdString(deviceId_));
	});
	tallyRow->addWidget(btnSelectCam_);
	root->addLayout(tallyRow);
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

void CameraCard::updateFromSnapshot(const CameraSnapshot &cam,
				    TallyMode tallyMode)
{
	deviceId_ = cam.id;
	lblName_->setText(QString::fromStdString(cam.name));

	// Selo de Tally
	if (!cam.isPrimary) {
		lblTallyBadge_->setText("DISPONÍVEL");
		lblTallyBadge_->setStyleSheet(
			"background-color: #2C2440; color: #B8AEC9; "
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
	lblPlaceholderBadge_->setVisible(cam.isPrimary && cam.placeholderOnAir);

	// Linha tecnica: IP, resolucao/fps, latencia estimada
	const QString resStr =
		(cam.width > 0 && cam.height > 0)
			? QString("%1×%2").arg(cam.width).arg(cam.height)
			: QString("1920×1080");
	const QString fpsStr = cam.streaming
				       ? QString("%1 fps").arg(cam.fps)
				       : QString("sem vídeo");
	const QString latStr =
		cam.estimatedLatencyMs > 0
			? QString("~%1 ms").arg(cam.estimatedLatencyMs)
			: QString("—");
	QString tech = QString("IP %1  •  %2  •  %3  •  latência %4")
			       .arg(QString::fromStdString(cam.ip), resStr,
				    fpsStr, latStr);
	if (!cam.lens.empty())
		tech += QString("  •  lente %1")
				.arg(QString::fromStdString(cam.lens));
	lblTechLine_->setText(tech);

	// Audio dB + mini-medidor
	if (!cam.isPrimary) {
		lblAudioDb_->setText("Áudio: inativo");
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
			cam.isPrimary
				? "Aguardando telemetria (bateria/temperatura)"
				: "Conecte para ler bateria e temperatura");
		lblHealthText_->setStyleSheet("color: #B8AEC9;");
	}

	// Fonte NDI
	lastFullNdiName_ = QString::fromStdString(cam.fullNdiName);
	lblNdiName_->setText(lastFullNdiName_);

	// Botoes de Tally manual vs switcher no comando
	const bool showManualControls = cam.isPrimary;
	btnProgram_->setVisible(showManualControls);
	btnPreview_->setVisible(showManualControls);
	btnStandby_->setVisible(showManualControls);
	btnSelectCam_->setVisible(!cam.isPrimary);

	if (showManualControls) {
		const bool lockedBySwitcher =
			(tallyMode == TallyMode::Auto &&
			 cam.switcherControllingTally);
		const bool disabled =
			lockedBySwitcher || (tallyMode == TallyMode::Off);

		btnProgram_->setEnabled(!disabled);
		btnPreview_->setEnabled(!disabled);
		btnStandby_->setEnabled(!disabled);

		// Destaque visual do estado ativo nos botoes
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
			"Multicâmera simultânea entra na Fase 3.");
	}
}

} // namespace bridge::ui
