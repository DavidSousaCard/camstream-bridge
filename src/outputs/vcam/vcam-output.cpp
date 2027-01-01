/* CamStream Bridge — implementacao do produtor de camera virtual (Windows IPC). */
#include "vcam-output.hpp"
#include "vcam-ipc.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace bridge::vcam {

namespace {

inline std::int64_t steadyMs()
{
	return std::chrono::duration_cast<std::chrono::milliseconds>(
		       std::chrono::steady_clock::now().time_since_epoch())
		.count();
}

inline void fillRect(std::uint8_t *bgra, int x0, int y0, int w, int h,
		     std::uint8_t r, std::uint8_t g, std::uint8_t b)
{
	const int x1 = std::min(kVcamWidth, x0 + w);
	const int y1 = std::min(kVcamHeight, y0 + h);
	x0 = std::max(0, x0);
	y0 = std::max(0, y0);
	for (int y = y0; y < y1; ++y) {
		std::uint8_t *row = bgra + static_cast<std::size_t>(y) * kVcamStride;
		for (int x = x0; x < x1; ++x) {
			std::uint8_t *p = row + static_cast<std::size_t>(x) * 4;
			p[0] = b;
			p[1] = g;
			p[2] = r;
			p[3] = 255;
		}
	}
}

inline void fillCircle(std::uint8_t *bgra, int cx, int cy, int rad,
		       std::uint8_t r, std::uint8_t g, std::uint8_t b)
{
	const int r2 = rad * rad;
	const int x0 = std::max(0, cx - rad);
	const int x1 = std::min(kVcamWidth - 1, cx + rad);
	const int y0 = std::max(0, cy - rad);
	const int y1 = std::min(kVcamHeight - 1, cy + rad);
	for (int y = y0; y <= y1; ++y) {
		const int dy = y - cy;
		std::uint8_t *row = bgra + static_cast<std::size_t>(y) * kVcamStride;
		for (int x = x0; x <= x1; ++x) {
			const int dx = x - cx;
			if (dx * dx + dy * dy <= r2) {
				std::uint8_t *p = row + static_cast<std::size_t>(x) * 4;
				p[0] = b;
				p[1] = g;
				p[2] = r;
				p[3] = 255;
			}
		}
	}
}

} // namespace

Output::Output()
{
#ifdef _WIN32
	if (openSharedMemory()) {
		stopRequested_.store(false);
		worker_ = std::thread(&Output::workerLoop, this);
	}
#endif
}

Output::~Output()
{
	enabled_.store(false);
	stopRequested_.store(true);
	if (worker_.joinable())
		worker_.join();
#ifdef _WIN32
	closeSharedMemory();
#endif
}

bool Output::openSharedMemory()
{
#ifdef _WIN32
	const DWORD sizeLo =
		static_cast<DWORD>(sizeof(VcamSharedMemory) & 0xFFFFFFFFull);
	const DWORD sizeHi = static_cast<DWORD>(
		(static_cast<std::uint64_t>(sizeof(VcamSharedMemory)) >> 32) &
		0xFFFFFFFFull);
	HANDLE hMap = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr,
					 PAGE_READWRITE, sizeHi, sizeLo,
					 kVcamMappingName);
	if (!hMap)
		return false;
	const bool alreadyExisted = (GetLastError() == ERROR_ALREADY_EXISTS);
	void *view = MapViewOfFile(hMap, FILE_MAP_ALL_ACCESS, 0, 0,
				   sizeof(VcamSharedMemory));
	if (!view) {
		CloseHandle(hMap);
		return false;
	}
	auto *shm = static_cast<VcamSharedMemory *>(view);
	if (!alreadyExisted || shm->magic != kVcamMagic) {
		std::memset(shm, 0, sizeof(VcamSharedMemory));
		shm->magic = kVcamMagic;
		shm->version = kVcamVersion;
		shm->width = kVcamWidth;
		shm->height = kVcamHeight;
		shm->fps = kVcamFps;
		shm->active = 0;
		shm->consumerCount = 0;
		shm->writeSlot = 0;
		shm->frameSeq = 0;
		shm->lastFrameTickMs = 0;
	}
	mappingHandle_ = hMap;
	mappingView_ = view;
	shmReady_.store(true);
	return true;
#else
	return false;
#endif
}

void Output::closeSharedMemory()
{
#ifdef _WIN32
	if (mappingView_) {
		auto *shm = static_cast<VcamSharedMemory *>(mappingView_);
		InterlockedExchange(&shm->active, 0);
		UnmapViewOfFile(mappingView_);
		mappingView_ = nullptr;
	}
	if (mappingHandle_) {
		CloseHandle(static_cast<HANDLE>(mappingHandle_));
		mappingHandle_ = nullptr;
	}
	shmReady_.store(false);
#endif
}

void Output::setEnabled(bool enabled)
{
	enabled_.store(enabled, std::memory_order_relaxed);
#ifdef _WIN32
	if (mappingView_) {
		auto *shm = static_cast<VcamSharedMemory *>(mappingView_);
		InterlockedExchange(&shm->active, enabled ? 1 : 0);
	}
#endif
}

void Output::submitNv12Frame(const std::uint8_t *yPlane, int strideY,
			     const std::uint8_t *uvPlane, int strideUV,
			     int srcW, int srcH)
{
	if (!enabled_.load(std::memory_order_relaxed))
		return;
	if (!yPlane || !uvPlane || srcW <= 0 || srcH <= 0 || (srcH & 1))
		return;
	if (strideY < srcW || strideUV < srcW)
		return;

	const std::size_t yBytes = static_cast<std::size_t>(srcW) * srcH;
	const std::size_t uvBytes = yBytes / 2u;

	std::lock_guard<std::mutex> lk(srcMutex_);
	if (srcNv12_.size() != yBytes + uvBytes)
		srcNv12_.resize(yBytes + uvBytes);

	if (strideY == srcW) {
		std::memcpy(srcNv12_.data(), yPlane, yBytes);
	} else {
		for (int row = 0; row < srcH; ++row) {
			std::memcpy(srcNv12_.data() +
					    static_cast<std::size_t>(row) * srcW,
				    yPlane +
					    static_cast<std::size_t>(row) * strideY,
				    srcW);
		}
	}
	std::uint8_t *dstUv = srcNv12_.data() + yBytes;
	if (strideUV == srcW) {
		std::memcpy(dstUv, uvPlane, uvBytes);
	} else {
		for (int row = 0; row < srcH / 2; ++row) {
			std::memcpy(dstUv + static_cast<std::size_t>(row) * srcW,
				    uvPlane +
					    static_cast<std::size_t>(row) * strideUV,
				    srcW);
		}
	}
	srcW_ = srcW;
	srcH_ = srcH;
	srcIsNv12_ = true;
	srcHasVideo_ = true;
	srcLastTickMs_ = steadyMs();
	++srcSeq_;
}

void Output::submitRgbFrame(const std::uint8_t *rgb, int srcW, int srcH,
			    bool hasVideo)
{
	if (!enabled_.load(std::memory_order_relaxed))
		return;
	std::lock_guard<std::mutex> lk(srcMutex_);
	srcHasVideo_ = hasVideo && rgb != nullptr && srcW > 0 && srcH > 0;
	if (srcHasVideo_) {
		const std::size_t bytes =
			static_cast<std::size_t>(srcW) * srcH * 3u;
		if (srcRgb_.size() != bytes)
			srcRgb_.resize(bytes);
		std::memcpy(srcRgb_.data(), rgb, bytes);
		srcW_ = srcW;
		srcH_ = srcH;
		srcIsNv12_ = false;
		srcLastTickMs_ = steadyMs();
		++srcSeq_;
	}
}

Status Output::status() const
{
	Status st;
#ifdef _WIN32
	st.available = shmReady_.load(std::memory_order_relaxed);
	st.framesWritten = framesWritten_.load(std::memory_order_relaxed);
	if (!st.available) {
		st.state = State::Unavailable;
		return st;
	}
	if (!enabled_.load(std::memory_order_relaxed)) {
		st.state = State::Off;
		return st;
	}
	if (mappingView_) {
		auto *shm = static_cast<const VcamSharedMemory *>(mappingView_);
		st.consumerCount =
			static_cast<int>(InterlockedCompareExchange(
				const_cast<volatile long *>(&shm->consumerCount),
				0, 0));
	}
	st.state = (st.consumerCount > 0) ? State::InUse : State::Ready;
#else
	st.available = false;
	st.state = State::Unavailable;
#endif
	return st;
}

void Output::renderPlaceholderFrame(std::uint8_t *dstBgra, int tick)
{
	// Fundo Control Instrument #0A0B0D
	for (std::size_t i = 0; i < kVcamFrameBytes; i += 4) {
		dstBgra[i + 0] = 0x0D; // B
		dstBgra[i + 1] = 0x0B; // G
		dstBgra[i + 2] = 0x0A; // R
		dstBgra[i + 3] = 0xFF;
	}

	// Emblema central Optical C-Gate Bridge (geometria simplificada)
	const int cx = kVcamWidth / 2;
	const int cy = kVcamHeight / 2 - 44;
	const int s = 92;
	// Barra esquerda, topo e base do C-Gate
	fillRect(dstBgra, cx - s / 2, cy - s / 2, 20, s, 0xF2, 0xF4, 0xF7);
	fillRect(dstBgra, cx - s / 2, cy - s / 2, s, 20, 0xF2, 0xF4, 0xF7);
	fillRect(dstBgra, cx - s / 2, cy + s / 2 - 20, s, 20, 0xF2, 0xF4, 0xF7);
	// Matriz 2x2 (canto sup. esq. em tungstenio #E89611)
	fillRect(dstBgra, cx + 6, cy - 16, 14, 14, 0xE8, 0x96, 0x11);
	fillRect(dstBgra, cx + 25, cy - 16, 14, 14, 0xF2, 0xF4, 0xF7);
	fillRect(dstBgra, cx + 6, cy + 3, 14, 14, 0xF2, 0xF4, 0xF7);
	fillRect(dstBgra, cx + 25, cy + 3, 14, 14, 0x8A, 0x91, 0x9E);

	// Linha divisoria fina #222630 com centro tungstenio
	fillRect(dstBgra, cx - 180, cy + 78, 360, 2, 0x22, 0x26, 0x30);
	fillRect(dstBgra, cx - 28, cy + 78, 56, 2, 0xE8, 0x96, 0x11);

	// Spinner animado de 12 pontos (indica camera virtual viva / aguardando celular)
	const int spinCx = cx;
	const int spinCy = cy + 132;
	const int activeDot = (tick / 2) % 12;
	for (int i = 0; i < 12; ++i) {
		const double ang = (i * 2.0 * 3.14159265358979) / 12.0;
		const int dx = spinCx + static_cast<int>(std::round(std::cos(ang) * 26.0));
		const int dy = spinCy + static_cast<int>(std::round(std::sin(ang) * 26.0));
		const int dist = (activeDot - i + 12) % 12;
		if (dist == 0) {
			fillCircle(dstBgra, dx, dy, 4, 0xE8, 0x96, 0x11);
		} else if (dist <= 3) {
			fillCircle(dstBgra, dx, dy, 3, 0xB8, 0x7A, 0x18);
		} else {
			fillCircle(dstBgra, dx, dy, 2, 0x2A, 0x2F, 0x3A);
		}
	}
}

void Output::scaleNv12ToBgra(const std::uint8_t *nv12, int srcW, int srcH,
			     std::uint8_t *dstBgra)
{
	if (!nv12 || srcW <= 0 || srcH <= 0)
		return;

	const std::uint8_t *yPlane = nv12;
	const std::uint8_t *uvPlane =
		nv12 + static_cast<std::size_t>(srcW) * srcH;

	auto clamp8 = [](int v) -> std::uint8_t {
		return static_cast<std::uint8_t>(
			v < 0 ? 0 : (v > 255 ? 255 : v));
	};

	// Escala "Preencher" (cover) de alta definicao para 1280x720
	const double scale = std::max(static_cast<double>(kVcamWidth) / srcW,
				      static_cast<double>(kVcamHeight) / srcH);
	const double cropW = kVcamWidth / scale;
	const double cropH = kVcamHeight / scale;
	const double offX = (srcW - cropW) * 0.5;
	const double offY = (srcH - cropH) * 0.5;

	for (int y = 0; y < kVcamHeight; ++y) {
		const int sy = std::clamp(
			static_cast<int>(offY + y * cropH / kVcamHeight), 0,
			srcH - 1);
		const std::uint8_t *yRow =
			yPlane + static_cast<std::size_t>(sy) * srcW;
		const std::uint8_t *uvRow =
			uvPlane + static_cast<std::size_t>(sy >> 1) * srcW;
		std::uint8_t *dstRow =
			dstBgra + static_cast<std::size_t>(y) * kVcamStride;

		for (int x = 0; x < kVcamWidth; ++x) {
			const int sx = std::clamp(
				static_cast<int>(offX + x * cropW / kVcamWidth),
				0, srcW - 1);
			const int yv = static_cast<int>(yRow[sx]) - 16;
			const int uvIdx = (sx & ~1);
			const int u = static_cast<int>(uvRow[uvIdx]) - 128;
			const int v = static_cast<int>(uvRow[uvIdx + 1]) - 128;
			const int c = (yv < 0 ? 0 : yv) * 298;

			std::uint8_t *dp =
				dstRow + static_cast<std::size_t>(x) * 4;
			dp[0] = clamp8((c + 516 * u + 128) >> 8); // B
			dp[1] = clamp8((c - 100 * u - 208 * v + 128) >> 8); // G
			dp[2] = clamp8((c + 409 * v + 128) >> 8); // R
			dp[3] = 255;
		}
	}
}

void Output::scaleRgbToBgra(const std::uint8_t *srcRgb, int srcW, int srcH,
			    std::uint8_t *dstBgra)
{
	if (!srcRgb || srcW <= 0 || srcH <= 0)
		return;
	// Escala "Preencher" (cover) simples e rapida 1280x720
	const double scale = std::max(static_cast<double>(kVcamWidth) / srcW,
				      static_cast<double>(kVcamHeight) / srcH);
	const double cropW = kVcamWidth / scale;
	const double cropH = kVcamHeight / scale;
	const double offX = (srcW - cropW) * 0.5;
	const double offY = (srcH - cropH) * 0.5;

	for (int y = 0; y < kVcamHeight; ++y) {
		const int sy = std::clamp(
			static_cast<int>(offY + y * cropH / kVcamHeight), 0,
			srcH - 1);
		const std::uint8_t *srcRow =
			srcRgb + static_cast<std::size_t>(sy) * srcW * 3;
		std::uint8_t *dstRow =
			dstBgra + static_cast<std::size_t>(y) * kVcamStride;
		for (int x = 0; x < kVcamWidth; ++x) {
			const int sx = std::clamp(
				static_cast<int>(offX + x * cropW / kVcamWidth),
				0, srcW - 1);
			const std::uint8_t *sp = srcRow + static_cast<std::size_t>(sx) * 3;
			std::uint8_t *dp = dstRow + static_cast<std::size_t>(x) * 4;
			dp[0] = sp[2]; // B
			dp[1] = sp[1]; // G
			dp[2] = sp[0]; // R
			dp[3] = 255;
		}
	}
}

void Output::workerLoop()
{
#ifdef _WIN32
	int tick = 0;
	std::vector<std::uint8_t> localNv12;
	std::vector<std::uint8_t> localRgb;
	int localW = 0;
	int localH = 0;
	bool localIsNv12 = false;
	bool localHasVideo = false;
	std::uint64_t lastSeq = 0;
	std::vector<std::uint8_t> tempBgra(kVcamFrameBytes);

	const auto framePeriod = std::chrono::microseconds(1000000 / kVcamFps);
	while (!stopRequested_.load(std::memory_order_relaxed)) {
		const auto t0 = std::chrono::steady_clock::now();
		if (enabled_.load(std::memory_order_relaxed) && mappingView_) {
			auto *shm =
				static_cast<VcamSharedMemory *>(mappingView_);
			{
				std::lock_guard<std::mutex> lk(srcMutex_);
				const std::int64_t nowMs = steadyMs();
				if (srcHasVideo_ && srcLastTickMs_ > 0 &&
				    (nowMs - srcLastTickMs_) > 1500) {
					srcHasVideo_ = false;
				}
				localHasVideo = srcHasVideo_;
				if (srcHasVideo_ && srcSeq_ != lastSeq) {
					localW = srcW_;
					localH = srcH_;
					localIsNv12 = srcIsNv12_;
					if (srcIsNv12_) {
						localNv12 = srcNv12_;
					} else {
						localRgb = srcRgb_;
					}
					lastSeq = srcSeq_;
				}
			}

			if (localHasVideo && localIsNv12 && !localNv12.empty()) {
				scaleNv12ToBgra(localNv12.data(), localW, localH,
						tempBgra.data());
			} else if (localHasVideo && !localRgb.empty()) {
				scaleRgbToBgra(localRgb.data(), localW, localH,
					       tempBgra.data());
			} else {
				renderPlaceholderFrame(tempBgra.data(), tick);
			}

			const long nextSlot =
				(InterlockedCompareExchange(&shm->writeSlot, 0, 0) == 0)
					? 1
					: 0;
			std::memcpy(shm->pixels[nextSlot], tempBgra.data(),
				    kVcamFrameBytes);
			InterlockedExchange(&shm->writeSlot, nextSlot);
			InterlockedExchange(&shm->active, 1);
			InterlockedExchange64(&shm->lastFrameTickMs, steadyMs());
			InterlockedIncrement64(&shm->frameSeq);
			framesWritten_.fetch_add(1, std::memory_order_relaxed);
			++tick;
		}
		const auto elapsed = std::chrono::steady_clock::now() - t0;
		if (elapsed < framePeriod) {
			std::this_thread::sleep_for(framePeriod - elapsed);
		}
	}
#endif
}

} // namespace bridge::vcam
