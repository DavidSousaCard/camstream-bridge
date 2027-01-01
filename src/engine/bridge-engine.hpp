/* CamStream Bridge — motor multicamera desacoplado da UI (zero dependencia Qt).
 * Cada celular descoberto ganha uma sessao propria (LinkConnection + VideoDecoder
 * + AudioDecoder + Output NDI + Tally independente), sem contendedor de mutex
 * entre cameras; a UI le apenas snapshots imutaveis a 5 Hz (0 ms na midia). */
#pragma once

#include <camstream/clock.hpp>
#include <camstream/discovery.hpp>
#include <camstream/link-connection.hpp>
#include <camstream/protocol.hpp>
#include <camstream/status.hpp>

#include "../media/audio-decoder.hpp"
#include "../media/video-decoder.hpp"
#include "../outputs/srt/srt-output.hpp"
#include "../outputs/vcam/vcam-output.hpp"
#include "corte-tally.hpp"
#ifdef CAMSTREAM_ENABLE_NDI
#include "../outputs/ndi/ndi-output.hpp"
#endif

#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace bridge {

enum class OverallStatus {
	Waiting,  // AGUARDANDO (ambar): NDI publicado, sem transmissao ativa
	OnAir,    // NO AR (verde): pelo menos uma camera transmitindo e consumida
	NoSignal, // SEM SINAL (vermelho): transmissao caiu / placeholder no ar apos queda
};

enum class TallyMode {
	Auto,   // Automatico (Corte/vMix/SMIX API 8088 + NDI nativo)
	Manual, // Botoes manuais na UI / bandeja
	Off,    // Desligado (sempre standby)
};

enum class TallySource {
	None,
	Manual,
	CorteApi,
	Ndi,
};

struct CameraSnapshot {
	std::string id;
	std::string name;
	std::string ip;
	std::uint16_t linkPort = 0;
	std::string ndiSourceName;
	std::string fullNdiName; // ex.: DAVID-EVE (CamStream - S23 Ultra)

	bool isPrimary = false; // mantido p/ compatibilidade (primeira camera ativa)
	bool enabled = true;    // liga/desliga individual no cartao
	bool connected = false;
	bool authRejected = false;
	bool streaming = false;
	bool placeholderOnAir = false;
	bool ndiAvailable = false;

	int width = 0;
	int height = 0;
	int fps = 0;
	int estimatedLatencyMs = -1;

	float audioDb = -60.0f;
	float audioPeakLinear = 0.0f;
	bool audioMuted = false; // efetivo (individual ou global)
	bool cameraMuted = false; // mute individual desta camera

	int batteryPct = -1;
	bool charging = false;
	int batteryTempTenthsC = -9999;
	int thermalStatus = -1;
	std::string lens;
	bool remoteEnabled = false;
	bool phoneStreaming = false;
	bool blackoutActive = false;
	bool hasStatus = false;

	// Miniatura leve (160x90 RGB24 @5 fps) — 0 ms no pipeline NDI.
	int thumbWidth = 0;
	int thumbHeight = 0;
	std::uint64_t thumbSeq = 0;
	std::vector<std::uint8_t> thumbRgb;

	camstream::protocol::TallyState tallyState =
		camstream::protocol::TallyState::Standby;
	TallySource tallySource = TallySource::None;
	bool switcherControllingTally = false;
	int ndiConnections = 0;
};

struct EngineSnapshot {
	OverallStatus overallStatus = OverallStatus::Waiting;
	bool running = false;
	bool ndiAvailable = false;
	bool hasActiveVideo = false;
	int ndiConnections = 0;
	int activeCameraCount = 0;
	std::string computerName;
	std::string ndiSourceName = "CamStream Bridge";
	TallyMode tallyMode = TallyMode::Auto;
	float audioGainDb = 18.0f;
	bool audioMuted = false;
	bool autoReconnect = true;
	bool showPreviewThumbnails = true;
	std::string logDir;
	srt::Status srtStatus;
	vcam::Status vcamStatus;
	std::string vcamCameraId;
	std::vector<CameraSnapshot> cameras;
	std::vector<std::string> recentLogs;
};

struct EngineOptions {
	std::string preferredDeviceName;
	std::string manualIp;
	std::uint16_t manualPort = camstream::protocol::kLinkPort;
	std::string ndiSourceName = "CamStream Bridge";
	bool enableNdi = true;
	TallyMode tallyMode = TallyMode::Auto;
	float audioGainDb = 18.0f;
	bool audioMuted = false;
	bool autoReconnect = true;
	bool showPreviewThumbnails = true;
	srt::Config srt;
	bool vcamEnabled = false;
	std::string vcamCameraId;
	std::string lanPin;
	std::string logDir;
	// Overrides persistidos por deviceId (Fase 3 multicamera)
	std::map<std::string, std::string> cameraNdiNames;
	std::map<std::string, bool> cameraMuted;
};

// Funcoes puras testaveis em bridge-tests (sem rede/UI).
inline float linearPeakToDb(float peak)
{
	if (!(peak > 1e-4f))
		return -60.0f;
	const float db = 20.0f * std::log10(peak);
	return db < -60.0f ? -60.0f : (db > 0.0f ? 0.0f : db);
}

inline float dbToLinearGain(float db)
{
	const float clamped = db < -12.0f ? -12.0f : (db > 30.0f ? 30.0f : db);
	return std::pow(10.0f, clamped / 20.0f);
}

inline OverallStatus computeOverallStatus(bool hasActiveVideo,
					  bool hadVideoPreviously,
					  bool placeholderOnAir,
					  int ndiConnections)
{
	if (hasActiveVideo && ndiConnections > 0)
		return OverallStatus::OnAir;
	if (hadVideoPreviously && placeholderOnAir)
		return OverallStatus::NoSignal;
	return OverallStatus::Waiting;
}

inline std::string buildDefaultCameraNdiName(const std::string &basePrefix,
					     const std::string &deviceName)
{
	std::string dev = deviceName;
	while (!dev.empty() && (dev.front() == ' ' || dev.front() == '\t'))
		dev.erase(dev.begin());
	while (!dev.empty() && (dev.back() == ' ' || dev.back() == '\t'))
		dev.pop_back();

	const std::string prefix =
		basePrefix.empty() ? "CamStream Bridge" : basePrefix;
	if (dev.empty() || dev == "Manual")
		return prefix;

	// Evita duplicar "CamStream - CamStream ..." caso o celular ja tenha o prefixo.
	if (dev.find("CamStream") != std::string::npos)
		return dev;

	if (prefix == "CamStream Bridge")
		return "CamStream - " + dev;
	return prefix + " - " + dev;
}

struct CameraSession;

class BridgeEngine {
public:
	BridgeEngine();
	~BridgeEngine();

	BridgeEngine(const BridgeEngine &) = delete;
	BridgeEngine &operator=(const BridgeEngine &) = delete;

	void start(const EngineOptions &options);
	void stop();
	bool running() const { return running_.load(); }

	EngineSnapshot snapshot() const;
	std::string exportDiagnosticText() const;
	bool exportDiagnosticZip(const std::string &zipPath) const;

	// Controles globais
	void setManualTally(camstream::protocol::TallyState state);
	void setTallyMode(TallyMode mode);
	void setAudioGainDb(float db);
	void setAudioMuted(bool muted);
	void setAutoReconnect(bool enabled);
	void setShowPreviewThumbnails(bool enabled);
	void setSrtConfig(const srt::Config &cfg);
	void setVcamEnabled(bool enabled);
	void setVcamCameraId(const std::string &deviceId);
	void setLanPin(const std::string &pin);
	void setNdiSourceName(const std::string &name);
	void selectDeviceById(const std::string &deviceId);
	void addManualDevice(const std::string &ip, std::uint16_t port);

	// Controles por camera (Fase 3 multicamera)
	void setCameraManualTally(const std::string &deviceId,
				  camstream::protocol::TallyState state);
	void setCameraAudioMuted(const std::string &deviceId, bool muted);
	void setCameraEnabled(const std::string &deviceId, bool enabled);
	void setCameraNdiName(const std::string &deviceId,
			      const std::string &name);
	bool sendCameraConfigCommand(const std::string &deviceId,
				     const std::string &jsonCmd);

private:
	void workerLoop();
	void appendLog(const std::string &msg);
	void initLogFile(const std::string &logDir);
	void closeLogFile();

	std::shared_ptr<CameraSession>
	ensureSessionForDevice(const camstream::Device &dev, bool autoConnect);
	void startSessionPipeline(const std::shared_ptr<CameraSession> &s);
	void stopSessionPipeline(const std::shared_ptr<CameraSession> &s);
	void startSessionNdi(const std::shared_ptr<CameraSession> &s);
	void applyTallyToSession(const std::shared_ptr<CameraSession> &s,
				 camstream::protocol::TallyState state,
				 TallySource source);
	std::vector<std::string>
	collectTakenNdiNamesLocked(const std::string &excludeDeviceId) const;
	std::shared_ptr<CameraSession>
	findSession(const std::string &deviceId) const;

	static std::string detectComputerName();
#ifdef _WIN32
	static std::string fetchCorteApiXml();
#endif

	EngineOptions options_;
	std::atomic<bool> running_{false};
	std::thread workerThread_;

	// Sessoes independentes por celular (chave = deviceId).
	mutable std::mutex sessionsMutex_;
	std::vector<std::shared_ptr<CameraSession>> sessions_;

#ifdef CAMSTREAM_ENABLE_NDI
	std::atomic<bool> ndiRuntimeKnownAvailable_{false};
#endif

	// Estado global leve + overrides + logs.
	mutable std::mutex stateMutex_;
	std::string computerName_;
	std::string ndiSourceName_ = "CamStream Bridge";
	std::string lanPin_;
	std::map<std::string, std::string> customNdiNames_;
	std::map<std::string, bool> customMuted_;
	std::deque<std::string> logRing_;
	std::string logDir_;
	std::string currentLogFilePath_;
	std::FILE *logFile_ = nullptr;

	std::atomic<bool> autoReconnect_{true};
	std::atomic<bool> showPreviewThumbnails_{true};
	std::atomic<float> audioGainDb_{18.0f};
	std::atomic<bool> audioMuted_{false};
	std::atomic<int> tallyMode_{static_cast<int>(TallyMode::Auto)};
	std::unique_ptr<srt::Output> srt_;
	std::unique_ptr<vcam::Output> vcam_;
	std::string vcamCameraId_;
};

} // namespace bridge
