/* CamStream Bridge — cartao Liquid Glass Broadcast por camera. */
#pragma once

#include "../engine/bridge-engine.hpp"
#include "segmented-vu-meter.hpp"

#include <QFrame>
#include <QLabel>
#include <QPushButton>
#include <QWidget>

namespace bridge::ui {

class CameraCard : public QFrame {
	Q_OBJECT
public:
	explicit CameraCard(QWidget *parent = nullptr);

	void updateFromSnapshot(const CameraSnapshot &cam, TallyMode tallyMode,
				bool showPreviewThumbnail = true);
	std::string deviceId() const { return deviceId_; }

signals:
	void manualTallyClicked(const QString &deviceId,
				camstream::protocol::TallyState state);
	void muteToggled(const QString &deviceId, bool muted);
	void enabledToggled(const QString &deviceId, bool enabled);
	void renameNdiRequested(const QString &deviceId,
				const QString &newNdiName);
	void remoteCommandRequested(const QString &deviceId,
				    const QString &jsonCmd);

private:
	void copyNdiName();
	void promptRenameNdi();
	void setDynamicProperty(QWidget *w, const char *prop,
				const QString &val);

	std::string deviceId_;
	QString lastNdiSourceName_;
	QString lastFullNdiName_;
	bool lastEnabled_ = true;
	bool lastCameraMuted_ = false;
	bool lastBlackout_ = false;
	bool lastPhoneStreaming_ = false;
	QString lastTallyProp_;
	QString lastBadgeType_;
	QString lastHealthAlert_;
	std::uint64_t lastThumbSeq_ = 0;

	QLabel *lblThumb_ = nullptr;
	QLabel *lblName_ = nullptr;
	QPushButton *btnRename_ = nullptr;
	QLabel *lblPlaceholderBadge_ = nullptr;
	QLabel *lblTallyBadge_ = nullptr;
	QLabel *lblResFpsTag_ = nullptr;
	QLabel *lblReceiversTag_ = nullptr;
	QLabel *lblHealthTag_ = nullptr;
	QLabel *lblLatencyTag_ = nullptr;
	QLabel *lblAudioDb_ = nullptr;
	SegmentedVuMeter *audioMeter_ = nullptr;
	QPushButton *btnMuteCam_ = nullptr;
	QLabel *lblNdiName_ = nullptr;
	QPushButton *btnCopyNdi_ = nullptr;
	QPushButton *btnProgram_ = nullptr;
	QPushButton *btnPreview_ = nullptr;
	QPushButton *btnStandby_ = nullptr;
	QLabel *lblTallyHint_ = nullptr;
	QPushButton *btnToggleRemote_ = nullptr;
	QPushButton *btnTogglePower_ = nullptr;

	// Painel retratil de controle remoto (MSG_CONFIG 0x32)
	QFrame *remotePanel_ = nullptr;
	QLabel *lblRemoteStatus_ = nullptr;
	QPushButton *btnLens06_ = nullptr;
	QPushButton *btnLens1_ = nullptr;
	QPushButton *btnLens3_ = nullptr;
	QPushButton *btnLensFront_ = nullptr;
	QPushButton *btnFocus_ = nullptr;
	QPushButton *btnExpMinus_ = nullptr;
	QPushButton *btnExpPlus_ = nullptr;
	QPushButton *btnWbMinus_ = nullptr;
	QPushButton *btnWbPlus_ = nullptr;
	QPushButton *btnBlackout_ = nullptr;
	QPushButton *btnStreamToggle_ = nullptr;
};

} // namespace bridge::ui
