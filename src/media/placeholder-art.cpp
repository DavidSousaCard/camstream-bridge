#include "placeholder-art.hpp"
#include "placeholder-art-data.hpp"

#include <cmath>
#include <cstring>
#include <vector>

#ifdef CAMSTREAM_HAVE_FFMPEG
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/imgutils.h>
}
#endif

namespace bridge {
namespace {

std::vector<std::uint8_t> decodeB64(const char *s)
{
	static const char *tbl =
		"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
	std::vector<std::uint8_t> out;
	int val = 0, bits = -8;
	for (; *s; s++) {
		const char *p = std::strchr(tbl, *s);
		if (!p)
			continue;
		val = (val << 6) | static_cast<int>(p - tbl);
		bits += 6;
		if (bits >= 0) {
			out.push_back(static_cast<std::uint8_t>(
				(val >> bits) & 0xFF));
			bits -= 8;
		}
	}
	return out;
}

Nv12Frame decodeArtFromB64(const char *b64)
{
	Nv12Frame frame = makePlaceholder(); // fallback barras
#ifdef CAMSTREAM_HAVE_FFMPEG
	const std::vector<std::uint8_t> jpg = decodeB64(b64);
	const AVCodec *codec = avcodec_find_decoder(AV_CODEC_ID_MJPEG);
	if (!codec)
		return frame;
	AVCodecContext *ctx = avcodec_alloc_context3(codec);
	AVPacket *pkt = av_packet_alloc();
	AVFrame *f = av_frame_alloc();
	if (!ctx || !pkt || !f)
		return frame;
	if (avcodec_open2(ctx, codec, nullptr) == 0 &&
	    av_new_packet(pkt, static_cast<int>(jpg.size())) == 0) {
		std::memcpy(pkt->data, jpg.data(), jpg.size());
		if (avcodec_send_packet(ctx, pkt) == 0 &&
		    avcodec_receive_frame(ctx, f) == 0 &&
		    f->width == kCanvasW && f->height == kCanvasH) {
			Nv12Frame out;
			out.allocate();
			// YUVJ420P -> NV12 (Y direto, UV intercalado).
			for (int y = 0; y < kCanvasH; y++)
				std::memcpy(out.yPlane() +
						    static_cast<std::size_t>(y) *
							    kCanvasW,
					    f->data[0] +
						    static_cast<std::size_t>(y) *
							    f->linesize[0],
					    kCanvasW);
			for (int y = 0; y < kCanvasH / 2; y++) {
				std::uint8_t *dst =
					out.uvPlane() +
					static_cast<std::size_t>(y) * kCanvasW;
				for (int x = 0; x < kCanvasW / 2; x++) {
					dst[x * 2] =
						f->data[1][y * f->linesize[1] + x];
					dst[x * 2 + 1] =
						f->data[2][y * f->linesize[2] + x];
				}
			}
			frame = out;
		}
	}
	av_frame_free(&f);
	av_packet_free(&pkt);
	avcodec_free_context(&ctx);
#else
	(void)b64;
#endif
	return frame;
}

const Nv12Frame &standbyArt()
{
	static const Nv12Frame frame = decodeArtFromB64(kPlaceholderJpegB64);
	return frame;
}

const Nv12Frame &noSignalArt()
{
	static const Nv12Frame frame =
		decodeArtFromB64(kPlaceholderNoSignalJpegB64);
	return frame;
}

} // namespace

Nv12Frame makePlaceholderArt(long long nowMs, bool noSignal)
{
	Nv12Frame f = noSignal ? noSignalArt() : standbyArt();
	// Spinner de 12 bolinhas abaixo do badge STANDBY / NO SIGNAL:
	// circulo r=26, bolinha r=5, centro (960,765), 1 volta/s.
	const double cx = 960.0, cy = 765.0, radius = 26.0, dotR = 5.0;
	const double head = std::fmod(nowMs / 1000.0 * 12.0, 12.0);
	constexpr double kPi = 3.14159265358979323846;

	// BT.709 limited aprox:
	//   STANDBY  #E89611 (232,150,17) -> Y=155, U=57,  V=170
	//   NO SIGNAL #E5352B (229,53,43) -> Y=96,  U=106, V=221
	const double dotY = noSignal ? 96.0 : 155.0;
	const double dotU = noSignal ? 106.0 : 57.0;
	const double dotV = noSignal ? 221.0 : 170.0;

	for (int i = 0; i < 12; i++) {
		const double ang = 2.0 * kPi * i / 12.0 - kPi / 2.0;
		double phase = std::fmod(head - i, 12.0);
		if (phase < 0.0)
			phase += 12.0;
		double alpha = 1.0 - phase / 12.0;
		if (alpha < 0.12)
			alpha = 0.12;
		const double dx = cx + radius * std::cos(ang);
		const double dy = cy + radius * std::sin(ang);
		for (int y = static_cast<int>(dy - dotR - 1);
		     y <= static_cast<int>(dy + dotR + 1); y++) {
			if (y < 0 || y >= kCanvasH)
				continue;
			for (int x = static_cast<int>(dx - dotR - 1);
			     x <= static_cast<int>(dx + dotR + 1); x++) {
				if (x < 0 || x >= kCanvasW)
					continue;
				const double dist = std::sqrt(
					(x + 0.5 - dx) * (x + 0.5 - dx) +
					(y + 0.5 - dy) * (y + 0.5 - dy));
				double cover = dotR + 0.5 - dist;
				if (cover <= 0.0)
					continue;
				if (cover > 1.0)
					cover = 1.0;
				const double a = alpha * cover;
				std::uint8_t *yp = f.yPlane() +
					static_cast<std::size_t>(y) * kCanvasW + x;
				*yp = static_cast<std::uint8_t>(
					*yp * (1.0 - a) + dotY * a);
				std::uint8_t *uv = f.uvPlane() +
					static_cast<std::size_t>(y / 2) * kCanvasW +
					(x & ~1);
				uv[0] = static_cast<std::uint8_t>(
					uv[0] * (1.0 - a) + dotU * a);
				uv[1] = static_cast<std::uint8_t>(
					uv[1] * (1.0 - a) + dotV * a);
			}
		}
	}
	return f;
}

} // namespace bridge
