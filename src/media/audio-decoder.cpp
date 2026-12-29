/* CamStream Bridge — Opus -> PCM float planar + compensacao. */
#include "audio-decoder.hpp"

#ifdef CAMSTREAM_HAVE_FFMPEG
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/channel_layout.h>
#include <libavutil/opt.h>
#include <libswresample/swresample.h>
}
#endif

#include <cstring>

namespace bridge {

struct AudioDecoder::Impl {
#ifdef CAMSTREAM_HAVE_FFMPEG
	AVCodecContext *ctx = nullptr;
	SwrContext *swr = nullptr;
	AVFrame *frame = nullptr;
	AVPacket *packet = nullptr;
	std::vector<float> planar;
#endif
};

AudioDecoder::AudioDecoder(LogFn log) : impl_(new Impl()), log_(std::move(log))
{
#ifdef CAMSTREAM_HAVE_FFMPEG
	const AVCodec *codec = avcodec_find_decoder(AV_CODEC_ID_OPUS);
	if (!codec) {
		log_("audio: decoder Opus nao encontrado");
		return;
	}
	impl_->ctx = avcodec_alloc_context3(codec);
	impl_->ctx->sample_rate = 48000;
	av_channel_layout_default(&impl_->ctx->ch_layout, 2);
	if (avcodec_open2(impl_->ctx, codec, nullptr) < 0) {
		log_("audio: avcodec_open2 Opus falhou");
		return;
	}
	impl_->frame = av_frame_alloc();
	impl_->packet = av_packet_alloc();
	// swresample 48kHz estereo -> 48kHz float planar (so a
	// compensacao de drift atua; sem conversao de taxa real).
	AVChannelLayout layout;
	av_channel_layout_default(&layout, 2);
	swr_alloc_set_opts2(&impl_->swr, &layout, AV_SAMPLE_FMT_FLTP,
			    48000, &layout, AV_SAMPLE_FMT_FLTP, 48000, 0,
			    nullptr);
	if (impl_->swr)
		swr_init(impl_->swr);
	av_channel_layout_uninit(&layout);
#endif
}

AudioDecoder::~AudioDecoder()
{
#ifdef CAMSTREAM_HAVE_FFMPEG
	if (impl_->ctx)
		avcodec_free_context(&impl_->ctx);
	swr_free(&impl_->swr);
	av_frame_free(&impl_->frame);
	av_packet_free(&impl_->packet);
#endif
	delete impl_;
}

bool AudioDecoder::decodeOpus(const std::vector<std::uint8_t> &packet,
			      const PcmFn &onPcm)
{
#ifdef CAMSTREAM_HAVE_FFMPEG
	if (!impl_->ctx)
		return false;
	av_packet_unref(impl_->packet);
	impl_->packet->data = const_cast<std::uint8_t *>(packet.data());
	impl_->packet->size = static_cast<int>(packet.size());
	if (avcodec_send_packet(impl_->ctx, impl_->packet) < 0)
		return false;
	while (avcodec_receive_frame(impl_->ctx, impl_->frame) == 0) {
		const int n = impl_->frame->nb_samples;
		impl_->planar.assign(static_cast<std::size_t>(n) * 2, 0.0f);
		if (impl_->swr) {
			std::uint8_t *out[2] = {
				reinterpret_cast<std::uint8_t *>(
					impl_->planar.data()),
				reinterpret_cast<std::uint8_t *>(
					impl_->planar.data() + n)};
			const int got = swr_convert(
				impl_->swr, out, n,
				const_cast<const std::uint8_t **>(
					impl_->frame->data),
				n);
			if (got > 0)
				onPcm(impl_->planar.data(), got);
		}
		av_frame_unref(impl_->frame);
	}
	return true;
#else
	(void)packet;
	(void)onPcm;
	return false;
#endif
}

void AudioDecoder::updateCompensation(double bufferMs, double skewPpm)
{
#ifdef CAMSTREAM_HAVE_FFMPEG
	if (!impl_->swr)
		return;
	const auto p = compensator_.swrParams(bufferMs, skewPpm);
	swr_set_compensation(impl_->swr, p.deltaSamples,
			     p.distanceSamples);
#else
	(void)bufferMs;
	(void)skewPpm;
#endif
}

} // namespace bridge
