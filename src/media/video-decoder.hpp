/* CamStream Bridge — decode de video (D3D11VA -> software). */
#pragma once
#include <bridge/canvas.hpp>

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace bridge {

// Decodifica H.264/H.265 Annex-B e entrega canvas 1920x1080
// NV12 BT.709 limited com letterbox. Windows: D3D11VA + shader
// HLSL (escala/rotacao/letterbox na GPU antes do readback);
// fallback software multiplataforma (blit CPU). Nunca retem
// AVFrame HW em fila: copia imediata e libera.
class VideoDecoder {
public:
	using FrameFn = std::function<void(const Nv12Frame &)>;
	using LogFn = std::function<void(const std::string &)>;

	explicit VideoDecoder(LogFn log);
	~VideoDecoder();

	// Novo VIDEO_CONFIG (SPS/PPS/VPS): reinicia limpo se mudou.
	bool setConfig(const std::vector<std::uint8_t> &annexB, int codecId);
	// Limpa buffers/referencias internas (ex.: retomada apos pausa).
	void flush();
	// Destroi o contexto do decoder e limpa SPS/PPS em cache (ex.: desconexao).
	void reset();
	// Decodifica um frame; chama onFrame p/ cada saida pronta.
	// display=false: decodifica (referencias) mas nao exibe
	// (tabela graduada 150-600ms: exibe so o ultimo).
	bool decode(const std::vector<std::uint8_t> &annexB,
		    std::int64_t ptsUs, bool keyframe, bool display,
		    const FrameFn &onFrame);
	bool hardwareActive() const { return hwActive_; }
	int consecutiveErrors() const { return errors_; }

private:
	struct Impl;
	Impl *impl_ = nullptr;
	LogFn log_;
	bool hwActive_ = false;
	int errors_ = 0;
	int codecId_ = 0;
	std::vector<std::uint8_t> config_;
};

} // namespace bridge
