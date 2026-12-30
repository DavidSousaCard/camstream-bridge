/* CamStream Bridge — implementacao do motor desacoplado da UI. */
#include "bridge-engine.hpp"
#include "diag-archive.hpp"

#include "../media/placeholder-art.hpp"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <windows.h>
#else
#include <unistd.h>
#endif

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace bridge {

namespace {

constexpr std::size_t kMaxLogLines = 300;

long long nowSteadyMs()
{
	return std::chrono::duration_cast<std::chrono::milliseconds>(
		       std::chrono::steady_clock::now().time_since_epoch())
		.count();
}

std::string timestampPrefix()
{
	const auto now = std::chrono::system_clock::now();
	const std::time_t tt = std::chrono::system_clock::to_time_t(now);
	std::tm tmBuf{};
#ifdef _WIN32
	localtime_s(&tmBuf, &tt);
#else
	localtime_r(&tt, &tmBuf);
#endif
	char buf[16];
	std::snprintf(buf, sizeof(buf), "%02d:%02d:%02d", tmBuf.tm_hour,
		      tmBuf.tm_min, tmBuf.tm_sec);
	return buf;
}

std::string dateStamp()
{
	const auto now = std::chrono::system_clock::now();
	const std::time_t tt = std::chrono::system_clock::to_time_t(now);
	std::tm tmBuf{};
#ifdef _WIN32
	localtime_s(&tmBuf, &tt);
#else
	localtime_r(&tt, &tmBuf);
#endif
	char buf[32];
	std::snprintf(buf, sizeof(buf), "%04d%02d%02d", tmBuf.tm_year + 1900,
		      tmBuf.tm_mon + 1, tmBuf.tm_mday);
	return buf;
}

const char *tallyName(camstream::protocol::TallyState s)
{
	switch (s) {
	case camstream::protocol::TallyState::Program:
		return "program";
	case camstream::protocol::TallyState::Preview:
		return "preview";
	default:
		return "standby";
	}
}

} // namespace

BridgeEngine::BridgeEngine()
	: video_([this](const std::string &m) { appendLog(m); }),
	  audio_([this](const std::string &m) { appendLog(m); })
{
	computerName_ = detectComputerName();
}

BridgeEngine::~BridgeEngine()
{
	stop();
}

std::string BridgeEngine::detectComputerName()
{
#ifdef _WIN32
	char buf[MAX_COMPUTERNAME_LENGTH + 1] = {};
	DWORD sz = MAX_COMPUTERNAME_LENGTH + 1;
	if (GetComputerNameA(buf, &sz) && sz > 0)
		return std::string(buf, sz);
	return "WINDOWS";
#else
	char buf[256] = {};
	if (gethostname(buf, sizeof(buf) - 1) == 0 && buf[0] != '\0')
		return std::string(buf);
	return "LINUX";
#endif
}

void BridgeEngine::initLogFile(const std::string &logDir)
{
	std::lock_guard<std::mutex> lock(stateMutex_);
	if (logFile_) {
		std::fclose(logFile_);
		logFile_ = nullptr;
	}
	logDir_ = logDir;
	currentLogFilePath_.clear();
	if (logDir.empty())
		return;

	std::error_code ec;
	namespace fs = std::filesystem;
	const fs::path baseDir = fs::u8path(logDir);
	fs::create_directories(baseDir, ec);
	if (ec)
		return;

	// Mantem no maximo os 7 arquivos de log mais recentes.
	std::vector<fs::path> existing;
	for (const auto &entry : fs::directory_iterator(baseDir, ec)) {
		if (!entry.is_regular_file())
			continue;
		const auto name = entry.path().filename().string();
		if (name.rfind("bridge-", 0) == 0 &&
		    entry.path().extension() == ".log") {
			existing.push_back(entry.path());
		}
	}
	std::sort(existing.begin(), existing.end());
	while (existing.size() > 7) {
		fs::remove(existing.front(), ec);
		existing.erase(existing.begin());
	}

	const fs::path logPath =
		baseDir / ("bridge-" + dateStamp() + ".log");
	currentLogFilePath_ = logPath.u8string();
#ifdef _WIN32
	logFile_ = _wfopen(logPath.c_str(), L"a");
#else
	logFile_ = std::fopen(logPath.c_str(), "a");
#endif
}

void BridgeEngine::closeLogFile()
{
	std::lock_guard<std::mutex> lock(stateMutex_);
	if (logFile_) {
		std::fflush(logFile_);
		std::fclose(logFile_);
		logFile_ = nullptr;
	}
}

void BridgeEngine::appendLog(const std::string &msg)
{
	const std::string line = "[" + timestampPrefix() + "] " + msg;
	std::fprintf(stderr, "[bridge] %s\n", line.c_str());
	std::lock_guard<std::mutex> lock(stateMutex_);
	logRing_.push_back(line);
	while (logRing_.size() > kMaxLogLines)
		logRing_.pop_front();
	if (logFile_) {
		std::fprintf(logFile_, "%s\n", line.c_str());
		std::fflush(logFile_);
	}
}

void BridgeEngine::start(const EngineOptions &options)
{
	if (running_.exchange(true))
		return;

	options_ = options;
	initLogFile(options.logDir);
	{
		std::lock_guard<std::mutex> lock(stateMutex_);
		ndiSourceName_ = options.ndiSourceName.empty()
					 ? "CamStream Bridge"
					 : options.ndiSourceName;
	}
	audioGainDb_.store(std::clamp(options.audioGainDb, -12.0f, 30.0f));
	audioMuted_.store(options.audioMuted);
	autoReconnect_.store(options.autoReconnect);
	tallyMode_.store(static_cast<int>(options.tallyMode));
	tallyState_.store(static_cast<int>(camstream::protocol::TallyState::Standby));
	tallySource_.store(static_cast<int>(TallySource::None));
	switcherControllingTally_.store(false);
	lastAutoTally_.store(-1);
	linkStarted_.store(false);
	hadVideoInSession_.store(false);
	placeholderOnAir_.store(false);
	lastFrameMs_.store(0);
	videoFrames_.store(0);
	videoDisplayed_.store(0);
	audioPackets_.store(0);
	placeholders_.store(0);
	currentFps_.store(0);

	auto &discovery = camstream::Discovery::instance();
	discovery.setLogger([this](const std::string &m) { appendLog(m); });
	discovery.start();
	if (!options.manualIp.empty()) {
		discovery.addManualDevice(options.manualIp, options.manualPort,
					  "Manual");
	}

	linkOpt_ = camstream::LinkConnection::Options{};
	linkOpt_.hello.client = "camstream-bridge";
	linkOpt_.hello.maxWidth = bridge::kCanvasW;
	linkOpt_.hello.maxHeight = bridge::kCanvasH;
	linkOpt_.rcvBufBytes = 256 * 1024;
	linkOpt_.noBytesTimeoutMs = 2000;
	linkOpt_.backoffMaxSec = 3;
	linkOpt_.gradedDelay = true;
	linkOpt_.rstOnReconnect = true;

	linkCb_ = camstream::LinkConnection::Callbacks{};
	linkCb_.onLog = [this](const std::string &m) { appendLog(m); };
	linkCb_.onStateChanged = [this](bool connected) {
		appendLog(connected ? "Link: conectado ao celular"
				    : "Link: desconectado (aguardando reconexao)");
		if (!connected) {
			audioPeakSmoothed_.store(0.0f);
		}
	};
	linkCb_.onPlaceholder = [this] {
		placeholders_++;
		placeholderOnAir_.store(true);
#ifdef CAMSTREAM_ENABLE_NDI
		if (ndi_.running())
			ndi_.sendVideo(bridge::makePlaceholderArt(nowSteadyMs()),
				       30, 1);
#endif
	};
	linkCb_.onVideoConfig = [this](const std::vector<std::uint8_t> &cfg,
				       std::uint64_t,
				       camstream::protocol::CodecId codec) {
		std::lock_guard<std::mutex> lock(mediaMutex_);
		video_.setConfig(cfg, static_cast<int>(codec));
	};
	linkCb_.onVideoFrame = [this](const std::vector<std::uint8_t> &frame,
				      std::uint64_t ptsUs, bool keyframe,
				      camstream::protocol::CodecId) {
		videoFrames_++;
		if (decodePaused_.load())
			return;
		std::lock_guard<std::mutex> lock(mediaMutex_);
		video_.decode(
			frame, static_cast<std::int64_t>(ptsUs), keyframe, true,
			[this](const bridge::Nv12Frame &canvas) {
				videoDisplayed_++;
				hadVideoInSession_.store(true);
				placeholderOnAir_.store(false);
				lastFrameMs_.store(nowSteadyMs());
#ifdef CAMSTREAM_ENABLE_NDI
				if (ndi_.running())
					ndi_.sendVideo(canvas, 30, 1);
#endif
			});
	};
	linkCb_.onAudioConfig = [this](const std::vector<std::uint8_t> &,
				       std::uint64_t,
				       camstream::protocol::CodecId codec) {
		appendLog("audio: config recebida, codec " +
			  std::to_string(static_cast<int>(codec)));
	};
	linkCb_.onAudioFrame = [this](const std::vector<std::uint8_t> &packet,
				      std::uint64_t,
				      camstream::protocol::CodecId codec) {
		if (codec != camstream::protocol::CodecId::Opus) {
			static std::atomic<bool> logged{false};
			if (!logged.exchange(true))
				appendLog("audio: codec nao-Opus (" +
					  std::to_string(static_cast<int>(codec)) +
					  "), descartando");
			return;
		}
		audioPackets_++;
		std::lock_guard<std::mutex> lock(mediaMutex_);
		const bool ok = audio_.decodeOpus(
			packet, [this](const float *in, int n) {
				static thread_local std::vector<float> gained;
				const std::size_t total =
					static_cast<std::size_t>(n) * 2;
				gained.assign(in, in + total);
				const bool muted = audioMuted_.load();
				const float gainLin =
					muted ? 0.0f
					      : dbToLinearGain(audioGainDb_.load());
				float peak = 0.0f;
				for (float &v : gained) {
					v *= gainLin;
					if (v > 0.99f)
						v = 0.99f;
					else if (v < -0.99f)
						v = -0.99f;
					const float av = v < 0.0f ? -v : v;
					if (av > peak)
						peak = av;
				}
				const float prev = audioPeakSmoothed_.load();
				const float next =
					peak > prev ? peak : (prev * 0.85f + peak * 0.15f);
				audioPeakSmoothed_.store(next);
#ifdef CAMSTREAM_ENABLE_NDI
				if (ndi_.running())
					ndi_.sendAudio(gained.data(), n);
#endif
			});
		if (!ok) {
			static std::atomic<bool> logged{false};
			if (!logged.exchange(true))
				appendLog("audio: decodeOpus falhou");
		}
	};
	linkCb_.onStatus = [this](const std::string &json) {
		camstream::PhoneStatus parsed;
		{
			std::lock_guard<std::mutex> lock(stateMutex_);
			parsed = phoneStatus_;
		}
		if (camstream::parsePhoneStatus(json, parsed)) {
			std::lock_guard<std::mutex> lock(stateMutex_);
			phoneStatus_ = parsed;
		}
	};

#ifdef CAMSTREAM_ENABLE_NDI
	if (options_.enableNdi) {
		std::lock_guard<std::mutex> lock(ndiLifecycleMutex_);
		startNdiLocked(ndiSourceName_);
	}
#endif

	workerThread_ = std::thread(&BridgeEngine::workerLoop, this);
}

void BridgeEngine::startNdiLocked(const std::string &sourceName)
{
#ifdef CAMSTREAM_ENABLE_NDI
	ndi_.stop();
	bridge::ndi::Output::Callbacks ncb;
	ncb.onLog = [this](const std::string &m) { appendLog(m); };
	ncb.onTally = [this](bool program, bool preview) {
		if (static_cast<TallyMode>(tallyMode_.load()) != TallyMode::Auto)
			return;
		const auto st =
			program ? camstream::protocol::TallyState::Program
			: preview ? camstream::protocol::TallyState::Preview
				  : camstream::protocol::TallyState::Standby;
		switcherControllingTally_.store(program || preview);
		applyTallyToLink(st, TallySource::Ndi);
	};
	ncb.onFirstConsumer = [this] {
		decodePaused_.store(false);
		ndi_.sendVideo(bridge::makePlaceholderArt(nowSteadyMs()), 30, 1);
		link_.requestKeyframe();
		appendLog("NDI: primeiro consumidor conectado (placeholder + IDR)");
	};
	const bool ok = ndi_.start(sourceName, ncb);
	ndiAvailable_.store(ok);
	if (!ok) {
		appendLog("NDI indisponivel; instale o runtime em https://ndi.video");
	}
#else
	(void)sourceName;
	ndiAvailable_.store(false);
#endif
}

void BridgeEngine::stop()
{
	if (!running_.exchange(false))
		return;
	if (workerThread_.joinable())
		workerThread_.join();
	link_.disconnect();
#ifdef CAMSTREAM_ENABLE_NDI
	{
		std::lock_guard<std::mutex> lock(ndiLifecycleMutex_);
		ndi_.stop();
	}
#endif
	camstream::Discovery::instance().stop();
	ndiAvailable_.store(false);
	closeLogFile();
}

void BridgeEngine::applyTallyToLink(camstream::protocol::TallyState state,
				    TallySource source)
{
	const int prevState = tallyState_.exchange(static_cast<int>(state));
	tallySource_.store(static_cast<int>(source));
	link_.sendTally(state);
	if (prevState != static_cast<int>(state)) {
		const char *srcLabel =
			source == TallySource::CorteApi ? "Corte/vMix"
			: source == TallySource::Ndi    ? "NDI"
			: source == TallySource::Manual ? "Manual"
							: "Off";
		appendLog(std::string("Tally (") + srcLabel + "): " +
			  tallyName(state));
	}
}

void BridgeEngine::setManualTally(camstream::protocol::TallyState state)
{
	if (static_cast<TallyMode>(tallyMode_.load()) == TallyMode::Off)
		return;
	if (static_cast<TallyMode>(tallyMode_.load()) == TallyMode::Auto &&
	    switcherControllingTally_.load()) {
		return;
	}
	applyTallyToLink(state, TallySource::Manual);
}

void BridgeEngine::setTallyMode(TallyMode mode)
{
	tallyMode_.store(static_cast<int>(mode));
	lastAutoTally_.store(-1);
	if (mode == TallyMode::Off) {
		switcherControllingTally_.store(false);
		applyTallyToLink(camstream::protocol::TallyState::Standby,
				 TallySource::None);
	} else if (mode == TallyMode::Manual) {
		switcherControllingTally_.store(false);
	}
	appendLog(std::string("Modo de tally: ") +
		  (mode == TallyMode::Auto     ? "Automatico"
		   : mode == TallyMode::Manual ? "Manual"
					       : "Desligado"));
}

void BridgeEngine::setAudioGainDb(float db)
{
	audioGainDb_.store(std::clamp(db, -12.0f, 30.0f));
}

void BridgeEngine::setAudioMuted(bool muted)
{
	audioMuted_.store(muted);
}

void BridgeEngine::setAutoReconnect(bool enabled)
{
	autoReconnect_.store(enabled);
	appendLog(std::string("Reconexao automatica: ") +
		  (enabled ? "ligada" : "desligada"));
}

void BridgeEngine::setNdiSourceName(const std::string &name)
{
	const std::string clean = name.empty() ? "CamStream Bridge" : name;
	{
		std::lock_guard<std::mutex> lock(stateMutex_);
		if (ndiSourceName_ == clean)
			return;
		ndiSourceName_ = clean;
	}
	appendLog("Renomeando fonte NDI para: " + clean);
#ifdef CAMSTREAM_ENABLE_NDI
	if (running_.load() && options_.enableNdi) {
		std::lock_guard<std::mutex> lock(ndiLifecycleMutex_);
		startNdiLocked(clean);
	}
#endif
}

void BridgeEngine::selectDeviceById(const std::string &deviceId)
{
	camstream::Device chosen;
	if (!camstream::Discovery::instance().find(deviceId, chosen))
		return;
	{
		std::lock_guard<std::mutex> lock(stateMutex_);
		activeDeviceId_ = chosen.id;
		activeDeviceName_ = chosen.name;
		activeDeviceIp_ = chosen.ip;
		activeDevicePort_ = chosen.linkPort;
		activeWidth_ = chosen.width;
		activeHeight_ = chosen.height;
		phoneStatus_ = camstream::PhoneStatus{};
	}
	hadVideoInSession_.store(false);
	lastFrameMs_.store(0);
	link_.setTarget(chosen.ip, chosen.linkPort, chosen.id, linkCb_, linkOpt_);
	linkStarted_.store(true);
	appendLog("Conectando em " + chosen.name + " (" + chosen.ip + ")");
}

void BridgeEngine::addManualDevice(const std::string &ip, std::uint16_t port)
{
	if (ip.empty())
		return;
	camstream::Discovery::instance().addManualDevice(ip, port, "Manual");
	appendLog("Dispositivo manual adicionado: " + ip + ":" +
		  std::to_string(port));
}

#ifdef _WIN32
int BridgeEngine::pollCorteTally(const std::string &sourceName)
{
	SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
	if (s == INVALID_SOCKET)
		return -1;
	DWORD timeout = 250;
	setsockopt(s, SOL_SOCKET, SO_RCVTIMEO,
		   reinterpret_cast<const char *>(&timeout), sizeof(timeout));
	setsockopt(s, SOL_SOCKET, SO_SNDTIMEO,
		   reinterpret_cast<const char *>(&timeout), sizeof(timeout));
	sockaddr_in addr{};
	addr.sin_family = AF_INET;
	addr.sin_port = htons(8088);
	addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	std::string body;
	if (connect(s, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) == 0) {
		const char *req =
			"GET /api/ HTTP/1.0\r\nHost: 127.0.0.1\r\n\r\n";
		send(s, req, static_cast<int>(std::strlen(req)), 0);
		char buf[4096];
		int n;
		while ((n = recv(s, buf, sizeof(buf), 0)) > 0)
			body.append(buf, static_cast<std::size_t>(n));
	}
	closesocket(s);
	if (body.empty())
		return -1;

	auto tagInt = [&](const char *tag) {
		const std::string open = std::string("<") + tag + ">";
		const auto p = body.find(open);
		if (p == std::string::npos)
			return -1;
		return std::atoi(body.c_str() + p + open.size());
	};

	int myInput = -1;
	std::size_t pos = 0;
	while ((pos = body.find("<input ", pos)) != std::string::npos) {
		const auto end = body.find('>', pos);
		if (end == std::string::npos)
			break;
		const std::string tag = body.substr(pos, end - pos);
		if (tag.find(sourceName) != std::string::npos ||
		    tag.find("CamStream Bridge") != std::string::npos) {
			const auto np = tag.find("number=\"");
			if (np != std::string::npos)
				myInput = std::atoi(tag.c_str() + np + 8);
			break;
		}
		pos = end;
	}
	if (myInput < 0)
		return 0;
	if (tagInt("active") == myInput)
		return 2;
	if (tagInt("preview") == myInput)
		return 1;
	return 0;
}
#endif

void BridgeEngine::workerLoop()
{
#ifdef _WIN32
	WSADATA wsa{};
	const bool wsaOk = (WSAStartup(MAKEWORD(2, 2), &wsa) == 0);
#endif

	auto lastDiscoveryCheck =
		std::chrono::steady_clock::now() - std::chrono::seconds(2);
	auto lastCortePoll = std::chrono::steady_clock::now();
	auto lastStatsTick = std::chrono::steady_clock::now();
	long lastDisplayed = 0;

	appendLog("CamStream Bridge iniciado — aguardando celular na rede/USB");

	while (running_.load()) {
		std::this_thread::sleep_for(std::chrono::milliseconds(100));
		const auto nowTp = std::chrono::steady_clock::now();

		// 1. Auto-conexao no primeiro celular descoberto (Fase 1/2: 1 camera ativa).
		if (autoReconnect_.load() && !linkStarted_.load() &&
		    nowTp - lastDiscoveryCheck >= std::chrono::seconds(1)) {
			lastDiscoveryCheck = nowTp;
			const auto devs =
				camstream::Discovery::instance().devices();
			for (const auto &d : devs) {
				if (options_.preferredDeviceName.empty() ||
				    d.name.find(options_.preferredDeviceName) !=
					    std::string::npos) {
					selectDeviceById(d.id);
					break;
				}
			}
		}

		// 2. Tally automatico via API XML do Corte/vMix/SMIX (porta 8088).
#ifdef _WIN32
		if (wsaOk &&
		    static_cast<TallyMode>(tallyMode_.load()) == TallyMode::Auto &&
		    nowTp - lastCortePoll >= std::chrono::milliseconds(250)) {
			lastCortePoll = nowTp;
			std::string srcName;
			{
				std::lock_guard<std::mutex> lock(stateMutex_);
				srcName = ndiSourceName_;
			}
			const int t = pollCorteTally(srcName);
			if (t >= 0) {
				switcherControllingTally_.store(true);
				if (t != lastAutoTally_.load()) {
					lastAutoTally_.store(t);
					const auto ts =
						t == 2 ? camstream::protocol::
								 TallyState::Program
						: t == 1 ? camstream::protocol::
								   TallyState::Preview
							 : camstream::protocol::
								   TallyState::Standby;
					applyTallyToLink(ts, TallySource::CorteApi);
				}
			} else if (static_cast<TallySource>(tallySource_.load()) ==
				   TallySource::CorteApi) {
				switcherControllingTally_.store(false);
			}
		}
#endif

		// 3. Reenvio continuo do placeholder animado a 10 fps quando sem video ha >500 ms.
#ifdef CAMSTREAM_ENABLE_NDI
		if (ndi_.running()) {
			const int conns = ndi_.connections();
			decodePaused_.store(conns == 0);
			const long long nowMs = nowSteadyMs();
			const long long lastMs = lastFrameMs_.load();
			const bool stale = (lastMs == 0) || (nowMs - lastMs > 500);
			placeholderOnAir_.store(stale);
			if (conns > 0 && stale) {
				ndi_.sendVideo(bridge::makePlaceholderArt(nowMs),
					       30, 1);
			}
			if (audioPackets_.load() == 0) {
				ndi_.sendSilence(480); // 10ms @48kHz
			}
		}
#endif

		// 4. Estatisticas 1x/s e decaimento suave do medidor de audio quando sem audio.
		if (nowTp - lastStatsTick >= std::chrono::seconds(1)) {
			lastStatsTick = nowTp;
			const long disp = videoDisplayed_.load();
			currentFps_.store(static_cast<int>(disp - lastDisplayed));
			lastDisplayed = disp;
			audio_.updateCompensation(60.0, clock_.skewPpm());
			if (!link_.connected()) {
				audioPeakSmoothed_.store(
					audioPeakSmoothed_.load() * 0.5f);
			}
		}
	}

#ifdef _WIN32
	if (wsaOk)
		WSACleanup();
#endif
}

EngineSnapshot BridgeEngine::snapshot() const
{
	EngineSnapshot snap;
	snap.running = running_.load();
	snap.ndiAvailable = ndiAvailable_.load();
#ifdef CAMSTREAM_ENABLE_NDI
	snap.ndiConnections = ndi_.running() ? ndi_.connections() : 0;
#endif
	snap.tallyMode = static_cast<TallyMode>(tallyMode_.load());
	snap.audioGainDb = audioGainDb_.load();
	snap.audioMuted = audioMuted_.load();
	snap.autoReconnect = autoReconnect_.load();

	std::string activeId;
	std::string activeName;
	std::string activeIp;
	std::uint16_t activePort = 0;
	int activeW = 0;
	int activeH = 0;
	camstream::PhoneStatus status;
	{
		std::lock_guard<std::mutex> lock(stateMutex_);
		snap.computerName = computerName_;
		snap.ndiSourceName = ndiSourceName_;
		snap.logDir = logDir_;
		activeId = activeDeviceId_;
		activeName = activeDeviceName_;
		activeIp = activeDeviceIp_;
		activePort = activeDevicePort_;
		activeW = activeWidth_;
		activeH = activeHeight_;
		status = phoneStatus_;
		snap.recentLogs.assign(logRing_.begin(), logRing_.end());
	}

	const std::string fullNdi =
		snap.computerName + " (" + snap.ndiSourceName + ")";
	const long long nowMs = nowSteadyMs();
	const long long lastMs = lastFrameMs_.load();
	const bool activeVideoNow =
		link_.connected() && lastMs > 0 && (nowMs - lastMs <= 1200);
	const bool phOnAir = placeholderOnAir_.load();

	snap.overallStatus = computeOverallStatus(
		activeVideoNow, hadVideoInSession_.load(), phOnAir,
		snap.ndiConnections);

	const auto discovered = camstream::Discovery::instance().devices();
	bool includedActive = false;

	for (const auto &d : discovered) {
		CameraSnapshot c;
		c.id = d.id;
		c.name = d.name.empty() ? d.ip : d.name;
		c.ip = d.ip;
		c.linkPort = d.linkPort;
		c.width = d.width;
		c.height = d.height;
		c.fps = d.fps;
		c.ndiSourceName = snap.ndiSourceName;
		c.fullNdiName = fullNdi;
		c.ndiConnections = snap.ndiConnections;

		if (!activeId.empty() && d.id == activeId) {
			includedActive = true;
			c.isPrimary = true;
			c.connected = link_.connected();
			c.streaming = activeVideoNow;
			c.placeholderOnAir = phOnAir;
			c.fps = activeVideoNow ? currentFps_.load() : 0;
			if (c.width <= 0)
				c.width = bridge::kCanvasW;
			if (c.height <= 0)
				c.height = bridge::kCanvasH;
			c.estimatedLatencyMs = activeVideoNow ? 225 : -1;
			c.audioPeakLinear = audioPeakSmoothed_.load();
			c.audioDb = linearPeakToDb(c.audioPeakLinear);
			c.audioMuted = snap.audioMuted;
			c.tallyState = static_cast<camstream::protocol::TallyState>(
				tallyState_.load());
			c.tallySource = static_cast<TallySource>(tallySource_.load());
			c.switcherControllingTally = switcherControllingTally_.load();
			if (status.hasStatus) {
				if (!status.cameraName.empty())
					c.name = status.cameraName;
				c.batteryPct = status.batteryPct;
				c.charging = status.charging;
				c.batteryTempTenthsC = status.batteryTempTenthsC;
				c.thermalStatus = status.thermalStatus;
				c.lens = status.lens;
				c.hasStatus = true;
			}
		}
		snap.cameras.push_back(std::move(c));
	}

	// Se o celular ativo sumiu temporariamente do UDP (queda de Wi-Fi),
	// mantem o cartao visivel indicando reconexao / placeholder no ar.
	if (!activeId.empty() && !includedActive) {
		CameraSnapshot c;
		c.id = activeId;
		c.name = !status.cameraName.empty() ? status.cameraName
			 : !activeName.empty()      ? activeName
						    : activeIp;
		c.ip = activeIp;
		c.linkPort = activePort;
		c.width = activeW > 0 ? activeW : bridge::kCanvasW;
		c.height = activeH > 0 ? activeH : bridge::kCanvasH;
		c.fps = activeVideoNow ? currentFps_.load() : 0;
		c.ndiSourceName = snap.ndiSourceName;
		c.fullNdiName = fullNdi;
		c.isPrimary = true;
		c.connected = link_.connected();
		c.streaming = activeVideoNow;
		c.placeholderOnAir = phOnAir;
		c.estimatedLatencyMs = activeVideoNow ? 225 : -1;
		c.audioPeakLinear = audioPeakSmoothed_.load();
		c.audioDb = linearPeakToDb(c.audioPeakLinear);
		c.audioMuted = snap.audioMuted;
		c.tallyState = static_cast<camstream::protocol::TallyState>(
			tallyState_.load());
		c.tallySource = static_cast<TallySource>(tallySource_.load());
		c.switcherControllingTally = switcherControllingTally_.load();
		c.ndiConnections = snap.ndiConnections;
		if (status.hasStatus) {
			c.batteryPct = status.batteryPct;
			c.charging = status.charging;
			c.batteryTempTenthsC = status.batteryTempTenthsC;
			c.thermalStatus = status.thermalStatus;
			c.lens = status.lens;
			c.hasStatus = true;
		}
		snap.cameras.insert(snap.cameras.begin(), std::move(c));
	}

	return snap;
}

std::string BridgeEngine::exportDiagnosticText() const
{
	const auto s = snapshot();
	std::ostringstream out;
	out << "CamStream Bridge — Relatorio de Diagnostico\n";
	out << "Computador: " << s.computerName << "\n";
	out << "Fonte NDI: " << s.computerName << " (" << s.ndiSourceName << ")\n";
	out << "NDI disponivel: " << (s.ndiAvailable ? "sim" : "nao")
	    << " | Conexoes NDI: " << s.ndiConnections << "\n";
	out << "Ganho audio: " << s.audioGainDb << " dB | Mute: "
	    << (s.audioMuted ? "sim" : "nao") << "\n";
	out << "Cameras detectadas: " << s.cameras.size() << "\n";
	for (const auto &c : s.cameras) {
		out << "  - " << c.name << " (" << c.ip << ":" << c.linkPort << ")"
		    << " conectado=" << (c.connected ? 1 : 0)
		    << " streaming=" << (c.streaming ? 1 : 0)
		    << " fps=" << c.fps
		    << " audioDb=" << c.audioDb
		    << " bat=" << c.batteryPct << "%"
		    << " temp=" << (c.batteryTempTenthsC > -9000 ? (c.batteryTempTenthsC / 10.0) : -1.0) << "C\n";
	}
	out << "\n--- Log recente ---\n";
	for (const auto &line : s.recentLogs)
		out << line << "\n";
	return out.str();
}

bool BridgeEngine::exportDiagnosticZip(const std::string &zipPath) const
{
	std::vector<ZipEntry> entries;
	entries.push_back(ZipEntry{"diagnostico.txt", exportDiagnosticText()});

	std::string logDirCopy;
	{
		std::lock_guard<std::mutex> lock(stateMutex_);
		logDirCopy = logDir_;
		if (logFile_)
			std::fflush(logFile_);
	}

	if (!logDirCopy.empty()) {
		namespace fs = std::filesystem;
		std::error_code ec;
		std::vector<fs::path> logFiles;
		for (const auto &entry :
		     fs::directory_iterator(fs::u8path(logDirCopy), ec)) {
			if (entry.is_regular_file() &&
			    entry.path().extension() == ".log") {
				logFiles.push_back(entry.path());
			}
		}
		std::sort(logFiles.begin(), logFiles.end());
		const std::size_t startIdx =
			logFiles.size() > 3 ? logFiles.size() - 3 : 0;
		for (std::size_t i = startIdx; i < logFiles.size(); ++i) {
			std::ifstream in(logFiles[i], std::ios::binary);
			if (!in.is_open())
				continue;
			std::string content((std::istreambuf_iterator<char>(in)),
					    std::istreambuf_iterator<char>());
			entries.push_back(ZipEntry{
				"logs/" + logFiles[i].filename().string(),
				std::move(content)});
		}
	}

	return writeZipArchiveToFile(zipPath, entries);
}

} // namespace bridge
