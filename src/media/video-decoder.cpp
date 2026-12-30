/* CamStream Bridge — decode FFmpeg D3D11VA -> software.
 * FFmpeg LGPL dinamico (CI injeta o lgpl-shared pinado). */
#include "video-decoder.hpp"

#ifdef CAMSTREAM_HAVE_FFMPEG
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/hwcontext.h>
#include <libavutil/imgutils.h>
}
#if defined(_WIN32)
#include "d3d11-canvas.hpp"
#endif
#endif

#include <cstring>

namespace bridge {

struct VideoDecoder::Impl {
#ifdef CAMSTREAM_HAVE_FFMPEG
	AVCodecContext *ctx = nullptr;
	AVBufferRef *hwDevice = nullptr;
	AVFrame *frame = nullptr;
	AVPacket *packet = nullptr;
#if defined(_WIN32)
	D3d11Canvas canvas;
#endif
#endif
};

VideoDecoder::VideoDecoder(LogFn log) : impl_(new Impl()), log_(std::move(log)) {}
VideoDecoder::~VideoDecoder()
{
#ifdef CAMSTREAM_HAVE_FFMPEG
	if (impl_->ctx)
		avcodec_free_context(&impl_->ctx);
	if (impl_->hwDevice)
		av_buffer_unref(&impl_->hwDevice);
	av_frame_free(&impl_->frame);
	av_packet_free(&impl_->packet);
#endif
	delete impl_;
}

void VideoDecoder::flush()
{
#ifdef CAMSTREAM_HAVE_FFMPEG
	if (impl_->ctx)
		avcodec_flush_buffers(impl_->ctx);
#endif
	errors_ = 0;
}

void VideoDecoder::reset()
{
#ifdef CAMSTREAM_HAVE_FFMPEG
	if (impl_->ctx)
		avcodec_free_context(&impl_->ctx);
	if (impl_->hwDevice)
		av_buffer_unref(&impl_->hwDevice);
#endif
	hwActive_ = false;
	errors_ = 0;
	codecId_ = 0;
	config_.clear();
}

bool VideoDecoder::setConfig(const std::vector<std::uint8_t> &annexB,
			     int codecId)
{
	if (annexB == config_ && codecId == codecId_ && errors_ < 3)
		return true; // mesmo SPS/PPS e decoder saudavel: nao reinicia
	config_ = annexB;
	codecId_ = codecId;
	errors_ = 0;
#ifdef CAMSTREAM_HAVE_FFMPEG
	if (impl_->ctx)
		avcodec_free_context(&impl_->ctx);
	if (impl_->hwDevice)
		av_buffer_unref(&impl_->hwDevice);
	const AVCodec *codec = avcodec_find_decoder(
		codecId == 2 ? AV_CODEC_ID_HEVC : AV_CODEC_ID_H264);
	if (!codec) {
		log_("media: decoder nao encontrado");
		return false;
	}
	impl_->ctx = avcodec_alloc_context3(codec);
	impl_->ctx->flags |= AV_CODEC_FLAG_LOW_DELAY;
	impl_->ctx->thread_count = 1; // latencia > throughput
	impl_->ctx->extradata = static_cast<std::uint8_t *>(
		av_mallocz(annexB.size() + AV_INPUT_BUFFER_PADDING_SIZE));
	std::memcpy(impl_->ctx->extradata, annexB.data(), annexB.size());
	impl_->ctx->extradata_size = static_cast<int>(annexB.size());

	hwActive_ = false;
#if defined(_WIN32)
	// D3D11VA primeiro; qualquer falha cai p/ software limpo.
	if (av_hwdevice_ctx_create(&impl_->hwDevice,
				   AV_HWDEVICE_TYPE_D3D11VA, nullptr,
				   nullptr, 0) == 0) {
		impl_->ctx->hw_device_ctx = av_buffer_ref(impl_->hwDevice);
		impl_->ctx->extra_hw_frames = 4; // pool: copia imediata
		hwActive_ = true;
	}
#endif
	if (avcodec_open2(impl_->ctx, codec, nullptr) < 0 && hwActive_) {
		// HW recusou (ex.: HEVC desativado no PC): software.
		log_("media: D3D11VA recusou, fallback software");
		avcodec_free_context(&impl_->ctx);
		impl_->ctx = avcodec_alloc_context3(codec);
		impl_->ctx->flags |= AV_CODEC_FLAG_LOW_DELAY;
		impl_->ctx->thread_count = 1;
		hwActive_ = false;
		if (avcodec_open2(impl_->ctx, codec, nullptr) < 0)
			return false;
	}
	if (!impl_->frame)
		impl_->frame = av_frame_alloc();
	if (!impl_->packet)
		impl_->packet = av_packet_alloc();
	log_(hwActive_ ? "media: decoder D3D11VA" : "media: decoder software");
	return true;
#else
	(void)annexB;
	log_("media: build sem FFmpeg (CI injeta o lgpl-shared)");
	return false;
#endif
}

bool VideoDecoder::decode(const std::vector<std::uint8_t> &annexB,
			  std::int64_t ptsUs, bool keyframe, bool display,
			  const FrameFn &onFrame)
{
	(void)keyframe;
#ifdef CAMSTREAM_HAVE_FFMPEG
	if (!impl_->ctx)
		return false;
	av_packet_unref(impl_->packet);
	impl_->packet->data = const_cast<std::uint8_t *>(annexB.data());
	impl_->packet->size = static_cast<int>(annexB.size());
	impl_->packet->pts = ptsUs;
	if (avcodec_send_packet(impl_->ctx, impl_->packet) < 0) {
		errors_++;
		if (errors_ >= 5 && !config_.empty()) {
			log_("media: erros consecutivos no decoder, reiniciando limpo");
			const auto savedCfg = config_;
			const int savedCodec = codecId_;
			reset();
			setConfig(savedCfg, savedCodec);
		}
		return false;
	}
	bool ok = true;
	while (avcodec_receive_frame(impl_->ctx, impl_->frame) == 0) {
		errors_ = 0;
		if (!display) {
			av_frame_unref(impl_->frame);
			continue; // decodificou p/ referencias, nao exibe
		}
		Nv12Frame canvas;
		bool produced = false;
#if defined(_WIN32)
		if (hwActive_ && impl_->frame->format == AV_PIX_FMT_D3D11)
			produced = impl_->canvas.render(impl_->frame, canvas);
#endif
		if (!produced) {
			// Software (ou HW transferido): planos com stride.
			AVFrame *sw = impl_->frame;
			AVFrame *transferred = nullptr;
			if (sw->format == AV_PIX_FMT_D3D11 ||
			    sw->format == AV_PIX_FMT_VAAPI) {
				transferred = av_frame_alloc();
				if (av_hwframe_transfer_data(transferred, sw,
							     0) == 0)
					sw = transferred;
			}
			if (sw->format == AV_PIX_FMT_NV12) {
				canvas.allocate();
				blitNv12Scaled(sw->data[0], sw->linesize[0],
					       sw->data[1], sw->linesize[1],
					       sw->width, sw->height, canvas);
				produced = true;
			}
			av_frame_free(&transferred);
		}
		av_frame_unref(impl_->frame); // nunca reter frame HW
		if (produced) {
			canvas.ptsUs = ptsUs;
			onFrame(canvas);
		} else {
			ok = false;
		}
	}
	return ok;
#else
	(void)annexB;
	(void)ptsUs;
	(void)display;
	(void)onFrame;
	return false;
#endif
}

} // namespace bridge
