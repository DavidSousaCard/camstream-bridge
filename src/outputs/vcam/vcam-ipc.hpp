/* CamStream Bridge — contrato de memoria compartilhada (IPC) da camera virtual.
 * Compartilhado entre camstream-bridge.exe (escritor) e CamStreamVirtualCam.dll
 * (leitor DirectShow x64). Zero dependencias externas. */
#pragma once

#include <cstddef>
#include <cstdint>

namespace bridge::vcam {

inline constexpr std::uint32_t kVcamMagic = 0x43535643u; // "CSVC"
inline constexpr std::uint32_t kVcamVersion = 1u;
inline constexpr int kVcamWidth = 1280;
inline constexpr int kVcamHeight = 720;
inline constexpr int kVcamFps = 30;
inline constexpr std::size_t kVcamBytesPerPixel = 4u; // BGRA / RGB32
inline constexpr std::size_t kVcamStride =
	static_cast<std::size_t>(kVcamWidth) * kVcamBytesPerPixel;
inline constexpr std::size_t kVcamFrameBytes =
	kVcamStride * static_cast<std::size_t>(kVcamHeight);

inline constexpr const wchar_t *kVcamMappingName =
	L"Local\\CamStreamBridgeVcamV1";
inline constexpr const char *kVcamDisplayName = "CamStream Bridge Camera";
inline constexpr const wchar_t *kVcamDisplayNameW = L"CamStream Bridge Camera";

// {7E5A2C41-8B3F-4D92-A6E1-5C0D8F3B2A19}
inline constexpr const wchar_t *kVcamClsidStrW =
	L"{7E5A2C41-8B3F-4D92-A6E1-5C0D8F3B2A19}";

struct alignas(64) VcamSharedMemory {
	std::uint32_t magic = kVcamMagic;
	std::uint32_t version = kVcamVersion;
	std::int32_t width = kVcamWidth;
	std::int32_t height = kVcamHeight;
	std::int32_t fps = kVcamFps;
	volatile long active = 0;         // 1 = Bridge publicando frames
	volatile long consumerCount = 0;  // qtd de apps (Zoom/Meet/etc.) ativos
	volatile long writeSlot = 0;      // slot mais recente (0 ou 1)
	volatile std::int64_t frameSeq = 0;
	volatile std::int64_t lastFrameTickMs = 0;
	std::uint8_t pixels[2][kVcamFrameBytes];
};

} // namespace bridge::vcam
