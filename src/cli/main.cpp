/* CamStream Bridge — CLI headless (soak test, Etapa 2).
 * 1 camera -> canvas 1080p -> NDI. Sem UI (Etapa 3).
 * NDI(R) is a registered trademark of Vizrt NDI AB — https://ndi.video
 */
#include <camstream/clock.hpp>
#include <camstream/delay-policy.hpp>
#include <camstream/discovery.hpp>
#include <camstream/link-connection.hpp>
#include <camstream/protocol.hpp>
#include <camstream/status.hpp>

#include "../media/audio-decoder.hpp"
#include "../media/placeholder-art.hpp"
#include "../media/video-decoder.hpp"
#ifdef CAMSTREAM_ENABLE_NDI
#include "../outputs/ndi/ndi-output.hpp"
#endif

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <conio.h>
#include <windows.h>
#endif

#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>

namespace {

std::atomic<bool> gRunning{true};
void onSignal(int) { gRunning = false; }

long long nowSteadyMs()
{
	return std::chrono::duration_cast<std::chrono::milliseconds>(
		       std::chrono::steady_clock::now().time_since_epoch())
		.count();
}

void logLine(const std::string &m)
{
	std::fprintf(stderr, "[bridge] %s\n", m.c_str());
}

#ifdef _WIN32
#include <winsock2.h>
// Le estado do Corte/vMix (API XML compativel, porta 8088).
// Retorna -1 sem resposta; senao 0 standby, 1 preview, 2 program.
int corteTally()
{
	WSADATA wsa;
	if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0)
		return -1;
	SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
	if (s == INVALID_SOCKET) {
		WSACleanup();
		return -1;
	}
	DWORD timeout = 300;
	setsockopt(s, SOL_SOCKET, SO_RCVTIMEO,
		   reinterpret_cast<const char *>(&timeout),
		   sizeof(timeout));
	sockaddr_in addr{};
	addr.sin_family = AF_INET;
	addr.sin_port = htons(8088);
	addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	std::string body;
	if (connect(s, reinterpret_cast<sockaddr *>(&addr),
		    sizeof(addr)) == 0) {
		const char *req =
			"GET /api/ HTTP/1.0\r\nHost: 127.0.0.1\r\n\r\n";
		send(s, req, static_cast<int>(std::strlen(req)), 0);
		char buf[4096];
		int n;
		while ((n = recv(s, buf, sizeof(buf), 0)) > 0)
			body.append(buf, static_cast<std::size_t>(n));
	}
	closesocket(s);
	WSACleanup();
	if (body.empty())
		return -1;
	auto tagInt = [&](const char *tag) {
		const std::string open = std::string("<") + tag + ">";
		const auto p = body.find(open);
		if (p == std::string::npos)
			return -1;
		return std::atoi(body.c_str() + p + open.size());
	};
	// Numero da entrada cujo titulo contem CamStream Bridge.
	int myInput = -1;
	std::size_t pos = 0;
	while ((pos = body.find("<input ", pos)) != std::string::npos) {
		const auto end = body.find('>', pos);
		const std::string tag = body.substr(pos, end - pos);
		if (tag.find("CamStream Bridge") != std::string::npos) {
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

struct Stats {
	std::atomic<long> videoFrames{0};
	std::atomic<long> videoDisplayed{0};
	std::atomic<long> audioPackets{0};
	std::atomic<long> placeholders{0};
};

} // namespace

int main(int argc, char **argv)
{
#ifdef _WIN32
	SetConsoleOutputCP(CP_UTF8); // acentos no console
#endif
	std::string deviceName;
	std::string manualIp;
	int manualPort = camstream::protocol::kLinkPort;
	bool ndiOn = true;
	bool listOnly = false;
	for (int i = 1; i < argc; i++) {
		const std::string a = argv[i];
		if (a == "--help" || a == "-h") {
			std::printf(
				"CamStream Bridge (headless, Etapa 2)\n"
				"Uso: camstream-bridge [--device NOME] "
				"[--ip IP[:PORTA]] [--no-ndi] [--list]\n"
				"Saida NDI: carregamento dinamico do "
				"runtime do usuario.\n"
				"NDI\xC2\xAE is a registered trademark "
				"of Vizrt NDI AB\nhttps://ndi.video\n");
			return 0;
		}
		if (a == "--version") {
			std::printf("CamStream Bridge 0.2.0\n"
				    "NDI\xC2\xAE is a registered trademark "
				    "of Vizrt NDI AB\nhttps://ndi.video\n");
			return 0;
		}
		if (a == "--device" && i + 1 < argc)
			deviceName = argv[++i];
		else if (a == "--ip" && i + 1 < argc) {
			manualIp = argv[++i];
			const auto colon = manualIp.rfind(':');
			if (colon != std::string::npos) {
				manualPort = std::stoi(manualIp.substr(colon + 1));
				manualIp = manualIp.substr(0, colon);
			}
		} else if (a == "--no-ndi")
			ndiOn = false;
		else if (a == "--list")
			listOnly = true;
	}
	std::signal(SIGINT, onSignal);
	std::signal(SIGTERM, onSignal);

	auto &discovery = camstream::Discovery::instance();
	discovery.setLogger(logLine);
	discovery.start();
	if (!manualIp.empty())
		discovery.addManualDevice(manualIp,
					  static_cast<std::uint16_t>(manualPort),
					  "Manual");

	if (listOnly) {
		std::this_thread::sleep_for(std::chrono::seconds(3));
		for (const auto &d : discovery.devices())
			std::printf("%s  %s:%u  %s\n", d.name.c_str(),
				    d.ip.c_str(), d.linkPort, d.id.c_str());
		discovery.stop();
		return 0;
	}

	Stats stats;
	camstream::ClockSync clock;
	bridge::VideoDecoder video(logLine);
	bridge::AudioDecoder audio(logLine);
	camstream::LinkConnection link;
	std::mutex mediaMutex; // decode serializado (1 camera)
	std::atomic<bool> decodePaused{false}; // sem consumidor NDI
	std::atomic<long long> lastFrameMs{0};

#ifdef CAMSTREAM_ENABLE_NDI
	bridge::ndi::Output ndi;
	if (ndiOn) {
		bridge::ndi::Output::Callbacks ncb;
		ncb.onLog = logLine;
		ncb.onTally = [&](bool program, bool preview) {
			logLine(std::string("tally NDI: program=") +
				(program ? "1" : "0") + " preview=" +
				(preview ? "1" : "0"));
			link.sendTally(program
					       ? camstream::protocol::TallyState::Program
				       : preview
					       ? camstream::protocol::TallyState::Preview
					       : camstream::protocol::TallyState::Standby);
		};
		ncb.onFirstConsumer = [&] {
			decodePaused = false;
			ndi.sendVideo(bridge::makePlaceholderArt(nowSteadyMs()), 30, 1);
			link.requestKeyframe();
			logLine("NDI: primeiro consumidor, placeholder+IDR");
		};
		if (!ndi.start("CamStream Bridge", ncb))
			logLine("NDI indisponivel; seguindo sem saida "
				"(instale o runtime em https://ndi.video)");
	}
#endif

	camstream::LinkConnection::Callbacks cb;
	cb.onLog = logLine;
	cb.onPlaceholder = [&] {
		stats.placeholders++;
#ifdef CAMSTREAM_ENABLE_NDI
		if (ndi.running())
			ndi.sendVideo(bridge::makePlaceholderArt(nowSteadyMs()), 30, 1);
#endif
	};
	cb.onVideoConfig = [&](const std::vector<std::uint8_t> &cfg,
			       std::uint64_t, camstream::protocol::CodecId codec) {
		std::lock_guard<std::mutex> lock(mediaMutex);
		video.setConfig(cfg, static_cast<int>(codec));
	};
	cb.onVideoFrame = [&](const std::vector<std::uint8_t> &frame,
			      std::uint64_t ptsUs, bool keyframe,
			      camstream::protocol::CodecId) {
		stats.videoFrames++;
		if (decodePaused)
			return; // sem consumidor: nao decodifica
		std::lock_guard<std::mutex> lock(mediaMutex);
		video.decode(frame, static_cast<std::int64_t>(ptsUs), keyframe,
			     true, [&](const bridge::Nv12Frame &canvas) {
				     stats.videoDisplayed++;
				     lastFrameMs = std::chrono::duration_cast<
					     std::chrono::milliseconds>(
					     std::chrono::steady_clock::now()
						     .time_since_epoch())
					     .count();
#ifdef CAMSTREAM_ENABLE_NDI
				     if (ndi.running())
					     ndi.sendVideo(canvas, 30, 1);
#endif
			     });
	};
	cb.onAudioFrame = [&](const std::vector<std::uint8_t> &packet,
			      std::uint64_t, camstream::protocol::CodecId codec) {
		if (codec != camstream::protocol::CodecId::Opus) {
			static std::atomic<bool> logged{false};
			if (!logged.exchange(true))
				logLine("audio: codec nao-Opus recebido (" +
					std::to_string(static_cast<int>(codec)) +
					"), descartando");
			return;
		}
		stats.audioPackets++;
		std::lock_guard<std::mutex> lock(mediaMutex);
		const bool ok = audio.decodeOpus(packet, [&](const float *in, int n) {
			// Ganho de saida: o app entrega ~-34dB de pico;
			// +24dB com clamp (limitador simples).
			static thread_local std::vector<float> gained;
			gained.assign(in, in + static_cast<std::size_t>(n) * 2);
			for (float &v : gained) {
				v *= 16.0f;
				if (v > 0.99f)
					v = 0.99f;
				if (v < -0.99f)
					v = -0.99f;
			}
			const float *planar = gained.data();
			static std::atomic<long> pcmCount{0};
			if ((pcmCount++ % 250) == 0) {
				float peak = 0.0f;
				for (int i = 0; i < n * 2; i++) {
					const float v = planar[i] < 0 ? -planar[i] : planar[i];
					if (v > peak)
						peak = v;
				}
				logLine("audio: PCM n=" + std::to_string(n) +
					" pico=" + std::to_string(peak));
			}
#ifdef CAMSTREAM_ENABLE_NDI
			if (ndi.running())
				ndi.sendAudio(planar, n);
#endif
		});
		if (!ok) {
			static std::atomic<bool> logged{false};
			if (!logged.exchange(true))
				logLine("audio: decodeOpus falhou");
		}
	};
	cb.onAudioConfig = [&](const std::vector<std::uint8_t> &,
			       std::uint64_t, camstream::protocol::CodecId codec) {
		logLine("audio: config recebida, codec " +
			std::to_string(static_cast<int>(codec)));
	};
	cb.onStatus = [&](const std::string &json) {
		camstream::PhoneStatus st;
		camstream::parsePhoneStatus(json, st);
		logLine("status: " + st.cameraName + " bat " +
			std::to_string(st.batteryPct) + "% temp " +
			std::to_string(st.batteryTempTenthsC / 10) + "C");
	};

	// Opcoes do Bridge: politica nova ligada (core opt-in).
	camstream::LinkConnection::Options opt;
	opt.hello.client = "camstream-bridge";
	opt.hello.maxWidth = bridge::kCanvasW;
	opt.hello.maxHeight = bridge::kCanvasH;
	opt.rcvBufBytes = 256 * 1024;
	opt.noBytesTimeoutMs = 2000;
	opt.backoffMaxSec = 3;
	opt.gradedDelay = true;
	opt.rstOnReconnect = true;

	// Loop principal: nunca bloqueia o startup esperando celular,
	// garantindo placeholder animado continuo desde o primeiro consumidor NDI.
	camstream::Device target;
	bool linkStarted = false;
	auto lastDiscoveryTry = std::chrono::steady_clock::now() - std::chrono::seconds(2);
	auto lastStats = std::chrono::steady_clock::now();
	long lastDisplayed = 0;
	logLine("aguardando celular (use --list/--ip para configurar manualmente)");
	logLine("tally manual: [p]rogram [v]preview [s]tandby");
	int lastCorteTally = -1;
	auto lastCortePoll = std::chrono::steady_clock::now();
	while (gRunning) {
		std::this_thread::sleep_for(std::chrono::milliseconds(100));
		if (!linkStarted &&
		    std::chrono::steady_clock::now() - lastDiscoveryTry >=
			    std::chrono::seconds(1)) {
			lastDiscoveryTry = std::chrono::steady_clock::now();
			for (const auto &d : discovery.devices()) {
				if (deviceName.empty() ||
				    d.name.find(deviceName) != std::string::npos) {
					target = d;
					break;
				}
			}
			if (!target.ip.empty()) {
				logLine("conectando em " + target.name + " " + target.ip);
				link.setTarget(target.ip, target.linkPort, target.id, cb, opt);
				linkStarted = true;
			}
		}
#ifdef _WIN32
		if (std::chrono::steady_clock::now() - lastCortePoll >=
		    std::chrono::milliseconds(250)) {
			lastCortePoll = std::chrono::steady_clock::now();
			const int t = corteTally();
			if (t >= 0 && t != lastCorteTally) {
				lastCorteTally = t;
				link.sendTally(
					t == 2 ? camstream::protocol::
							 TallyState::Program
					: t == 1 ? camstream::protocol::
							   TallyState::Preview
						 : camstream::protocol::
							   TallyState::Standby);
				logLine(std::string("tally Corte: ") +
					(t == 2 ? "program"
					 : t == 1 ? "preview"
						  : "standby"));
			}
		}
		if (_kbhit()) {
			const int k = _getch();
			if (k == 'p' || k == 'P') {
				link.sendTally(camstream::protocol::
						       TallyState::Program);
				logLine("tally manual: program");
			} else if (k == 'v' || k == 'V') {
				link.sendTally(camstream::protocol::
						       TallyState::Preview);
				logLine("tally manual: preview");
			} else if (k == 's' || k == 'S') {
				link.sendTally(camstream::protocol::
						       TallyState::Standby);
				logLine("tally manual: standby");
			}
		}
#endif
#ifdef CAMSTREAM_ENABLE_NDI
		if (ndi.running()) {
			decodePaused = ndi.connections() == 0;
			// Sem frames ha >500ms: placeholder continuo
			// (um frame so vira tela preta no receptor).
			const long long nowMs =
				std::chrono::duration_cast<
					std::chrono::milliseconds>(
					std::chrono::steady_clock::now()
						.time_since_epoch())
					.count();
			if (!decodePaused &&
			    nowMs - lastFrameMs > 500)
				ndi.sendVideo(
					bridge::makePlaceholderArt(nowMs),
					30, 1);
			if (stats.audioPackets == 0)
				ndi.sendSilence(480); // 10ms @48kHz
		}
#endif
		const auto now = std::chrono::steady_clock::now();
		if (now - lastStats >= std::chrono::seconds(1)) {
			lastStats = now;
			const long disp = stats.videoDisplayed;
			std::printf(
				"fps=%ld frames=%ld audio=%ld placeholders=%ld "
				"conectado=%d skew=%.1fppm\n",
				disp - lastDisplayed, stats.videoFrames.load(),
				stats.audioPackets.load(),
				stats.placeholders.load(),
				link.connected() ? 1 : 0, clock.skewPpm());
			std::fflush(stdout);
			lastDisplayed = disp;
			audio.updateCompensation(60.0, clock.skewPpm());
		}
	}
	link.disconnect();
#ifdef CAMSTREAM_ENABLE_NDI
	ndi.stop();
#endif
	discovery.stop();
	return 0;
}
