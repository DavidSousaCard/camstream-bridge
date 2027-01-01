/* CamStream Bridge — gerenciador da camera virtual DirectShow (720p30).
 * Roda em thread propria e nunca bloqueia o pipeline NDI/SRT. */
#pragma once

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace bridge::vcam {

enum class State {
	Off = 0,
	Ready,
	InUse,
	Unavailable,
};

struct Status {
	bool available = false; // true no Windows com IPC criado
	State state = State::Off;
	int consumerCount = 0;
	std::uint64_t framesWritten = 0;
};

class Output {
public:
	Output();
	~Output();

	Output(const Output &) = delete;
	Output &operator=(const Output &) = delete;

	void setEnabled(bool enabled);
	bool isEnabled() const { return enabled_.load(std::memory_order_relaxed); }

	// Envia frame NV12 nativo (ex.: 1920x1080 / 1280x720) de forma non-blocking.
	void submitNv12Frame(const std::uint8_t *yPlane, int strideY,
			     const std::uint8_t *uvPlane, int strideUV,
			     int srcW, int srcH);

	// Envia frame RGB888 (fallback) de forma non-blocking.
	void submitRgbFrame(const std::uint8_t *rgb, int srcW, int srcH,
			    bool hasVideo);

	Status status() const;

private:
	void workerLoop();
	bool openSharedMemory();
	void closeSharedMemory();
	void renderPlaceholderFrame(std::uint8_t *dstBgra, int tick);
	void scaleNv12ToBgra(const std::uint8_t *nv12, int srcW, int srcH,
			     std::uint8_t *dstBgra);
	void scaleRgbToBgra(const std::uint8_t *srcRgb, int srcW, int srcH,
			    std::uint8_t *dstBgra);

	std::atomic<bool> enabled_{false};
	std::atomic<bool> stopRequested_{false};
	std::atomic<bool> shmReady_{false};
	std::atomic<std::uint64_t> framesWritten_{0};

	mutable std::mutex srcMutex_;
	std::vector<std::uint8_t> srcNv12_;
	std::vector<std::uint8_t> srcRgb_;
	int srcW_ = 0;
	int srcH_ = 0;
	bool srcIsNv12_ = false;
	bool srcHasVideo_ = false;
	std::int64_t srcLastTickMs_ = 0;
	std::uint64_t srcSeq_ = 0;

	void *mappingHandle_ = nullptr;
	void *mappingView_ = nullptr;
	std::thread worker_;
};

} // namespace bridge::vcam
