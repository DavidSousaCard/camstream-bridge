/* CamStream Bridge — declaracoes minimas de ABI do NDI.
 *
 * Escrito a partir da documentacao publica da API (fatos de
 * interface). NAO e copia do SDK: nenhum header/arquivo do SDK
 * entra neste repositorio, e nenhuma DLL/libndi e redistribuida.
 * O runtime e carregado dinamicamente da instalacao do usuario
 * (Gate 0, Caminho A). Headers oficiais sao MIT p/ open-source,
 * mas declaramos so o que usamos p/ manter o modulo removivel.
 *
 * NDI(R) is a registered trademark of Vizrt NDI AB.
 * https://ndi.video
 */
#pragma once
#include <cstddef>
#include <cstdint>

namespace bridge::ndi {

inline constexpr const char *kTrademarkNotice =
	"NDI\xC2\xAE is a registered trademark of Vizrt NDI AB";
inline constexpr const char *kNdiUrl = "https://ndi.video";

using SendInstance = void *;

struct SendCreate {
	const char *p_ndi_name = nullptr;
	const char *p_groups = nullptr;
	bool clock_video = false;
	bool clock_audio = false;
};

// FourCC de video (valores publicos da API).
inline constexpr std::uint32_t fourcc(char a, char b, char c, char d)
{
	return static_cast<std::uint32_t>(static_cast<std::uint8_t>(a)) |
	       (static_cast<std::uint32_t>(static_cast<std::uint8_t>(b)) << 8) |
	       (static_cast<std::uint32_t>(static_cast<std::uint8_t>(c)) << 16) |
	       (static_cast<std::uint32_t>(static_cast<std::uint8_t>(d)) << 24);
}
inline constexpr std::uint32_t kFourCcNv12 = fourcc('N', 'V', '1', '2');

inline constexpr std::int64_t kTimecodeSynthesize = INT64_MAX;

struct VideoFrameV2 {
	int xres = 0;
	int yres = 0;
	std::uint32_t FourCC = kFourCcNv12;
	int frame_rate_N = 30000;
	int frame_rate_D = 1001;
	float picture_aspect_ratio = 0.0f; // 0 = xres/yres
	int frame_format_type = 1;	   // 1 = progressivo
	std::int64_t timecode = kTimecodeSynthesize;
	std::uint8_t *p_data = nullptr;
	int line_stride_in_bytes = 0; // pitch real, nunca assumir xres
	const char *p_metadata = nullptr;
	std::int64_t timestamp = 0;
};

struct AudioFrameV3 {
	int sample_rate = 48000;
	int no_channels = 2;
	int no_samples = 0;
	std::int64_t timecode = kTimecodeSynthesize;
	std::uint32_t FourCC = fourcc('F', 'L', 'T', 'p'); // 'p' minusculo!
	float *p_data = nullptr;
	int channel_stride_in_bytes = 0;
	const char *p_metadata = nullptr;
	std::int64_t timestamp = 0;
};

static_assert(sizeof(AudioFrameV3) == 64, "AudioFrameV3 layout");
static_assert(offsetof(AudioFrameV3, FourCC) == 24, "FourCC offset");
static_assert(offsetof(AudioFrameV3, p_data) == 32, "p_data offset");

struct Tally {
	bool on_program = false;
	bool on_preview = false;
};
static_assert(sizeof(Tally) == 2, "Tally layout");

// Tabela de funcoes resolvida em runtime (uma unica entrada
// exportada devolve a struct completa nas versoes atuais; aqui
// resolvemos simbolo a simbolo p/ nao depender de layout interno
// nao documentado alem das structs de frame acima).
struct Api {
	using InitializeFn = bool (*)();
	using DestroyFn = void (*)();
	using SendCreateFn = SendInstance (*)(const SendCreate *);
	using SendDestroyFn = void (*)(SendInstance);
	using SendVideoAsyncFn = void (*)(SendInstance, const VideoFrameV2 *);
	using SendAudioV3Fn = void (*)(SendInstance, const AudioFrameV3 *);
	using SendGetTallyFn = bool (*)(SendInstance, Tally *, std::uint32_t);
	using SendGetConnectionsFn = int (*)(SendInstance, std::uint32_t);

	InitializeFn initialize = nullptr;
	DestroyFn destroy = nullptr;
	SendCreateFn sendCreate = nullptr;
	SendDestroyFn sendDestroy = nullptr;
	SendVideoAsyncFn sendVideoAsync = nullptr;
	SendAudioV3Fn sendAudio = nullptr;
	SendGetTallyFn sendGetTally = nullptr;
	SendGetConnectionsFn sendGetConnections = nullptr;

	bool complete() const
	{
		return initialize && sendCreate && sendDestroy &&
		       sendVideoAsync && sendAudio && sendGetTally &&
		       sendGetConnections;
	}
};

} // namespace bridge::ndi
