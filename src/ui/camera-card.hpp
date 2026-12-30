/* CamStream Bridge — cartao de camera (pronto para multicamera). */
#pragma once

#include "../engine/bridge-engine.hpp"

#include <QFrame>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QWidget>

namespace bridge::ui {

class MiniAudioMeter : public QWidget {
	Q_OBJECT
public:
	explicit MiniAudioMeter(QWidget *parent = nullptr);
	void setLevelDb(float db, bool muted);

protected:
	void paintEvent(QPaintEvent *event) override;

private:
	float levelDb_ = -60.0f;
	bool muted_ = false;
};

class CameraCard : public QFrame {
	Q_OBJECT
public:
	explicit CameraCard(QWidget *parent = nullptr);

	void updateFromSnapshot(const CameraSnapshot &cam, TallyMode tallyMode);
	std::string deviceId() const { return deviceId_; }

signals:
	void manualTallyClicked(camstream::protocol::TallyState state);
	void connectRequested(const QString &deviceId);

private:
	void copyNdiName();

	std::string deviceId_;
	QString lastFullNdiName_;

	QLabel *lblName_ = nullptr;
	QLabel *lblTallyBadge_ = nullptr;
	QLabel *lblTechLine_ = nullptr;
	QLabel *lblAudioDb_ = nullptr;
	MiniAudioMeter *audioMeter_ = nullptr;
	QProgressBar *barBattery_ = nullptr;
	QLabel *lblHealthText_ = nullptr;
	QLabel *lblNdiName_ = nullptr;
	QPushButton *btnCopyNdi_ = nullptr;
	QLabel *lblPlaceholderBadge_ = nullptr;
	QPushButton *btnProgram_ = nullptr;
	QPushButton *btnPreview_ = nullptr;
	QPushButton *btnStandby_ = nullptr;
	QLabel *lblTallyHint_ = nullptr;
	QPushButton *btnSelectCam_ = nullptr;
};

} // namespace bridge::ui
