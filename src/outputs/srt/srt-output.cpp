/* CamStream Bridge — implementacao da saida SRT (MPEG-TS remux via FFmpeg libavformat). */
#include "srt-output.hpp"

#include <algorithm>
#include <chrono>
#include <cstring>

#ifdef CAMSTREAM_HAVE_FFMPEG_AVFORMAT
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/error.h>
#include <libavutil/opt.h>
}
#endif

namespace bridge::srt {

namespace {

constexpr std::size_t kMaxQueuePackets = 90;

#ifdef CAMSTREAM_HAVE_FFMPEG_AVFORMAT
std::once_flag gNetInitOnce;

int interruptCallback(void *opaque)
{
	auto *stopFlag = static_cast<std::atomic<bool> *>(opaque);
	return (stopFlag && stopFlag->load(std::memory_order_relaxed)) ? 1 : 0;
}

std::string avErrStr(int errnum)
{
	char buf[AV_ERROR_MAX_STRING_SIZE] = {};
	av_strerror(errnum, buf, sizeof(buf));
	return std::string(buf);
}
#endif

} // namespace

Output::Output(LogFn log) : log_(std::move(log)) {}

Output::~Output()
{
	stop();
}

std::string Output::buildUrl(const Config &cfg, bool forDisplay,
			     const std::string &displayHost)
{
	const bool isCaller = (cfg.mode == "caller");
	const int latMs = std::clamp(cfg.latencyMs, 20, 2000);
	const int latUs = latMs * 1000;
	const std::uint16_t port = cfg.port == 0 ? 9000 : cfg.port;

	if (isCaller) {
		const std::string host =
			cfg.host.empty() ? "127.0.0.1" : cfg.host;
		return "srt://" + host + ":" + std::to_string(port) +
		       "?mode=caller&transtype=live&latency=" +
		       std::to_string(latUs);
	}
	if (forDisplay) {
		const std::string host =
			displayHost.empty() ? "<IP-DESTE-PC>" : displayHost;
		return "srt://" + host + ":" + std::to_string(port) +
		       "?mode=caller&latency=" + std::to_string(latUs);
	}
	return "srt://0.0.0.0:" + std::to_string(port) +
	       "?mode=listener&transtype=live&latency=" +
	       std::to_string(latUs);
}

void Output::configure(const Config &cfg)
{
	stop();
	{
		std::lock_guard<std::mutex> lk(stateMutex_);
		activeCfg_ = cfg;
		status_.url = buildUrl(cfg, true);
		status_.lastError.clear();
		status_.videoPackets = 0;
		status_.audioPackets = 0;
	}
	if (!cfg.enabled) {
		setState(State::Disabled);
		return;
	}
#ifndef CAMSTREAM_HAVE_FFMPEG_AVFORMAT
	setState(State::Error, "FFmpeg libavformat nao disponivel nesta build");
	return;
#else
	stopRequested_.store(false);
	worker_ = std::thread(&Output::workerLoop, this, cfg);
#endif
}

void Output::stop()
{
	stopRequested_.store(true);
	queueCv_.notify_all();
	if (worker_.joinable())
		worker_.join();
	{
		std::lock_guard<std::mutex> lk(queueMutex_);
		queue_.clear();
	}
	setState(State::Disabled);
}

void Output::setVideoConfig(const std::vector<std::uint8_t> &cfg, int codecId)
{
	std::lock_guard<std::mutex> lk(queueMutex_);
	videoConfig_ = cfg;
	videoCodecId_ = codecId;
}

void Output::pushVideo(const std::vector<std::uint8_t> &frame,
		       std::uint64_t ptsUs, bool keyframe, int codecId)
{
	if (stopRequested_.load(std::memory_order_relaxed))
		return;
	{
		std::lock_guard<std::mutex> lk(stateMutex_);
		if (!activeCfg_.enabled)
			return;
	}
	std::lock_guard<std::mutex> lk(queueMutex_);
	if (queue_.size() >= kMaxQueuePackets)
		queue_.pop_front();
	PacketItem item;
	item.isVideo = true;
	item.keyframe = keyframe;
	item.codecId = codecId;
	item.ptsUs = ptsUs;
	if (keyframe && !videoConfig_.empty()) {
		item.data.reserve(videoConfig_.size() + frame.size());
		item.data.insert(item.data.end(), videoConfig_.begin(),
				 videoConfig_.end());
		item.data.insert(item.data.end(), frame.begin(), frame.end());
	} else {
		item.data = frame;
	}
	queue_.push_back(std::move(item));
	queueCv_.notify_one();
}

void Output::pushAudio(const std::vector<std::uint8_t> &packet,
		       std::uint64_t ptsUs)
{
	if (stopRequested_.load(std::memory_order_relaxed))
		return;
	{
		std::lock_guard<std::mutex> lk(stateMutex_);
		if (!activeCfg_.enabled)
			return;
	}
	std::lock_guard<std::mutex> lk(queueMutex_);
	if (queue_.size() >= kMaxQueuePackets)
		queue_.pop_front();
	PacketItem item;
	item.isVideo = false;
	item.ptsUs = ptsUs;
	item.data = packet;
	queue_.push_back(std::move(item));
	queueCv_.notify_one();
}

Status Output::status() const
{
	std::lock_guard<std::mutex> lk(stateMutex_);
	return status_;
}

void Output::setState(State st, const std::string &err)
{
	std::lock_guard<std::mutex> lk(stateMutex_);
	status_.state = st;
	status_.lastError = err;
}

void Output::workerLoop(Config cfg)
{
#ifdef CAMSTREAM_HAVE_FFMPEG_AVFORMAT
	std::call_once(gNetInitOnce, [] { avformat_network_init(); });

	const std::string url = buildUrl(cfg, false);
	const bool isCaller = (cfg.mode == "caller");

	while (!stopRequested_.load()) {
		setState(isCaller ? State::Connecting : State::Listening);
		if (log_) {
			log_("SRT: abrindo " + url);
		}

		AVFormatContext *fmt = nullptr;
		int rc = avformat_alloc_output_context2(&fmt, nullptr, "mpegts",
							url.c_str());
		if (rc < 0 || !fmt) {
			setState(State::Error,
				 "Falha ao alocar muxer MPEG-TS: " +
					 avErrStr(rc));
			std::this_thread::sleep_for(std::chrono::seconds(2));
			continue;
		}

		fmt->interrupt_callback.callback = interruptCallback;
		fmt->interrupt_callback.opaque = &stopRequested_;

		// Aguarda primeiro keyframe para descobrir codec (H264 vs H265)
		int detectedCodec = 1;
		{
			std::unique_lock<std::mutex> lk(queueMutex_);
			detectedCodec = videoCodecId_;
		}

		AVStream *vStream = avformat_new_stream(fmt, nullptr);
		AVStream *aStream = avformat_new_stream(fmt, nullptr);
		if (!vStream || !aStream) {
			avformat_free_context(fmt);
			setState(State::Error, "Falha ao criar streams SRT");
			std::this_thread::sleep_for(std::chrono::seconds(2));
			continue;
		}

		vStream->id = 0;
		vStream->codecpar->codec_type = AVMEDIA_TYPE_VIDEO;
		vStream->codecpar->codec_id =
			(detectedCodec == 2) ? AV_CODEC_ID_HEVC
					     : AV_CODEC_ID_H264;
		vStream->codecpar->width = 1920;
		vStream->codecpar->height = 1080;
		vStream->time_base = AVRational{1, 90000};

		aStream->id = 1;
		aStream->codecpar->codec_type = AVMEDIA_TYPE_AUDIO;
		aStream->codecpar->codec_id = AV_CODEC_ID_OPUS;
		aStream->codecpar->sample_rate = 48000;
		av_channel_layout_default(&aStream->codecpar->ch_layout, 2);
		aStream->time_base = AVRational{1, 90000};

		AVDictionary *opts = nullptr;
		av_dict_set(&opts, "pkt_size", "1316", 0);
		av_dict_set(&opts, "timeout", "5000000", 0);

		rc = avio_open2(&fmt->pb, url.c_str(), AVIO_FLAG_WRITE,
				&fmt->interrupt_callback, &opts);
		av_dict_free(&opts);

		if (stopRequested_.load()) {
			avformat_free_context(fmt);
			break;
		}
		if (rc < 0) {
			const std::string err = avErrStr(rc);
			if (log_)
				log_("SRT: aguardando/erro ao abrir (" + err +
				     ")");
			setState(isCaller ? State::Error : State::Listening,
				 err);
			avformat_free_context(fmt);
			for (int i = 0; i < 15 && !stopRequested_.load(); ++i)
				std::this_thread::sleep_for(
					std::chrono::milliseconds(100));
			continue;
		}

		rc = avformat_write_header(fmt, nullptr);
		if (rc < 0) {
			const std::string err = avErrStr(rc);
			setState(State::Error, "Header MPEG-TS: " + err);
			avio_closep(&fmt->pb);
			avformat_free_context(fmt);
			std::this_thread::sleep_for(std::chrono::seconds(1));
			continue;
		}

		setState(State::Streaming);
		if (log_)
			log_("SRT: cliente conectado — transmitindo MPEG-TS");

		AVPacket *pkt = av_packet_alloc();
		bool gotKeyframe = false;
		int skippedNonKey = 0;
		std::int64_t basePtsUs = -1;
		std::int64_t lastVideoPts90k = -1;
		std::int64_t lastAudioPts90k = -1;

		while (!stopRequested_.load()) {
			PacketItem item;
			{
				std::unique_lock<std::mutex> lk(queueMutex_);
				queueCv_.wait_for(
					lk, std::chrono::milliseconds(200),
					[this] {
						return stopRequested_.load() ||
						       !queue_.empty();
					});
				if (stopRequested_.load())
					break;
				if (queue_.empty())
					continue;
				item = std::move(queue_.front());
				queue_.pop_front();
			}

			if (item.isVideo && !gotKeyframe) {
				if (item.keyframe || ++skippedNonKey >= 30) {
					gotKeyframe = true;
				} else {
					continue;
				}
			}
			if (!item.isVideo && !gotKeyframe)
				continue;

			if (basePtsUs < 0)
				basePtsUs = static_cast<std::int64_t>(
					item.ptsUs);
			std::int64_t relUs =
				static_cast<std::int64_t>(item.ptsUs) -
				basePtsUs;
			if (relUs < 0)
				relUs = 0;
			std::int64_t pts90k = (relUs * 9) / 100;

			if (item.isVideo) {
				if (pts90k <= lastVideoPts90k)
					pts90k = lastVideoPts90k + 3000;
				lastVideoPts90k = pts90k;
			} else {
				if (pts90k <= lastAudioPts90k)
					pts90k = lastAudioPts90k + 1800;
				lastAudioPts90k = pts90k;
			}

			av_packet_unref(pkt);
			if (av_new_packet(pkt,
					  static_cast<int>(item.data.size())) <
			    0)
				continue;
			std::memcpy(pkt->data, item.data.data(),
				    item.data.size());
			pkt->stream_index =
				item.isVideo ? vStream->index : aStream->index;
			pkt->pts = pts90k;
			pkt->dts = pts90k;
			if (item.isVideo && item.keyframe)
				pkt->flags |= AV_PKT_FLAG_KEY;

			// av_write_frame envia imediatamente sem travar esperando audio caso o microfone esteja mudo
			rc = av_write_frame(fmt, pkt);
			if (rc < 0) {
				if (log_)
					log_("SRT: conexao encerrada (" +
					     avErrStr(rc) + "), reconectando");
				break;
			}

			{
				std::lock_guard<std::mutex> lk(stateMutex_);
				if (item.isVideo)
					status_.videoPackets++;
				else
					status_.audioPackets++;
			}
		}

		av_packet_free(&pkt);
		av_write_trailer(fmt);
		avio_closep(&fmt->pb);
		avformat_free_context(fmt);

		if (!stopRequested_.load()) {
			std::this_thread::sleep_for(std::chrono::seconds(1));
		}
	}
#else
	(void)cfg;
#endif
}

} // namespace bridge::srt
