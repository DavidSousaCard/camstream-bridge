/* CamStream Bridge — saida NDI isolada e removivel.
 * NDI(R) is a registered trademark of Vizrt NDI AB — https://ndi.video
 * Compilar sem CAMSTREAM_ENABLE_NDI remove o modulo inteiro. */
#pragma once
#include <bridge/canvas.hpp>
#include <bridge/pingpong.hpp>

#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace bridge::ndi {

struct Output {
public:
	struct Callbacks {
		std::function<void(bool onProgram, bool onPreview)> onTally;
		std::function<void()> onFirstConsumer; // placeholder+IDR
		std::function<void(const std::string &)> onLog;
	};

	~Output();
	// Carrega o runtime do usuario e cria a instancia (toggle
	// ligado = descoberta imediata). false = runtime ausente;
	// o chamador orienta o download oficial (ndi.video).
	bool start(const std::string &sourceName, Callbacks cb);
	void stop();
	bool running() const { return running_.load(); }
	int connections() const { return connections_.load(); }

	// Envio assincrono c/ ping-pong: copia p/ o buffer livre.
	void sendVideo(const Nv12Frame &frame, int fpsNum, int fpsDen);
	// Audio float planar 48kHz estereo; silencio se vazio.
	void sendAudio(const float *planar, int samplesPerChannel);
	void sendSilence(int samplesPerChannel);

	// Nome unico: sufixo estavel quando duplicado.
	static std::string disambiguate(const std::string &name,
					const std::vector<std::string> &taken);
	// Verifica se o runtime NDI do usuario esta instalado sem criar fonte.
	static bool isRuntimeAvailable();

private:
	void tallyLoop();
	void log(const std::string &m);

	struct Impl;
	Impl *impl_ = nullptr;
	Callbacks cb_;
	std::atomic<bool> running_{false};
	std::atomic<int> connections_{0};
	std::thread tallyThread_;
	PingPong<Nv12Frame> videoBuffers_;
	std::mutex sendMutex_;
	std::vector<float> silence_;
};

} // namespace bridge::ndi
