/* CamStream Bridge — implementacao do motor multicamera desacoplado da UI. */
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

constexpr std::size_t kMaxLogLines = 400;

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

struct CameraSession {
	explicit CameraSession(std::function<void(const std::string &)> logger)
		: video(logger), audio(logger)
	{
	}

	std::string id;

	// Metadados rapidos (nunca segurado durante I/O ou decode).
	mutable std::mutex metaMutex;
	std::string discoveredName;
	std::string ip;
	std::uint16_t linkPort = 0;
	int width = 0;
	int height = 0;
	std::string ndiSourceName;
	camstream::PhoneStatus phoneStatus;
	std::string lastCorteMismatchSummary;
	std::vector<std::uint8_t> thumbRgb;
	int thumbWidth = 0;
	int thumbHeight = 0;
	std::uint64_t thumbSeq = 0;

	// Pipeline isolado desta camera (zero contencao entre celulares).
	camstream::ClockSync clock;
	bridge::VideoDecoder video;
	bridge::AudioDecoder audio;
	camstream::LinkConnection link;
	camstream::LinkConnection::Callbacks linkCb;
	camstream::LinkConnection::Options linkOpt;
	std::mutex mediaMutex;
#ifdef CAMSTREAM_ENABLE_NDI
	bridge::ndi::Output ndi;
	std::mutex ndiLifecycleMutex;
#endif

	std::atomic<bool> enabled{true};
	std::atomic<bool> linkStarted{false};
	std::atomic<bool> ndiAvailable{false};
	std::atomic<bool> hadVideoInSession{false};
	std::atomic<bool> authRejected{false};
	std::atomic<bool> placeholderOnAir{false};
	std::atomic<bool> audioMuted{false};
	std::atomic<long long> lastFrameMs{0};
	std::atomic<long long> lastThumbMs{0};
	std::atomic<long long> lastPlaceholderSendMs{0};
	std::atomic<long long> lastSeenMs{0};
	std::atomic<long> videoFrames{0};
	std::atomic<long> lastRxVideoForWatchdog{0};
	std::atomic<int> stalledVideoTicks{0};
	std::atomic<long> videoDisplayed{0};
	std::atomic<long> lastDisplayedForFps{0};
	std::atomic<long> audioPackets{0};
	std::atomic<long> placeholders{0};
	std::atomic<int> currentFps{0};
	std::atomic<float> audioPeakSmoothed{0.0f};
	std::atomic<int> tallyState{
		static_cast<int>(camstream::protocol::TallyState::Standby)};
	std::atomic<int> tallySource{static_cast<int>(TallySource::None)};
	std::atomic<bool> switcherControllingTally{false};
	std::atomic<int> lastAutoTally{-1};
	std::atomic<bool> loggedNonOpus{false};
	std::atomic<bool> loggedOpusErr{false};

	std::string displayName() const
	{
		std::lock_guard<std::mutex> lock(metaMutex);
		if (phoneStatus.hasStatus && !phoneStatus.cameraName.empty())
			return phoneStatus.cameraName;
		if (!discoveredName.empty())
			return discoveredName;
		return ip.empty() ? id : ip;
	}
};

BridgeEngine::BridgeEngine()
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
		lanPin_ = options.lanPin;
		customNdiNames_ = options.cameraNdiNames;
		customMuted_ = options.cameraMuted;
	}
	audioGainDb_.store(std::clamp(options.audioGainDb, -12.0f, 30.0f));
	audioMuted_.store(options.audioMuted);
	autoReconnect_.store(options.autoReconnect);
	showPreviewThumbnails_.store(options.showPreviewThumbnails);
	tallyMode_.store(static_cast<int>(options.tallyMode));

	auto &discovery = camstream::Discovery::instance();
	discovery.setLogger([this](const std::string &m) { appendLog(m); });
	discovery.start();
	if (!options.manualIp.empty()) {
		discovery.addManualDevice(options.manualIp, options.manualPort,
					  "Manual");
	}

#ifdef CAMSTREAM_ENABLE_NDI
	if (options_.enableNdi) {
		const bool runtimeOk = bridge::ndi::Output::isRuntimeAvailable();
		ndiRuntimeKnownAvailable_.store(runtimeOk);
		if (!runtimeOk) {
			appendLog("NDI indisponivel; instale o runtime em https://ndi.video");
		}
	}
#endif

	workerThread_ = std::thread(&BridgeEngine::workerLoop, this);
	srt_ = std::make_unique<srt::Output>(
		[this](const std::string &m) { appendLog(m); });
	srt_->configure(options_.srt);

	vcam_ = std::make_unique<vcam::Output>();
	{
		std::lock_guard<std::mutex> lock(stateMutex_);
		vcamCameraId_ = options_.vcamCameraId;
	}
	vcam_->setEnabled(options_.vcamEnabled);
}

void BridgeEngine::stop()
{
	if (!running_.exchange(false))
		return;
	if (workerThread_.joinable())
		workerThread_.join();
	if (vcam_) {
		vcam_->setEnabled(false);
		vcam_.reset();
	}
	if (srt_) {
		srt_->stop();
		srt_.reset();
	}

	std::vector<std::shared_ptr<CameraSession>> copy;
	{
		std::lock_guard<std::mutex> lock(sessionsMutex_);
		copy.swap(sessions_);
	}
	for (auto &s : copy) {
		stopSessionPipeline(s);
	}

#ifdef CAMSTREAM_ENABLE_NDI
	ndiRuntimeKnownAvailable_.store(false);
#endif
	camstream::Discovery::instance().stop();
	closeLogFile();
}

std::shared_ptr<CameraSession>
BridgeEngine::findSession(const std::string &deviceId) const
{
	std::lock_guard<std::mutex> lock(sessionsMutex_);
	for (const auto &s : sessions_) {
		if (s->id == deviceId)
			return s;
	}
	return nullptr;
}

std::vector<std::string> BridgeEngine::collectTakenNdiNamesLocked(
	const std::string &excludeDeviceId) const
{
	std::vector<std::string> taken;
	for (const auto &s : sessions_) {
		if (s->id == excludeDeviceId)
			continue;
		std::lock_guard<std::mutex> ml(s->metaMutex);
		if (!s->ndiSourceName.empty())
			taken.push_back(s->ndiSourceName);
	}
	return taken;
}

std::shared_ptr<CameraSession>
BridgeEngine::ensureSessionForDevice(const camstream::Device &dev,
				     bool autoConnect)
{
	std::shared_ptr<CameraSession> session;
	bool isNew = false;

	{
		std::lock_guard<std::mutex> lock(sessionsMutex_);
		for (const auto &existing : sessions_) {
			if (existing->id == dev.id) {
				session = existing;
				break;
			}
		}

		if (!session) {
			isNew = true;
			const std::string devLabel =
				dev.name.empty() ? dev.ip : dev.name;
			session = std::make_shared<CameraSession>(
				[this, devLabel](const std::string &m) {
					appendLog("[" + devLabel + "] " + m);
				});
			session->id = dev.id;

			std::string basePrefix;
			std::string customName;
			bool baseAlreadyOwned = false;
			bool savedMuted = false;
			{
				std::lock_guard<std::mutex> sl(stateMutex_);
				basePrefix = ndiSourceName_;
				auto itName = customNdiNames_.find(dev.id);
				if (itName != customNdiNames_.end() &&
				    !itName->second.empty()) {
					customName = itName->second;
				}
				for (const auto &kv : customNdiNames_) {
					if (kv.first != dev.id &&
					    kv.second == basePrefix) {
						baseAlreadyOwned = true;
						break;
					}
				}
				auto itMute = customMuted_.find(dev.id);
				if (itMute != customMuted_.end())
					savedMuted = itMute->second;
			}

			const auto taken = collectTakenNdiNamesLocked(dev.id);
			if (!baseAlreadyOwned) {
				for (const auto &t : taken) {
					if (t == basePrefix) {
						baseAlreadyOwned = true;
						break;
					}
				}
			}

			// 1a camera mantem o nome padrao ('CamStream Bridge') para
			// compatibilidade imediata com projetos existentes no Corte/vMix;
			// 2a+ camera ganha 'CamStream - <Nome>', e ambos ficam fixos por
			// deviceId no config.ini para nunca trocarem de ordem ao reiniciar.
			const std::string desired =
				!customName.empty() ? customName
				: !baseAlreadyOwned ? basePrefix
						    : buildDefaultCameraNdiName(
							      basePrefix,
							      dev.name);
#ifdef CAMSTREAM_ENABLE_NDI
			const std::string uniqueNdi =
				bridge::ndi::Output::disambiguate(desired,
								  taken);
#else
			const std::string uniqueNdi = desired;
#endif
			{
				std::lock_guard<std::mutex> sl(stateMutex_);
				customNdiNames_[dev.id] = uniqueNdi;
			}
			{
				std::lock_guard<std::mutex> ml(
					session->metaMutex);
				session->discoveredName = dev.name;
				session->ip = dev.ip;
				session->linkPort = dev.linkPort;
				session->width = dev.width;
				session->height = dev.height;
				session->ndiSourceName = uniqueNdi;
			}
			session->audioMuted.store(savedMuted);
			session->enabled.store(autoConnect);
			session->lastSeenMs.store(nowSteadyMs());

			sessions_.push_back(session);
		} else {
			session->lastSeenMs.store(nowSteadyMs());
			std::lock_guard<std::mutex> ml(session->metaMutex);
			if (!dev.name.empty())
				session->discoveredName = dev.name;
			if (!dev.ip.empty())
				session->ip = dev.ip;
			if (dev.linkPort != 0)
				session->linkPort = dev.linkPort;
			if (dev.width > 0)
				session->width = dev.width;
			if (dev.height > 0)
				session->height = dev.height;
		}
	}

	if (isNew) {
		std::string ndiName;
		{
			std::lock_guard<std::mutex> ml(session->metaMutex);
			ndiName = session->ndiSourceName;
		}
		appendLog("Camera descoberta: " + session->displayName() +
			  " (" + dev.ip + ") -> fonte NDI '" + ndiName + "'");
	}

	if (session->enabled.load() && !session->linkStarted.load() &&
	    (autoConnect || !isNew)) {
		startSessionPipeline(session);
	}
	return session;
}

void BridgeEngine::startSessionNdi(const std::shared_ptr<CameraSession> &s)
{
#ifdef CAMSTREAM_ENABLE_NDI
	if (!options_.enableNdi || !running_.load())
		return;

	std::string srcName;
	{
		std::lock_guard<std::mutex> ml(s->metaMutex);
		srcName = s->ndiSourceName;
	}

	std::lock_guard<std::mutex> lock(s->ndiLifecycleMutex);
	s->ndi.stop();

	std::weak_ptr<CameraSession> weak = s;
	bridge::ndi::Output::Callbacks ncb;
	ncb.onLog = [this, weak](const std::string &m) {
		if (auto sp = weak.lock())
			appendLog("[" + sp->displayName() + "] " + m);
		else
			appendLog(m);
	};
	ncb.onTally = [this, weak](bool program, bool preview) {
		auto sp = weak.lock();
		if (!sp || !sp->enabled.load())
			return;
		if (static_cast<TallyMode>(tallyMode_.load()) !=
		    TallyMode::Auto)
			return;
		const auto st =
			program ? camstream::protocol::TallyState::Program
			: preview ? camstream::protocol::TallyState::Preview
				  : camstream::protocol::TallyState::Standby;
		sp->switcherControllingTally.store(program || preview);
		applyTallyToSession(sp, st, TallySource::Ndi);
	};
	ncb.onFirstConsumer = [this, weak] {
		auto sp = weak.lock();
		if (!sp)
			return;
		const long long nowMs = nowSteadyMs();
		const long long lastMs = sp->lastFrameMs.load();
		if (lastMs == 0 || nowMs - lastMs > 500) {
			const bool noSignal = (lastMs > 0);
			sp->ndi.sendVideo(
				bridge::makePlaceholderArt(nowMs, noSignal), 30,
				1);
		}
		sp->link.requestKeyframe();
		appendLog("[" + sp->displayName() +
			  "] NDI: consumidor conectado (IDR solicitado)");
	};

	const bool ok = s->ndi.start(srcName, ncb);
	s->ndiAvailable.store(ok);
	if (ok) {
		ndiRuntimeKnownAvailable_.store(true);
		// Envia 1 frame de placeholder inicial p/ anunciar formato 1080p30.
		s->ndi.sendVideo(bridge::makePlaceholderArt(nowSteadyMs()), 30,
				 1);
	} else {
		appendLog("[" + s->displayName() +
			  "] NDI indisponivel; instale o runtime em https://ndi.video");
	}
#else
	s->ndiAvailable.store(false);
#endif
}

void BridgeEngine::startSessionPipeline(const std::shared_ptr<CameraSession> &s)
{
	if (!s || !running_.load())
		return;
	if (s->linkStarted.exchange(true))
		return;

	startSessionNdi(s);

	s->linkOpt = camstream::LinkConnection::Options{};
	s->linkOpt.hello.client = "camstream-bridge";
	s->linkOpt.hello.maxWidth = bridge::kCanvasW;
	s->linkOpt.hello.maxHeight = bridge::kCanvasH;
	s->linkOpt.rcvBufBytes = 256 * 1024;
	s->linkOpt.noBytesTimeoutMs = 2000;
	s->linkOpt.backoffMaxSec = 3;
	s->linkOpt.gradedDelay = true;
	s->linkOpt.rstOnReconnect = true;

	std::weak_ptr<CameraSession> weak = s;
	s->linkCb = camstream::LinkConnection::Callbacks{};
	s->linkCb.onLog = [this, weak](const std::string &m) {
		if (auto sp = weak.lock())
			appendLog("[" + sp->displayName() + "] " + m);
	};
	s->linkCb.onStateChanged = [this, weak](bool connected) {
		auto sp = weak.lock();
		if (!sp)
			return;
		sp->lastSeenMs.store(nowSteadyMs());
		appendLog("[" + sp->displayName() + "] " +
			  (connected ? "Link: conectado ao celular"
				     : "Link: desconectado (aguardando reconexao)"));
		if (!connected) {
			sp->audioPeakSmoothed.store(0.0f);
			sp->stalledVideoTicks.store(0);
			{
				std::lock_guard<std::mutex> ml(sp->metaMutex);
				sp->phoneStatus = camstream::PhoneStatus{};
			}
			std::lock_guard<std::mutex> lock(sp->mediaMutex);
			sp->video.reset();
		}
	};
	s->linkCb.onPlaceholder = [weak] {
		auto sp = weak.lock();
		if (!sp)
			return;
		sp->placeholders++;
		sp->placeholderOnAir.store(true);
#ifdef CAMSTREAM_ENABLE_NDI
		if (sp->ndi.running()) {
			const bool noSignal = (sp->lastFrameMs.load() > 0);
			sp->ndi.sendVideo(
				bridge::makePlaceholderArt(nowSteadyMs(),
							   noSignal),
				30, 1);
		}
#endif
	};
	s->linkCb.onVideoConfig = [this, weak](const std::vector<std::uint8_t> &cfg,
					       std::uint64_t,
					       camstream::protocol::CodecId codec) {
		auto sp = weak.lock();
		if (!sp)
			return;
		if (srt_) {
			srt_->setVideoConfig(cfg, static_cast<int>(codec));
		}
		std::lock_guard<std::mutex> lock(sp->mediaMutex);
		const long long lastMs = sp->lastFrameMs.load();
		if (lastMs > 0 && nowSteadyMs() - lastMs > 800) {
			// Retomada apos pausa/stop no celular: limpa DPB do D3D11VA.
			sp->video.flush();
		}
		sp->video.setConfig(cfg, static_cast<int>(codec));
	};
	s->linkCb.onVideoFrame = [this, weak](const std::vector<std::uint8_t> &frame,
					      std::uint64_t ptsUs, bool keyframe,
					      camstream::protocol::CodecId codec) {
		auto sp = weak.lock();
		if (!sp)
			return;
		if (srt_) {
			bool isSrtSource = false;
			{
				std::lock_guard<std::mutex> slk(sessionsMutex_);
				for (const auto &cand : sessions_) {
					if (cand->enabled.load() &&
					    cand->lastFrameMs.load() > 0) {
						isSrtSource = (cand == sp);
						break;
					}
				}
				if (!isSrtSource && !sessions_.empty() &&
				    sessions_.front() == sp)
					isSrtSource = true;
			}
			if (isSrtSource)
				srt_->pushVideo(frame, ptsUs, keyframe,
						static_cast<int>(codec));
		}
		sp->videoFrames++;
		std::lock_guard<std::mutex> lock(sp->mediaMutex);
		sp->video.decode(
			frame, static_cast<std::int64_t>(ptsUs), keyframe, true,
			[this, &sp](const bridge::Nv12Frame &canvas) {
				sp->videoDisplayed++;
				sp->stalledVideoTicks.store(0);
				sp->authRejected.store(false);
				sp->hadVideoInSession.store(true);
				sp->placeholderOnAir.store(false);
				const long long nowMs = nowSteadyMs();
				sp->lastFrameMs.store(nowMs);
#ifdef CAMSTREAM_ENABLE_NDI
				if (sp->ndi.running())
					sp->ndi.sendVideo(canvas, 30, 1);
#endif
				// Camera virtual (Videochamada) em resolucao cheia NV12 @ 30 fps
				if (vcam_ && vcam_->isEnabled() &&
				    canvas.width > 0 && canvas.height > 0) {
					std::string targetId;
					{
						std::lock_guard<std::mutex> sl(
							stateMutex_);
						targetId = vcamCameraId_;
					}
					if (targetId.empty() ||
					    targetId == sp->id) {
						vcam_->submitNv12Frame(
							canvas.yPlane(),
							canvas.width,
							canvas.uvPlane(),
							canvas.width,
							canvas.width,
							canvas.height);
					}
				}
				// Miniatura 160x90 a 5 fps gerada APOS o envio NDI (0 ms na midia).
				if (showPreviewThumbnails_.load() &&
				    canvas.width >= 160 &&
				    canvas.height >= 90 &&
				    nowMs - sp->lastThumbMs.load() >= 200) {
					sp->lastThumbMs.store(nowMs);
					constexpr int kTW = 160;
					constexpr int kTH = 90;
					std::vector<std::uint8_t> rgb(
						static_cast<std::size_t>(kTW) *
						kTH * 3);
					const std::uint8_t *yPlane =
						canvas.yPlane();
					const std::uint8_t *uvPlane =
						canvas.uvPlane();
					auto clamp8 = [](int v) -> std::uint8_t {
						return static_cast<std::uint8_t>(
							v < 0 ? 0
							      : (v > 255 ? 255
									 : v));
					};
					for (int ty = 0; ty < kTH; ++ty) {
						const int sy =
							(ty * canvas.height) /
							kTH;
						const std::uint8_t *yRow =
							yPlane +
							static_cast<std::size_t>(
								sy) *
								canvas.width;
						const std::uint8_t *uvRow =
							uvPlane +
							static_cast<std::size_t>(
								sy / 2) *
								canvas.width;
						std::uint8_t *dst =
							rgb.data() +
							static_cast<std::size_t>(
								ty) *
								kTW * 3;
						for (int tx = 0; tx < kTW;
						     ++tx) {
							const int sx =
								(tx *
								 canvas.width) /
								kTW;
							const int yv =
								static_cast<int>(
									yRow[sx]) -
								16;
							const int uvIdx =
								(sx & ~1);
							const int u =
								static_cast<int>(
									uvRow[uvIdx]) -
								128;
							const int v =
								static_cast<int>(
									uvRow[uvIdx +
									      1]) -
								128;
							const int c =
								yv < 0 ? 0 : yv;
							dst[tx * 3 + 0] = clamp8(
								(298 * c +
								 459 * v +
								 128) >>
								8);
							dst[tx * 3 + 1] = clamp8(
								(298 * c -
								 55 * u -
								 136 * v +
								 128) >>
								8);
							dst[tx * 3 + 2] = clamp8(
								(298 * c +
								 541 * u +
								 128) >>
								8);
						}
					}
					std::lock_guard<std::mutex> ml(
						sp->metaMutex);
					sp->thumbRgb = std::move(rgb);
					sp->thumbWidth = kTW;
					sp->thumbHeight = kTH;
					sp->thumbSeq++;
				}
			});
	};
	s->linkCb.onAudioConfig = [this, weak](const std::vector<std::uint8_t> &,
					       std::uint64_t,
					       camstream::protocol::CodecId codec) {
		if (auto sp = weak.lock()) {
			appendLog("[" + sp->displayName() +
				  "] audio: config recebida, codec " +
				  std::to_string(static_cast<int>(codec)));
		}
	};
	s->linkCb.onAudioFrame = [this, weak](const std::vector<std::uint8_t> &packet,
					      std::uint64_t ptsUs,
					      camstream::protocol::CodecId codec) {
		auto sp = weak.lock();
		if (!sp)
			return;
		if (codec != camstream::protocol::CodecId::Opus) {
			if (!sp->loggedNonOpus.exchange(true)) {
				appendLog("[" + sp->displayName() +
					  "] audio: codec nao-Opus (" +
					  std::to_string(
						  static_cast<int>(codec)) +
					  "), descartando");
			}
			return;
		}
		if (srt_) {
			bool isSrtSource = false;
			{
				std::lock_guard<std::mutex> slk(sessionsMutex_);
				for (const auto &cand : sessions_) {
					if (cand->enabled.load() &&
					    cand->lastFrameMs.load() > 0) {
						isSrtSource = (cand == sp);
						break;
					}
				}
				if (!isSrtSource && !sessions_.empty() &&
				    sessions_.front() == sp)
					isSrtSource = true;
			}
			if (isSrtSource)
				srt_->pushAudio(packet, ptsUs);
		}
		sp->audioPackets++;
		std::lock_guard<std::mutex> lock(sp->mediaMutex);
		const bool ok = sp->audio.decodeOpus(
			packet, [this, &sp](const float *in, int n) {
				static thread_local std::vector<float> gained;
				const std::size_t total =
					static_cast<std::size_t>(n) * 2;
				gained.assign(in, in + total);
				const bool muted = audioMuted_.load() ||
						   sp->audioMuted.load();
				const float gainLin =
					muted ? 0.0f
					      : dbToLinearGain(
							audioGainDb_.load());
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
				const float prev = sp->audioPeakSmoothed.load();
				const float next =
					peak > prev
						? peak
						: (prev * 0.85f + peak * 0.15f);
				sp->audioPeakSmoothed.store(next);
#ifdef CAMSTREAM_ENABLE_NDI
				if (sp->ndi.running())
					sp->ndi.sendAudio(gained.data(), n);
#endif
			});
		if (!ok && !sp->loggedOpusErr.exchange(true)) {
			appendLog("[" + sp->displayName() +
				  "] audio: decodeOpus falhou");
		}
	};
	s->linkCb.onStatus = [weak](const std::string &json) {
		auto sp = weak.lock();
		if (!sp)
			return;
		camstream::PhoneStatus parsed;
		{
			std::lock_guard<std::mutex> lock(sp->metaMutex);
			parsed = sp->phoneStatus;
		}
		if (camstream::parsePhoneStatus(json, parsed)) {
			std::lock_guard<std::mutex> lock(sp->metaMutex);
			sp->phoneStatus = parsed;
		}
	};

	std::string ip;
	std::uint16_t port = 0;
	{
		std::lock_guard<std::mutex> ml(s->metaMutex);
		ip = s->ip;
		port = s->linkPort;
	}
	s->linkCb.onAuthRejected = [this, weak](const std::string &reason) {
		if (auto sp = weak.lock()) {
			sp->authRejected.store(true);
			appendLog("[" + sp->displayName() + "] Autenticacao LAN recusada: " + reason);
		}
	};
	{
		std::lock_guard<std::mutex> slk(stateMutex_);
		s->linkOpt.hello.pin = lanPin_;
	}
	s->hadVideoInSession.store(false);
	s->authRejected.store(false);
	s->lastFrameMs.store(0);
	s->link.setTarget(ip, port, s->id, s->linkCb, s->linkOpt);
	appendLog("[" + s->displayName() + "] Conectando em " + ip + ":" +
		  std::to_string(port));
}

void BridgeEngine::stopSessionPipeline(const std::shared_ptr<CameraSession> &s)
{
	if (!s)
		return;
	s->linkStarted.store(false);
	s->link.disconnect();
	{
		std::lock_guard<std::mutex> lock(s->mediaMutex);
		s->video.reset();
	}
#ifdef CAMSTREAM_ENABLE_NDI
	{
		std::lock_guard<std::mutex> lock(s->ndiLifecycleMutex);
		s->ndi.stop();
	}
#endif
	s->ndiAvailable.store(false);
	s->placeholderOnAir.store(false);
	s->hadVideoInSession.store(false);
	s->currentFps.store(0);
	s->stalledVideoTicks.store(0);
	s->audioPeakSmoothed.store(0.0f);
	s->lastAutoTally.store(-1);
	s->switcherControllingTally.store(false);
	s->tallyState.store(
		static_cast<int>(camstream::protocol::TallyState::Standby));
	s->tallySource.store(static_cast<int>(TallySource::None));
}

void BridgeEngine::applyTallyToSession(const std::shared_ptr<CameraSession> &s,
				       camstream::protocol::TallyState state,
				       TallySource source)
{
	if (!s)
		return;
	const int prevState = s->tallyState.exchange(static_cast<int>(state));
	s->tallySource.store(static_cast<int>(source));
	if (s->enabled.load())
		s->link.sendTally(state);
	if (prevState != static_cast<int>(state)) {
		const char *srcLabel =
			source == TallySource::CorteApi ? "Corte/vMix"
			: source == TallySource::Ndi    ? "NDI"
			: source == TallySource::Manual ? "Manual"
							: "Off";
		appendLog("[" + s->displayName() + "] Tally (" + srcLabel +
			  "): " + tallyName(state));
	}
}

void BridgeEngine::setCameraManualTally(const std::string &deviceId,
					camstream::protocol::TallyState state)
{
	if (static_cast<TallyMode>(tallyMode_.load()) == TallyMode::Off)
		return;
	auto s = findSession(deviceId);
	if (!s || !s->enabled.load())
		return;
	if (static_cast<TallyMode>(tallyMode_.load()) == TallyMode::Auto &&
	    s->switcherControllingTally.load()) {
		return;
	}
	applyTallyToSession(s, state, TallySource::Manual);
}

void BridgeEngine::setManualTally(camstream::protocol::TallyState state)
{
	std::shared_ptr<CameraSession> primary;
	{
		std::lock_guard<std::mutex> lock(sessionsMutex_);
		for (const auto &s : sessions_) {
			if (s->enabled.load()) {
				primary = s;
				break;
			}
		}
	}
	if (primary)
		setCameraManualTally(primary->id, state);
}

void BridgeEngine::setTallyMode(TallyMode mode)
{
	tallyMode_.store(static_cast<int>(mode));

	std::vector<std::shared_ptr<CameraSession>> copy;
	{
		std::lock_guard<std::mutex> lock(sessionsMutex_);
		copy = sessions_;
	}
	for (auto &s : copy) {
		s->lastAutoTally.store(-1);
		if (mode == TallyMode::Off) {
			s->switcherControllingTally.store(false);
			applyTallyToSession(
				s, camstream::protocol::TallyState::Standby,
				TallySource::None);
		} else if (mode == TallyMode::Manual) {
			s->switcherControllingTally.store(false);
		}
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

void BridgeEngine::setCameraAudioMuted(const std::string &deviceId, bool muted)
{
	{
		std::lock_guard<std::mutex> lock(stateMutex_);
		customMuted_[deviceId] = muted;
	}
	if (auto s = findSession(deviceId)) {
		s->audioMuted.store(muted);
		appendLog("[" + s->displayName() + "] Audio: " +
			  (muted ? "MUDO" : "ativo"));
	}
}

void BridgeEngine::setCameraEnabled(const std::string &deviceId, bool enabled)
{
	auto s = findSession(deviceId);
	if (!s)
		return;
	const bool prev = s->enabled.exchange(enabled);
	if (prev == enabled)
		return;
	if (enabled) {
		appendLog("[" + s->displayName() + "] Camera ligada");
		startSessionPipeline(s);
	} else {
		appendLog("[" + s->displayName() +
			  "] Camera desligada (porta Link liberada)");
		stopSessionPipeline(s);
	}
}

void BridgeEngine::setCameraNdiName(const std::string &deviceId,
				    const std::string &name)
{
	std::string clean = name;
	while (!clean.empty() && (clean.front() == ' ' || clean.front() == '\t'))
		clean.erase(clean.begin());
	while (!clean.empty() && (clean.back() == ' ' || clean.back() == '\t'))
		clean.pop_back();
	if (clean.empty())
		return;

	{
		std::lock_guard<std::mutex> lock(stateMutex_);
		customNdiNames_[deviceId] = clean;
	}

	std::shared_ptr<CameraSession> target;
	std::string uniqueName = clean;
	{
		std::lock_guard<std::mutex> lock(sessionsMutex_);
		for (const auto &s : sessions_) {
			if (s->id == deviceId) {
				target = s;
				break;
			}
		}
		if (target) {
			const auto taken =
				collectTakenNdiNamesLocked(deviceId);
#ifdef CAMSTREAM_ENABLE_NDI
			uniqueName = bridge::ndi::Output::disambiguate(clean,
								       taken);
#endif
			std::lock_guard<std::mutex> ml(target->metaMutex);
			if (target->ndiSourceName == uniqueName)
				return;
			target->ndiSourceName = uniqueName;
		}
	}

	if (target) {
		target->lastAutoTally.store(-1);
		appendLog("[" + target->displayName() +
			  "] Renomeando fonte NDI para: " + uniqueName);
		if (target->enabled.load() && running_.load()) {
			startSessionNdi(target);
		}
	}
}

bool BridgeEngine::sendCameraConfigCommand(const std::string &deviceId,
					   const std::string &jsonCmd)
{
	if (jsonCmd.empty())
		return false;
	auto s = findSession(deviceId);
	if (!s || !s->enabled.load() || !s->link.connected())
		return false;
	const bool ok = s->link.sendConfig(jsonCmd);
	appendLog("[" + s->displayName() + "] Controle remoto: " + jsonCmd +
		  (ok ? " (enviado)" : " (falhou)"));
	return ok;
}

void BridgeEngine::setAutoReconnect(bool enabled)
{
	autoReconnect_.store(enabled);
	appendLog(std::string("Reconexao automatica: ") +
		  (enabled ? "ligada" : "desligada"));
}

void BridgeEngine::setShowPreviewThumbnails(bool enabled)
{
	showPreviewThumbnails_.store(enabled);
}

void BridgeEngine::setSrtConfig(const srt::Config &cfg)
{
	options_.srt = cfg;
	if (srt_)
		srt_->configure(cfg);
}

void BridgeEngine::setVcamEnabled(bool enabled)
{
	options_.vcamEnabled = enabled;
	if (vcam_)
		vcam_->setEnabled(enabled);
}

void BridgeEngine::setVcamCameraId(const std::string &deviceId)
{
	options_.vcamCameraId = deviceId;
	std::lock_guard<std::mutex> lock(stateMutex_);
	vcamCameraId_ = deviceId;
}

void BridgeEngine::setLanPin(const std::string &pin)
{
	{
		std::lock_guard<std::mutex> lock(stateMutex_);
		lanPin_ = pin;
	}
	// Reconecta sessoes ativas para enviar o novo PIN no HELLO
	std::vector<std::shared_ptr<CameraSession>> copy;
	{
		std::lock_guard<std::mutex> lock(sessionsMutex_);
		copy = sessions_;
	}
	for (auto &s : copy) {
		if (s && s->enabled.load() && s->linkStarted.load()) {
			s->authRejected.store(false);
			s->link.disconnect();
			s->linkStarted.store(false);
			startSessionPipeline(s);
		}
	}
	appendLog(pin.empty() ? "Seguranca LAN: PIN limpo (sem autenticacao)"
			      : "Seguranca LAN: PIN atualizado");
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
	appendLog("Prefixo NDI padrao alterado para: " + clean);
}

void BridgeEngine::selectDeviceById(const std::string &deviceId)
{
	if (auto existing = findSession(deviceId)) {
		setCameraEnabled(deviceId, true);
		return;
	}
	camstream::Device chosen;
	if (!camstream::Discovery::instance().find(deviceId, chosen))
		return;
	ensureSessionForDevice(chosen, true);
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
std::string BridgeEngine::fetchCorteApiXml()
{
	SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
	if (s == INVALID_SOCKET)
		return {};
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
	return body;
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

	appendLog("CamStream Bridge multicamera iniciado — aguardando celulares na rede/USB");

	while (running_.load()) {
		std::this_thread::sleep_for(std::chrono::milliseconds(100));
		const auto nowTp = std::chrono::steady_clock::now();

		// 1. Auto-descoberta, auto-conexao e remocao de cameras cujo app foi fechado.
		if (nowTp - lastDiscoveryCheck >= std::chrono::seconds(1)) {
			lastDiscoveryCheck = nowTp;
			const auto devs =
				camstream::Discovery::instance().devices();
			const bool autoConn = autoReconnect_.load();
			const long long nowMsDisc = nowSteadyMs();
			for (const auto &d : devs) {
				ensureSessionForDevice(d, autoConn);
			}

			// Remove sessoes desconectadas que sumiram da descoberta UDP ha >= 8s
			// (ex.: usuario fechou o CamStream Pro no celular).
			std::vector<std::shared_ptr<CameraSession>> staleSessions;
			{
				std::lock_guard<std::mutex> lock(sessionsMutex_);
				for (auto it = sessions_.begin();
				     it != sessions_.end();) {
					auto &s = *it;
					if (s->link.connected()) {
						s->lastSeenMs.store(nowMsDisc);
						++it;
						continue;
					}
					const long long lastSeen =
						s->lastSeenMs.load();
					if (lastSeen > 0 &&
					    nowMsDisc - lastSeen >= 8000) {
						staleSessions.push_back(s);
						it = sessions_.erase(it);
					} else {
						++it;
					}
				}
			}
			for (auto &s : staleSessions) {
				appendLog("[" + s->displayName() +
					  "] App encerrado ou fora da rede — removendo camera");
				stopSessionPipeline(s);
			}
		}

		std::vector<std::shared_ptr<CameraSession>> sessionsCopy;
		{
			std::lock_guard<std::mutex> lock(sessionsMutex_);
			sessionsCopy = sessions_;
		}

		// 2. Tally automatico independente por camera via API XML do Corte/vMix/SMIX (porta 8088).
#ifdef _WIN32
		if (wsaOk && !sessionsCopy.empty() &&
		    static_cast<TallyMode>(tallyMode_.load()) ==
			    TallyMode::Auto &&
		    nowTp - lastCortePoll >= std::chrono::milliseconds(250)) {
			lastCortePoll = nowTp;
			const std::string xml = fetchCorteApiXml();
			const CorteApiState api = parseCorteApiXml(xml);

			std::string hostName;
			{
				std::lock_guard<std::mutex> sl(stateMutex_);
				hostName = computerName_;
			}

			for (auto &s : sessionsCopy) {
				if (!s->enabled.load())
					continue;
				std::string srcName;
				{
					std::lock_guard<std::mutex> ml(
						s->metaMutex);
					srcName = s->ndiSourceName;
				}
				const std::string dispName = s->displayName();
				const std::string fullNdi =
					hostName + " (" + srcName + ")";
				const auto res = resolveCorteTallyForSource(
					api, srcName, fullNdi, dispName);
				if (api.reachable && res.matchedInput) {
					{
						std::lock_guard<std::mutex> ml(
							s->metaMutex);
						s->lastCorteMismatchSummary
							.clear();
					}
					s->switcherControllingTally.store(true);
					const int stateInt =
						static_cast<int>(res.state);
					if (stateInt !=
					    s->lastAutoTally.load()) {
						s->lastAutoTally.store(
							stateInt);
						applyTallyToSession(
							s, res.state,
							TallySource::CorteApi);
					}
				} else {
					if (api.reachable &&
					    !api.inputs.empty()) {
						const std::string summary =
							summarizeCorteInputs(
								api);
						bool shouldLog = false;
						{
							std::lock_guard<
								std::mutex>
								ml(s->metaMutex);
							if (s->lastCorteMismatchSummary !=
							    summary) {
								s->lastCorteMismatchSummary =
									summary;
								shouldLog =
									true;
							}
						}
						if (shouldLog) {
							appendLog(
								"[" + dispName +
								"] Corte/vMix (8088) ativo (PGM=" +
								std::to_string(
									api.activeInput) +
								" PRV=" +
								std::to_string(
									api.previewInput) +
								"), mas nenhuma entrada casou com '" +
								srcName +
								"' — entradas: " +
								summary);
						}
					}
					if (static_cast<TallySource>(
						    s->tallySource.load()) ==
					    TallySource::CorteApi) {
						s->switcherControllingTally
							.store(false);
						if (api.reachable &&
						    s->lastAutoTally.load() !=
							    0) {
							s->lastAutoTally.store(
								0);
							applyTallyToSession(
								s,
								camstream::protocol::
									TallyState::
										Standby,
								TallySource::
									None);
						}
					}
				}
			}
		}
#endif

		// 3. Reenvio continuo do placeholder animado por fonte NDI ativa:
		// 10 fps com receptor conectado; 2 fps sem receptor p/ lock instantaneo ao reabrir o Corte.
#ifdef CAMSTREAM_ENABLE_NDI
		const long long nowMs = nowSteadyMs();
		for (auto &s : sessionsCopy) {
			if (!s->enabled.load() || !s->ndi.running())
				continue;
			const int conns = s->ndi.connections();
			const long long lastMs = s->lastFrameMs.load();
			const bool stale =
				(lastMs == 0) || (nowMs - lastMs > 500);
			s->placeholderOnAir.store(stale);
			if (stale) {
				const long long intervalMs =
					conns > 0 ? 100 : 500;
				const long long lastPh =
					s->lastPlaceholderSendMs.load();
				if (nowMs - lastPh >= intervalMs) {
					s->lastPlaceholderSendMs.store(nowMs);
					const bool noSignal = (lastMs > 0);
					s->ndi.sendVideo(
						bridge::makePlaceholderArt(
							nowMs, noSignal),
						30, 1);
				}
			}
			if (s->audioPackets.load() == 0) {
				s->ndi.sendSilence(480); // 10 ms @48 kHz
			}
		}
#endif

		// 4. Estatisticas 1x/s por camera, decaimento do medidor e watchdog do decoder.
		if (nowTp - lastStatsTick >= std::chrono::seconds(1)) {
			lastStatsTick = nowTp;
			for (auto &s : sessionsCopy) {
				if (!s->enabled.load())
					continue;
				const long disp = s->videoDisplayed.load();
				const long prev =
					s->lastDisplayedForFps.exchange(disp);
				const int fps = static_cast<int>(disp - prev);
				s->currentFps.store(fps);

				const long rxNow = s->videoFrames.load();
				const long rxPrev =
					s->lastRxVideoForWatchdog.exchange(
						rxNow);
				if (s->link.connected() && rxNow > rxPrev &&
				    fps == 0) {
					const int stalled =
						++s->stalledVideoTicks;
					if (stalled >= 2) {
						s->stalledVideoTicks.store(0);
						int errs = 0;
						{
							std::lock_guard<
								std::mutex>
								lock(s->mediaMutex);
							errs = s->video
								       .consecutiveErrors();
							s->video.reset();
						}
						s->link.requestKeyframe();
						appendLog(
							"[" + s->displayName() +
							"] watchdog: recebendo video sem decodificar (rx=" +
							std::to_string(
								rxNow - rxPrev) +
							", errs=" +
							std::to_string(errs) +
							"), reiniciando decoder + IDR");
					}
				} else {
					s->stalledVideoTicks.store(0);
				}

				s->audio.updateCompensation(
					60.0, s->clock.skewPpm());
				if (!s->link.connected()) {
					s->audioPeakSmoothed.store(
						s->audioPeakSmoothed.load() *
						0.5f);
				}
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
	snap.tallyMode = static_cast<TallyMode>(tallyMode_.load());
	snap.audioGainDb = audioGainDb_.load();
	snap.audioMuted = audioMuted_.load();
	snap.autoReconnect = autoReconnect_.load();
	snap.showPreviewThumbnails = showPreviewThumbnails_.load();
	snap.srtStatus = srt_ ? srt_->status() : srt::Status{};
	snap.vcamStatus = vcam_ ? vcam_->status() : vcam::Status{};
	{
		std::lock_guard<std::mutex> lock(stateMutex_);
		snap.computerName = computerName_;
		snap.ndiSourceName = ndiSourceName_;
		snap.logDir = logDir_;
		snap.vcamCameraId = vcamCameraId_;
		snap.recentLogs.assign(logRing_.begin(), logRing_.end());
	}

	std::vector<std::shared_ptr<CameraSession>> sessionsCopy;
	{
		std::lock_guard<std::mutex> lock(sessionsMutex_);
		sessionsCopy = sessions_;
	}

	const long long nowMs = nowSteadyMs();
	bool anyActiveVideo = false;
	bool anyActiveVideoAndConsumed = false;
	bool anyDroppedPlaceholder = false;
	bool anyNdiOk = false;
	int totalNdiConns = 0;
	int activeCount = 0;

#ifdef CAMSTREAM_ENABLE_NDI
	if (ndiRuntimeKnownAvailable_.load())
		anyNdiOk = true;
#endif

	bool primaryAssigned = false;
	for (const auto &s : sessionsCopy) {
		CameraSnapshot c;
		c.id = s->id;
		c.enabled = s->enabled.load();
		c.ndiAvailable = s->ndiAvailable.load();
		if (c.ndiAvailable)
			anyNdiOk = true;

		camstream::PhoneStatus st;
		{
			std::lock_guard<std::mutex> ml(s->metaMutex);
			c.name = (st.hasStatus = s->phoneStatus.hasStatus) &&
					 !s->phoneStatus.cameraName.empty()
					 ? s->phoneStatus.cameraName
				 : !s->discoveredName.empty()
					 ? s->discoveredName
					 : s->ip;
			c.ip = s->ip;
			c.linkPort = s->linkPort;
			c.width = s->width > 0 ? s->width : bridge::kCanvasW;
			c.height = s->height > 0 ? s->height : bridge::kCanvasH;
			c.ndiSourceName = s->ndiSourceName;
			st = s->phoneStatus;
		}
		c.fullNdiName =
			snap.computerName + " (" + c.ndiSourceName + ")";

		if (c.enabled) {
			activeCount++;
			if (!primaryAssigned) {
				c.isPrimary = true;
				primaryAssigned = true;
			}
#ifdef CAMSTREAM_ENABLE_NDI
			c.ndiConnections =
				s->ndi.running() ? s->ndi.connections() : 0;
#endif
			totalNdiConns += c.ndiConnections;

			const long long lastMs = s->lastFrameMs.load();
			const bool activeVideoNow =
				s->link.connected() && lastMs > 0 &&
				(nowMs - lastMs <= 1200);
			const bool phOnAir = s->placeholderOnAir.load();

			c.connected = s->link.connected();
			c.streaming = activeVideoNow;
			c.authRejected = s->authRejected.load();
			c.placeholderOnAir = phOnAir;
			c.fps = activeVideoNow ? s->currentFps.load() : 0;
			c.estimatedLatencyMs = activeVideoNow ? 225 : -1;
			c.audioPeakLinear = s->audioPeakSmoothed.load();
			c.audioDb = linearPeakToDb(c.audioPeakLinear);
			c.cameraMuted = s->audioMuted.load();
			c.audioMuted = snap.audioMuted || c.cameraMuted;
			c.tallyState =
				static_cast<camstream::protocol::TallyState>(
					s->tallyState.load());
			c.tallySource =
				static_cast<TallySource>(s->tallySource.load());
			c.switcherControllingTally =
				s->switcherControllingTally.load();

			if (activeVideoNow)
				anyActiveVideo = true;
			if (activeVideoNow && c.ndiConnections > 0)
				anyActiveVideoAndConsumed = true;
			// SEM SINAL (vermelho) SOMENTE em queda durante transmissao ativa:
			// se o usuario parou intencionalmente no app (st.hasStatus && !st.streaming && c.connected),
			// trata como AGUARDANDO (ambar), nunca como erro.
			const bool intentionalStop =
				c.connected && st.hasStatus && !st.streaming;
			if (s->hadVideoInSession.load() && phOnAir &&
			    !intentionalStop)
				anyDroppedPlaceholder = true;
		} else {
			c.cameraMuted = s->audioMuted.load();
			c.audioMuted = true;
		}

		if (st.hasStatus) {
			c.batteryPct = st.batteryPct;
			c.charging = st.charging;
			c.batteryTempTenthsC = st.batteryTempTenthsC;
			c.thermalStatus = st.thermalStatus;
			c.lens = st.lens;
			c.remoteEnabled = st.remoteEnabled;
			c.phoneStreaming = st.streaming;
			c.blackoutActive = st.blackout;
			c.hasStatus = true;
		}
		if (showPreviewThumbnails_.load() && c.streaming) {
			std::lock_guard<std::mutex> ml(s->metaMutex);
			c.thumbWidth = s->thumbWidth;
			c.thumbHeight = s->thumbHeight;
			c.thumbSeq = s->thumbSeq;
			c.thumbRgb = s->thumbRgb;
		}

		snap.cameras.push_back(std::move(c));
	}

	snap.ndiAvailable = anyNdiOk;
	snap.hasActiveVideo = anyActiveVideo;
	snap.ndiConnections = totalNdiConns;
	snap.activeCameraCount = activeCount;
	snap.overallStatus = computeOverallStatus(
		anyActiveVideoAndConsumed, anyDroppedPlaceholder,
		anyDroppedPlaceholder, anyActiveVideoAndConsumed ? 1 : 0);

	return snap;
}

namespace {

std::string redactPinText(std::string text, const std::string &pin)
{
	if (pin.size() < 2)
		return text;
	std::size_t pos = 0;
	while ((pos = text.find(pin, pos)) != std::string::npos) {
		text.replace(pos, pin.size(), "***");
		pos += 3;
	}
	return text;
}

} // namespace

std::string BridgeEngine::exportDiagnosticText() const
{
	const auto s = snapshot();
	std::string pinCopy;
	{
		std::lock_guard<std::mutex> lock(stateMutex_);
		pinCopy = lanPin_;
	}
	std::ostringstream out;
	out << "CamStream Bridge — Relatorio de Diagnostico (Multicamera)\n";
	out << "Computador: " << s.computerName << "\n";
	out << "NDI disponivel: " << (s.ndiAvailable ? "sim" : "nao")
	    << " | Conexoes NDI totais: " << s.ndiConnections << "\n";
	out << "PIN LAN: "
	    << (pinCopy.empty() ? "desativado" : "configurado (oculto)")
	    << "\n";
	out << "Ganho audio global: " << s.audioGainDb << " dB | Mute global: "
	    << (s.audioMuted ? "sim" : "nao") << "\n";
	out << "Cameras detectadas: " << s.cameras.size()
	    << " | Ativas: " << s.activeCameraCount << "\n";
	for (const auto &c : s.cameras) {
		out << "  - " << c.name << " (" << c.ip << ":" << c.linkPort
		    << ") NDI='" << c.fullNdiName << "'"
		    << " ativa=" << (c.enabled ? 1 : 0)
		    << " conectado=" << (c.connected ? 1 : 0)
		    << " streaming=" << (c.streaming ? 1 : 0)
		    << " fps=" << c.fps
		    << " ndiConns=" << c.ndiConnections
		    << " tally=" << tallyName(c.tallyState)
		    << " audioDb=" << c.audioDb
		    << " mudo=" << (c.audioMuted ? 1 : 0)
		    << " bat=" << c.batteryPct << "%"
		    << " temp="
		    << (c.batteryTempTenthsC > -9000
				? (c.batteryTempTenthsC / 10.0)
				: -1.0)
		    << "C\n";
	}
	out << "\n--- Log recente ---\n";
	for (const auto &line : s.recentLogs)
		out << redactPinText(line, pinCopy) << "\n";
	return out.str();
}

bool BridgeEngine::exportDiagnosticZip(const std::string &zipPath) const
{
	std::vector<ZipEntry> entries;
	entries.push_back(ZipEntry{"diagnostico.txt", exportDiagnosticText()});

	std::string logDirCopy;
	std::string pinCopy;
	{
		std::lock_guard<std::mutex> lock(stateMutex_);
		logDirCopy = logDir_;
		pinCopy = lanPin_;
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
				redactPinText(std::move(content), pinCopy)});
		}
	}

	return writeZipArchiveToFile(zipPath, entries);
}

} // namespace bridge
