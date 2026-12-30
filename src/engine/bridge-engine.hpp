/* CamStream Bridge — motor desacoplado da UI (zero dependencia Qt).
 * Roda descoberta, conexao Link, decode, saida NDI e polling Corte/vMix
 * em threads proprias; a UI le apenas snapshots imutaveis (0 ms na midia). */
#pragma once

#include <camstream/clock.hpp>
#include <camstream/discovery.hpp>
#include <camstream/link-connection.hpp>
#include <camstream/protocol.hpp>
#include <camstream/status.hpp>

#include "../media/audio-decoder.hpp"
#include "../media/video-decoder.hpp"
#ifdef CAMSTREAM_ENABLE_NDI
#include "../outputs/ndi/ndi-output.hpp"
#endif

#include <atomic>
#include <cmath>
#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace bridge {

enum class OverallStatus {
	Waiting,  // AGUARDANDO (ambar): NDI publicado, sem transmissao ativa
	OnAir,    // NO AR (verde): camera transmitindo e consumida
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
	std::string fullNdiName; // ex.: DAVID-EVE (CamStream Bridge)

	bool isPrimary = false;
	bool connected = false;
	bool streaming = false;
	bool placeholderOnAir = false;

	int width = 0;
	int height = 0;
	int fps = 0;
	int estimatedLatencyMs = -1;

	float audioDb = -60.0f;
	float audioPeakLinear = 0.0f;
	bool audioMuted = false;

	int batteryPct = -1;
	bool charging = false;
	int batteryTempTenthsC = -9999;
	int thermalStatus = -1;
	std::string lens;
	bool hasStatus = false;

	camstream::protocol::TallyState tallyState = camstream::protocol::TallyState::Standby;
	TallySource tallySource = TallySource::None;
	bool switcherControllingTally = false;
	int ndiConnections = 0;
};

struct EngineSnapshot {
	OverallStatus overallStatus = OverallStatus::Waiting;
	bool running = false;
	bool ndiAvailable = false;
	int ndiConnections = 0;
	std::string computerName;
	std::string ndiSourceName = "CamStream Bridge";
	TallyMode tallyMode = TallyMode::Auto;
	float audioGainDb = 18.0f;
	bool audioMuted = false;
	bool autoReconnect = true;
	std::string logDir;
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
	std::string logDir;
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

	void setManualTally(camstream::protocol::TallyState state);
	void setTallyMode(TallyMode mode);
	void setAudioGainDb(float db);
	void setAudioMuted(bool muted);
	void setAutoReconnect(bool enabled);
	void setNdiSourceName(const std::string &name);
	void selectDeviceById(const std::string &deviceId);
	void addManualDevice(const std::string &ip, std::uint16_t port);

private:
	void workerLoop();
	void appendLog(const std::string &msg);
	void initLogFile(const std::string &logDir);
	void closeLogFile();
	void applyTallyToLink(camstream::protocol::TallyState state,
			      TallySource source);
	void startNdiLocked(const std::string &sourceName);
	static std::string detectComputerName();
#ifdef _WIN32
	int pollCorteTally(const std::string &sourceName);
#endif

	EngineOptions options_;
	std::atomic<bool> running_{false};
	std::thread workerThread_;

	camstream::ClockSync clock_;
	bridge::VideoDecoder video_;
	bridge::AudioDecoder audio_;
	camstream::LinkConnection link_;
	camstream::LinkConnection::Callbacks linkCb_;
	camstream::LinkConnection::Options linkOpt_;
#ifdef CAMSTREAM_ENABLE_NDI
	bridge::ndi::Output ndi_;
	std::mutex ndiLifecycleMutex_;
#endif
	std::mutex mediaMutex_;

	// Estado de leitura rapida pela UI (nunca segurado durante I/O ou decode).
	mutable std::mutex stateMutex_;
	std::string computerName_;
	std::string ndiSourceName_ = "CamStream Bridge";
	std::string activeDeviceId_;
	std::string activeDeviceName_;
	std::string activeDeviceIp_;
	std::uint16_t activeDevicePort_ = 0;
	int activeWidth_ = 0;
	int activeHeight_ = 0;
	camstream::PhoneStatus phoneStatus_;
	std::deque<std::string> logRing_;
	std::string logDir_;
	std::string currentLogFilePath_;
	std::FILE *logFile_ = nullptr;

	std::atomic<bool> ndiAvailable_{false};
	std::atomic<bool> decodePaused_{false};
	std::atomic<bool> linkStarted_{false};
	std::atomic<bool> autoReconnect_{true};
	std::atomic<bool> hadVideoInSession_{false};
	std::atomic<bool> placeholderOnAir_{false};
	std::atomic<long long> lastFrameMs_{0};
	std::atomic<long> videoFrames_{0};
	std::atomic<long> videoDisplayed_{0};
	std::atomic<long> audioPackets_{0};
	std::atomic<long> placeholders_{0};
	std::atomic<int> currentFps_{0};
	std::atomic<float> audioGainDb_{18.0f};
	std::atomic<bool> audioMuted_{false};
	std::atomic<float> audioPeakSmoothed_{0.0f};
	std::atomic<int> tallyMode_{static_cast<int>(TallyMode::Auto)};
	std::atomic<int> tallyState_{
		static_cast<int>(camstream::protocol::TallyState::Standby)};
	std::atomic<int> tallySource_{static_cast<int>(TallySource::None)};
	std::atomic<bool> switcherControllingTally_{false};
	std::atomic<int> lastAutoTally_{-1};
};

} // namespace bridge
