/* CamStream Bridge — cartao de camera (multicamera independente). */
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
	void manualTallyClicked(const QString &deviceId,
				camstream::protocol::TallyState state);
	void muteToggled(const QString &deviceId, bool muted);
	void enabledToggled(const QString &deviceId, bool enabled);
	void renameNdiRequested(const QString &deviceId,
				const QString &newNdiName);

private:
	void copyNdiName();
	void promptRenameNdi();

	std::string deviceId_;
	QString lastNdiSourceName_;
	QString lastFullNdiName_;
	bool lastEnabled_ = true;
	bool lastCameraMuted_ = false;
	int lastCardBorderState_ = -1;

	QLabel *lblName_ = nullptr;
	QPushButton *btnRename_ = nullptr;
	QLabel *lblPlaceholderBadge_ = nullptr;
	QLabel *lblTallyBadge_ = nullptr;
	QLabel *lblTechLine_ = nullptr;
	QLabel *lblAudioDb_ = nullptr;
	MiniAudioMeter *audioMeter_ = nullptr;
	QPushButton *btnMuteCam_ = nullptr;
	QProgressBar *barBattery_ = nullptr;
	QLabel *lblHealthText_ = nullptr;
	QLabel *lblNdiName_ = nullptr;
	QPushButton *btnCopyNdi_ = nullptr;
	QPushButton *btnProgram_ = nullptr;
	QPushButton *btnPreview_ = nullptr;
	QPushButton *btnStandby_ = nullptr;
	QLabel *lblTallyHint_ = nullptr;
	QPushButton *btnTogglePower_ = nullptr;
};

} // namespace bridge::ui
