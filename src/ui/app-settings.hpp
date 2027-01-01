/* CamStream Bridge — persistencia em arquivo INI do usuario +
 * inicializacao opcional com o sistema (somente quando marcada pelo usuario). */
#pragma once

#include "../engine/bridge-engine.hpp"

#include <QMap>
#include <QString>

namespace bridge::ui {

struct BridgeSettings {
	float audioGainDb = 18.0f;
	bool audioMuted = false;
	TallyMode tallyMode = TallyMode::Auto;
	QString ndiSourceName = "CamStream Bridge";
	bool minimizeToTray = true;
	bool autoReconnect = true;
	bool showPreviewThumbnails = true;
	QString preferredDeviceName;
	// Saida SRT (MPEG-TS sem re-encode)
	bool srtEnabled = false;
	QString srtMode = "listener"; // "listener" ou "caller"
	QString srtHost = "127.0.0.1";
	int srtPort = 9000;
	int srtLatencyMs = 120;
	// Camera virtual (Videochamada — Zoom / Teams / Meet)
	bool vcamEnabled = false;
	QString vcamCameraId; // vazio = primeiro celular transmitindo
	// Pareamento LAN opcional (vazio = sem PIN)
	QString lanPin;
	// Overrides por camera (chave = deviceId)
	QMap<QString, QString> cameraNdiNames;
	QMap<QString, bool> cameraMuted;
};

class AppSettingsStore {
public:
	static QString configFilePath();
	static QString logsDirectoryPath();

	static BridgeSettings load();
	static void save(const BridgeSettings &s);

	static bool isStartWithSystemEnabled();
	static bool setStartWithSystemEnabled(bool enabled);
};

} // namespace bridge::ui
