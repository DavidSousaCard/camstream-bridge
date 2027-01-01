/* CamStream Bridge — saida SRT isolada (MPEG-TS remux sem re-encode via FFmpeg libavformat). */
#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace bridge::srt {

enum class State {
	Disabled = 0,
	Listening,
	Connecting,
	Streaming,
	Error,
};

struct Config {
	bool enabled = false;
	std::string mode = "listener"; // "listener" ou "caller"
	std::string host = "127.0.0.1";
	std::uint16_t port = 9000;
	int latencyMs = 120;
};

struct Status {
	State state = State::Disabled;
	std::string url;
	std::string lastError;
	std::uint64_t videoPackets = 0;
	std::uint64_t audioPackets = 0;
};

class Output {
public:
	using LogFn = std::function<void(const std::string &)>;

	explicit Output(LogFn log);
	~Output();

	Output(const Output &) = delete;
	Output &operator=(const Output &) = delete;

	void configure(const Config &cfg);
	void stop();

	// Chamadas non-blocking (0 ms de impacto no pipeline NDI/Link).
	void setVideoConfig(const std::vector<std::uint8_t> &cfg, int codecId);
	void pushVideo(const std::vector<std::uint8_t> &frame,
		       std::uint64_t ptsUs, bool keyframe, int codecId);
	void pushAudio(const std::vector<std::uint8_t> &packet,
		       std::uint64_t ptsUs);

	Status status() const;

	static std::string buildUrl(const Config &cfg, bool forDisplay,
				    const std::string &displayHost = {});

private:
	struct PacketItem {
		bool isVideo = true;
		bool keyframe = false;
		int codecId = 1; // 1=H264, 2=H265
		std::uint64_t ptsUs = 0;
		std::vector<std::uint8_t> data;
	};

	void workerLoop(Config cfg);
	void setState(State st, const std::string &err = {});

	LogFn log_;

	mutable std::mutex stateMutex_;
	Config activeCfg_;
	Status status_;

	std::mutex queueMutex_;
	std::condition_variable queueCv_;
	std::deque<PacketItem> queue_;
	std::vector<std::uint8_t> videoConfig_;
	int videoCodecId_ = 1;

	std::atomic<bool> stopRequested_{false};
	std::thread worker_;
};

} // namespace bridge::srt
