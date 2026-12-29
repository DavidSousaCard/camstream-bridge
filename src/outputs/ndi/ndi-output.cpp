/* CamStream Bridge — saida NDI via carregamento dinamico.
 * NDI(R) is a registered trademark of Vizrt NDI AB — https://ndi.video
 * Zero redistribuicao: runtime vem da instalacao do usuario. */
#include "ndi-output.hpp"

#include "ndi-abi.hpp"

#include <chrono>
#include <cstdlib>
#include <cstring>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace bridge::ndi {

struct Output::Impl {
	Api api;
	SendInstance sender = nullptr;
#if defined(_WIN32)
	HMODULE lib = nullptr;
#else
	void *lib = nullptr;
#endif
};

namespace {

#if defined(_WIN32)
// Caminho absoluto via NDI_RUNTIME_DIR_V6 (anti DLL hijacking):
// nunca LoadLibrary com nome solto procurando no PATH.
HMODULE loadRuntime(std::string &tried)
{
	const char *dir = std::getenv("NDI_RUNTIME_DIR_V6");
	if (!dir || !*dir) {
		tried = "NDI_RUNTIME_DIR_V6 nao definido";
		return nullptr;
	}
	std::string path = dir;
	if (path.back() != '\\' && path.back() != '/')
		path += '\\';
	path += "Processing.NDI.Lib.x64.dll";
	tried = path;
	return LoadLibraryA(path.c_str());
}
template <typename T> T sym(HMODULE lib, const char *name)
{
	return reinterpret_cast<T>(GetProcAddress(lib, name));
}
#else
void *loadRuntime(std::string &tried)
{
	const char *candidates[] = {
		"/usr/lib/libndi.so",
		"/usr/local/lib/libndi.so",
		"/usr/lib/x86_64-linux-gnu/libndi.so",
	};
	for (const char *path : candidates) {
		tried = path;
		if (void *h = dlopen(path, RTLD_NOW | RTLD_LOCAL))
			return h;
	}
	return nullptr;
}
template <typename T> T sym(void *lib, const char *name)
{
	return reinterpret_cast<T>(dlsym(lib, name));
}
#endif

template <typename Lib> bool resolveApi(Lib lib, Api &api)
{
	api.initialize = sym<Api::InitializeFn>(lib, "NDIlib_initialize");
	api.destroy = sym<Api::DestroyFn>(lib, "NDIlib_destroy");
	api.sendCreate =
		sym<Api::SendCreateFn>(lib, "NDIlib_send_create");
	api.sendDestroy =
		sym<Api::SendDestroyFn>(lib, "NDIlib_send_destroy");
	api.sendVideoAsync = sym<Api::SendVideoAsyncFn>(
		lib, "NDIlib_send_send_video_async_v2");
	api.sendAudio =
		sym<Api::SendAudioV3Fn>(lib, "NDIlib_send_send_audio_v3");
	api.sendGetTally =
		sym<Api::SendGetTallyFn>(lib, "NDIlib_send_get_tally");
	api.sendGetConnections = sym<Api::SendGetConnectionsFn>(
		lib, "NDIlib_send_get_no_connections");
	return api.complete();
}

} // namespace

Output::~Output() { stop(); }

void Output::log(const std::string &m)
{
	if (cb_.onLog)
		cb_.onLog(m);
}

std::string Output::disambiguate(const std::string &name,
				 const std::vector<std::string> &taken)
{
	auto isTaken = [&](const std::string &n) {
		for (const auto &t : taken)
			if (t == n)
				return true;
		return false;
	};
	if (!isTaken(name))
		return name;
	for (int i = 2;; i++) {
		std::string cand = name + " (" + std::to_string(i) + ")";
		if (!isTaken(cand))
			return cand;
	}
}

bool Output::start(const std::string &sourceName, Callbacks cb)
{
	stop();
	cb_ = std::move(cb);
	impl_ = new Impl();
	std::string tried;
	impl_->lib = loadRuntime(tried);
	if (!impl_->lib || !resolveApi(impl_->lib, impl_->api)) {
		log("NDI: runtime nao encontrado (" + tried +
		    "). Instale o runtime oficial em " + kNdiUrl);
		stop();
		return false;
	}
	if (!impl_->api.initialize()) {
		log("NDI: NDIlib_initialize falhou");
		stop();
		return false;
	}
	SendCreate create;
	create.p_ndi_name = sourceName.c_str();
	create.clock_video = true;
	create.clock_audio = true; // sem relogio, receptor descarta audio
	impl_->sender = impl_->api.sendCreate(&create);
	if (!impl_->sender) {
		log("NDI: send_create falhou");
		stop();
		return false;
	}
	running_ = true;
	tallyThread_ = std::thread(&Output::tallyLoop, this);
	log(std::string("NDI: fonte '") + sourceName + "' criada. " +
	    kTrademarkNotice + " " + kNdiUrl);
	return true;
}

void Output::stop()
{
	running_ = false;
	if (tallyThread_.joinable())
		tallyThread_.join();
	if (!impl_)
		return;
	std::lock_guard<std::mutex> lock(sendMutex_);
	if (impl_->sender) {
		// Destruir o sender libera o buffer em voo do async.
		impl_->api.sendDestroy(impl_->sender);
		impl_->sender = nullptr;
		videoBuffers_.releaseInFlight();
	}
	if (impl_->lib) {
#if defined(_WIN32)
		FreeLibrary(impl_->lib);
#else
		dlclose(impl_->lib);
#endif
	}
	delete impl_;
	impl_ = nullptr;
	connections_ = 0;
}

void Output::sendVideo(const Nv12Frame &frame, int fpsNum, int fpsDen)
{
	if (!running_ || !impl_ || !impl_->sender)
		return;
	std::lock_guard<std::mutex> lock(sendMutex_);
	Nv12Frame &buf = videoBuffers_.writeBuffer();
	buf = frame; // copia p/ buffer proprio (propriedade explicita)
	Nv12Frame &sent = videoBuffers_.commit();
	VideoFrameV2 vf;
	vf.xres = sent.width;
	vf.yres = sent.height;
	vf.FourCC = kFourCcNv12;
	vf.frame_rate_N = fpsNum;
	vf.frame_rate_D = fpsDen;
	vf.picture_aspect_ratio =
		static_cast<float>(sent.width) / sent.height;
	vf.timecode = std::chrono::duration_cast<std::chrono::nanoseconds>(
			      std::chrono::steady_clock::now()
				      .time_since_epoch())
			      .count() /
		      100;
	vf.timestamp = vf.timecode;
	vf.p_data = sent.data.data();
	vf.line_stride_in_bytes = sent.width; // contiguo por construcao
	impl_->api.sendVideoAsync(impl_->sender, &vf);
}

void Output::sendAudio(const float *planar, int samplesPerChannel)
{
	if (!running_ || !impl_ || !impl_->sender || samplesPerChannel <= 0)
		return;
	std::lock_guard<std::mutex> lock(sendMutex_);
	AudioFrameV3 af;
	// Timecode real em unidades de 100ns (receptor descarta
	// audio com timecode sintetizado/timestamp zero).
	const auto now = std::chrono::steady_clock::now()
				 .time_since_epoch();
	af.timecode = std::chrono::duration_cast<std::chrono::nanoseconds>(
			      now)
			      .count() /
		      100;
	af.timestamp = af.timecode;
	af.no_samples = samplesPerChannel;
	af.p_data = const_cast<float *>(planar);
	af.channel_stride_in_bytes =
		samplesPerChannel * static_cast<int>(sizeof(float));
	impl_->api.sendAudio(impl_->sender, &af);
}

void Output::sendSilence(int samplesPerChannel)
{
	// Blocos regulares de silencio: sem isso o vMix marca a
	// fonte como morta quando o celular esta sem audio.
	silence_.assign(static_cast<std::size_t>(samplesPerChannel) * 2,
			0.0f);
	sendAudio(silence_.data(), samplesPerChannel);
}

void Output::tallyLoop()
{
	bool lastProgram = false, lastPreview = false;
	int lastConnections = 0;
	while (running_) {
		if (impl_ && impl_->sender) {
			Tally tally;
			if (impl_->api.sendGetTally(impl_->sender, &tally,
						    0) &&
			    (tally.on_program != lastProgram ||
			     tally.on_preview != lastPreview)) {
				lastProgram = tally.on_program;
				lastPreview = tally.on_preview;
				if (cb_.onTally)
					cb_.onTally(lastProgram, lastPreview);
			}
			const int conns = impl_->api.sendGetConnections(
				impl_->sender, 0);
			connections_ = conns;
			if (conns > 0 && lastConnections == 0 &&
			    cb_.onFirstConsumer)
				cb_.onFirstConsumer();
			lastConnections = conns;
		}
		std::this_thread::sleep_for(std::chrono::milliseconds(75));
	}
}

} // namespace bridge::ndi
